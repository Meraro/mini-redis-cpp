/**
 * @file
 * @brief Coordinates receive, parse, execute, encode, write and idle expiration.
 */
#include "kv_server.hpp"
#include "redis/resp.hpp"
#include "utility.hpp"

#include <cerrno>
#include <iterator>
#include <limits>
#include <optional>
#include <sys/poll.h>
#include <utility>
#include <poll.h>
#include <stdexcept>
#include <system_error>
#include <vector>
#include <string_view>

KvServer::KvServer(const std::string& ip, std::uint16_t port,
                       int domain, int backlog, KeyValueStore::Backend backend,
                       ReclaimOptions reclaimOptions)
    : server_(ip, port, domain, backlog), executor_(backend, reclaimOptions)
{
    server_.setNonblocking(true);
    if (dev::traceEnabled()) {
        dev::traceEvent("listen", server_.getFd(),
                        "ip=" + ip + " port=" + std::to_string(port));
    }
}

void KvServer::run() {
    std::vector<pollfd> pollArgs;

    while (true) {
        pollArgs.clear();
        appendPollArgs(pollArgs);

        const int rv = ::poll(pollArgs.data(),
                              static_cast<nfds_t>(pollArgs.size()),
                              nextTimeoutMs(Clock::now()));
        if (rv < 0) {
            const int error = errno;
            if (error == EINTR) {
                processTimers(Clock::now());
                continue;
            }
            throw std::system_error(error, std::system_category(), "poll");
        }

        const short listenerReady = pollArgs.front().revents;
        if (listenerReady & (POLLERR | POLLHUP | POLLNVAL)) {
            throw std::runtime_error("Listening socket failed");
        }
        if (listenerReady & POLLIN) {
            acceptAndStore();
        }

        for (std::size_t i = 1; i < pollArgs.size(); ++i) {
            const int fd = pollArgs[i].fd;
            const short ready = pollArgs[i].revents;
            Connection* connection = findConnection(fd);
            if (!connection || ready == 0) {
                continue;
            }

            if (dev::traceEnabled()) {
                dev::traceEvent("ready", fd, "events=" + std::to_string(ready));
            }

            if (!handleConnection(*connection, ready)) {
                removeConnection(fd);
            }
        }
        processTimers(Clock::now());
    }
}

bool KvServer::handleConnection(Connection& connection, short ready) {
    if (ready & (POLLERR | POLLNVAL)) {
        return false;
    }
    if (ready & (POLLIN | POLLHUP)) {
        if (connection.on_readable() > 0) {
            touchConnection(connection.getFd(), Clock::now());
        }
    }

    if (connection.io_error()) {
        dev::traceEvent("io_error", connection.getFd(), connection.io_error().message());
        return false;
    }

    RequestResult result;
    do {
        result = tryOneRequest(connection);
    } while (result == RequestResult::Processed);

    if (result == RequestResult::NotImplemented) {
        dev::traceEvent("not_implemented", connection.getFd(), "RESP request handling");
        return false;
    }
    if (result == RequestResult::ProtocolError) {
        dev::traceEvent("protocol_error", connection.getFd());
        return false;
    }
    if (result == RequestResult::EncodingError) {
        dev::traceEvent("encoding_error", connection.getFd());
        return false;
    }

    const auto data = connection.received_data();
    if (!data.empty()) {
        dev::traceBytes("need_more", connection.getFd(), data);
    }
    if (connection.read_eof() && !data.empty()) {
        dev::traceEvent("truncated_request", connection.getFd());
        return false;
    }

    // Optimistic write: keep any unsent output for the next POLLOUT event.
    if (connection.want_write()) {
        if (connection.on_writable() > 0) {
            touchConnection(connection.getFd(), Clock::now());
        }
    }
    if (connection.io_error()) {
        dev::traceEvent("io_error", connection.getFd(), connection.io_error().message());
        return false;
    }
    if (connection.read_eof() && !connection.want_write()) {
        dev::traceEvent("eof", connection.getFd());
        return false;
    }
    return true;
}

bool KvServer::acceptAndStore() {
    std::optional<Socket> accepted;
    while (!accepted) {
        try {
            accepted.emplace(server_.accept());
        } catch (const std::system_error& error) {
            const int code = error.code().value();
            if (code == EINTR) {
                continue;
            }
            if (code == EAGAIN || code == EWOULDBLOCK) {
                return false;
            }
            throw;
        }
    }
    Socket client = std::move(*accepted);
    const int fd = client.getFd();
    const auto index = static_cast<std::size_t>(fd);

    if (connections_.size() <= index) {
        connections_.resize(index + 1);
    }
    auto connection = std::make_unique<Connection>(std::move(client));
    // Finish allocating before publishing either side of the registration.
    idleOrder_.push_back(fd);
    auto& managed = connections_[index];
    managed.connection = std::move(connection);
    managed.lastActive = Clock::now();
    managed.idlePosition = std::prev(idleOrder_.end());
    dev::traceEvent("accept", fd);
    return true;
}

Connection* KvServer::findConnection(int fd) noexcept {
    if (fd < 0 || static_cast<std::size_t>(fd) >= connections_.size()) {
        return nullptr;
    }
    return connections_[fd].connection.get();
}

void KvServer::removeConnection(int fd) noexcept {
    if (findConnection(fd)) {
        dev::traceEvent("close", fd);
        auto& managed = connections_[fd];
        idleOrder_.erase(managed.idlePosition);
        managed.connection.reset();
        managed.lastActive = {};
        managed.idlePosition = {};
    }
}

void KvServer::appendPollArgs(std::vector<pollfd>& args) const {
    args.push_back({server_.getFd(), POLLIN, 0});
    for (const auto& managed : connections_) {
        const auto& connection = managed.connection;
        if (!connection) {
            continue;
        }
        short events = 0;
        if (connection->want_read()) {
            events |= POLLIN;
        }
        if (connection->want_write()) {
            events |= POLLOUT;
        }
        args.push_back({connection->getFd(), events, 0});
    }
}

void KvServer::touchConnection(int fd, Clock::time_point now) noexcept {
    if (!findConnection(fd)) {
        return;
    }
    auto& managed = connections_[fd];
    managed.lastActive = now;
    /** @brief A fixed timeout makes activity order equal deadline order; splice preserves the saved iterator. */
    idleOrder_.splice(idleOrder_.end(), idleOrder_, managed.idlePosition);
}

int KvServer::nextTimeoutMs(Clock::time_point now) const noexcept {
    // Wake for whichever comes first: idle connection cleanup or database key expiration.
    auto next = executor_.nextExpiration();
    if (!idleOrder_.empty()) {
        const auto idleDeadline = connections_[idleOrder_.front()].lastActive + kIdleTimeout;
        if (!next || idleDeadline < *next) next = idleDeadline;
    }
    if (!next) return -1;
    const auto deadline = *next;
    if (deadline <= now) {
        return 0;
    }
    // Round up so a sub-millisecond remainder does not cause a busy loop.
    const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - now).count();
    const auto maximum = std::numeric_limits<int>::max();
    return remaining > maximum ? maximum : static_cast<int>(remaining);
}

void KvServer::processTimeouts(Clock::time_point now) noexcept {
    while (!idleOrder_.empty()) {
        const int fd = idleOrder_.front();
        if (connections_[fd].lastActive + kIdleTimeout > now) {
            break;
        }
        dev::traceEvent("idle_timeout", fd);
        removeConnection(fd);
    }
}

void KvServer::processTimers(Clock::time_point now) {
    // Process both policies even when poll woke for I/O rather than a deadline.
    processTimeouts(now);
    executor_.processTimers(now);
}

[[nodiscard]]
KvServer::RequestResult KvServer::tryOneRequest(Connection& connection) {
    const auto data = connection.received_data();
    const auto parseResult = resp::parseCommand(data);
    if (parseResult.status != resp::ParseStatus::Complete) {
        if (parseResult.status == resp::ParseStatus::NeedMoreData) {
            return RequestResult::NeedMoreData;
        }
        if (parseResult.status == resp::ParseStatus::ProtocolError) {
            return RequestResult::ProtocolError;
        }
        if (parseResult.status == resp::ParseStatus::NotImplemented) {
            return RequestResult::NotImplemented;
        }

        return RequestResult::ProtocolError;
    }
    /** @brief Parsed arguments own their bytes; consume the receive buffer only after execution and encoding. */
    const auto value = executor_.execute(parseResult.request);
    const auto response = resp::encodeValue(value);
    if (!response) {
        return RequestResult::EncodingError;
    }
    connection.queue_write(response.value());
    connection.consume_received(parseResult.consumed);

    return RequestResult::Processed;
}
