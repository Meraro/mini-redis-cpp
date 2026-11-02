#include "kv_server.hpp"
#include "redis/resp.hpp"
#include "utility.hpp"

#include <cerrno>
#include <optional>
#include <sys/poll.h>
#include <utility>
#include <poll.h>
#include <stdexcept>
#include <system_error>
#include <vector>
#include <string_view>

/// Compares two strings for equality, ignoring case.
bool iequals(std::string_view a, std::string_view b) {
    return std::equal(
        a.begin(), a.end(),
        b.begin(), b.end(),
        [](unsigned char x, unsigned char y) {
            return std::tolower(x) == std::tolower(y);
        }
    );
}

KvServer::KvServer(const std::string& ip, std::uint16_t port,
                       int domain, int backlog)
    : server_(ip, port, domain, backlog)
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
                              static_cast<nfds_t>(pollArgs.size()), -1);
        if (rv < 0) {
            const int error = errno;
            if (error == EINTR) {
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
    }
}

bool KvServer::handleConnection(Connection& connection, short ready) {
    if (ready & (POLLERR | POLLNVAL)) {
        return false;
    }
    if (ready & (POLLIN | POLLHUP)) {
        connection.on_readable();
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
        connection.on_writable();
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
    connections_[index] = std::make_unique<Connection>(std::move(client));
    dev::traceEvent("accept", fd);
    return true;
}

Connection* KvServer::findConnection(int fd) noexcept {
    if (fd < 0 || static_cast<std::size_t>(fd) >= connections_.size()) {
        return nullptr;
    }
    return connections_[fd].get();
}

void KvServer::removeConnection(int fd) noexcept {
    if (findConnection(fd)) {
        dev::traceEvent("close", fd);
        connections_[fd].reset();
    }
}

void KvServer::appendPollArgs(std::vector<pollfd>& args) const {
    args.push_back({server_.getFd(), POLLIN, 0});
    for (const auto& connection : connections_) {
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
    const auto value = executeRequest(parseResult.request);
    const auto response = resp::encodeValue(value);
    if (!response) {
        return RequestResult::EncodingError;
    }
    connection.queue_write(response.value());
    connection.consume_received(parseResult.consumed);

    return RequestResult::Processed;
}

resp::Value KvServer::executeRequest(const resp::Request& request) {
    // TODO: Dispatch commands and return a RESP value. Start with PING.
    if (request.empty()) {
        return { resp::Error{ "ERR empty command" } };
    }
    // request PING
    if (iequals(request[0], "PING")) {
        return executePing(request);
    }
    return { resp::Error{ "ERR unknown command" } };
}

resp::Value KvServer::executePing(const resp::Request &request) {
    if (request.size() == 1) {
        return { resp::SimpleString{ "PONG" } };
    }
    if (request.size() == 2) {
        return { resp::BulkString{ request[1] } };
    }

    return { resp::Error{ "ERR wrong number of arguments for 'ping' command" }};
}
