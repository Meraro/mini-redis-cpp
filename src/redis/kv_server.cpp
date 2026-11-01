#include "kv_server.hpp"
#include "utility.hpp"
#include "protocol.hpp"

#include <cerrno>
#include <optional>
#include <sys/poll.h>
#include <utility>
#include <poll.h>
#include <stdexcept>
#include <system_error>
#include <vector>

[[nodiscard]] 
protocol::RequestResult KvServer::tryOneRequest(Connection& connection) {
    const auto data = connection.received_data();
    
    const auto frame = protocol::extractFrame(data);
    if (frame.state != protocol::RequestResult::Ready) {
        return frame.state;
    }
    const auto request = protocol::parseRequestBody(frame.body);
    if (!request) {
        return protocol::RequestResult::ProtocolError;
    }

    // TODO: exchange print request <-> execute request;
    protocol::printRequest(request.value());

    const auto response = executeRequest(request.value());
    const auto encoded = protocol::encodeResponse(response);

    if (!encoded) {
        return protocol::RequestResult::EncodingError;
    }

    connection.queue_write(*encoded);
    connection.consume_received(frame.frameSize);
    return protocol::RequestResult::Processed;
}

protocol::Response KvServer::executeRequest(const protocol::Request &request) {
    protocol::Response response;
    response.status = protocol::Status::Error;

    if (request.empty()) {
        response.data = "empty command";
        return response;
    } else if (request[0] == "get") {
        if (request.size() != 2) {
            response.data = "wrong number of arguments for get";
            return response;
        }
        const auto entry = store_.find(request[1]);
        if (entry == store_.end()) {
            response.status = protocol::Status::NotFound;
            return response;
        } else {
            response.status = protocol::Status::Ok;
            response.data = entry->second;
            return response;
        }
    } else if (request[0] == "set") {
        if (request.size() != 3) {
            response.data = "wrong number of arguments for set";
            return response;
        }
        store_[request[1]] = request[2];
        response.status = protocol::Status::Ok;
        return response;
    } else if (request[0] == "del") {
        if (request.size() != 2) {
            response.data = "wrong number of arguments for del";
            return response;
        }
        store_.erase(request[1]);
        response.status = protocol::Status::Ok;
        return response;
    } else {
        response.data = "unknown command";
        return response;
    }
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

    protocol::RequestResult result;
    do {
        result = tryOneRequest(connection);
    } while (result == protocol::RequestResult::Processed);

    if (result == protocol::RequestResult::ProtocolError) {
        dev::traceEvent("protocol_error", connection.getFd());
        return false;
    }
    if (result == protocol::RequestResult::EncodingError) {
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

