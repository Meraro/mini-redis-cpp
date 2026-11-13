/**
 * @file
 * @brief Frame echoing and connection management using the common nonblocking transport.
 */
#include "echo_server.hpp"

#include <cerrno>
#include <cstring>
#include <optional>
#include <utility>
#include <poll.h>
#include <stdexcept>
#include <system_error>
#include <vector>

EchoServer::EchoServer(const std::string& ip, std::uint16_t port,
                       int domain, int backlog)
    : server_(ip, port, domain, backlog)
{
    server_.setNonblocking(true);
}

void EchoServer::run() {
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

            if (!handleConnection(*connection, ready)) {
                removeConnection(fd);
            }
        }
    }
}

bool EchoServer::handleConnection(Connection& connection, short ready) {
    if (ready & (POLLERR | POLLNVAL)) {
        return false;
    }
    if (ready & (POLLIN | POLLHUP)) {
        connection.on_readable();
    }
    if (connection.io_error()) {
        return false;
    }

    RequestResult result;
    do {
        result = tryOneRequest(connection);
    } while (result == RequestResult::Processed);

    if (result == RequestResult::ProtocolError) {
        return false;
    }
    // EOF with an incomplete frame is a truncated request: close immediately.
    if (connection.read_eof() && !connection.received_data().empty()) {
        return false;
    }

    // Try new output immediately; a partial write waits for the next POLLOUT.
    if (connection.want_write()) {
        connection.on_writable();
    }
    if (connection.io_error()) {
        return false;
    }

    // A clean EOF closes the connection only after all replies are sent.
    return !connection.read_eof() || connection.want_write();
}

EchoServer::RequestResult EchoServer::tryOneRequest(Connection& connection) {
    constexpr auto headerSize = sizeof(std::uint32_t);
    const auto data = connection.received_data();
    if (data.size() < headerSize) {
        return RequestResult::NeedMoreData;
    }

    // Preserve the existing client's native-endian length header.
    std::uint32_t length = 0;
    std::memcpy(&length, data.data(), headerSize);
    if (length > kMaxMessageSize) {
        return RequestResult::ProtocolError;
    }

    const auto frameSize = headerSize + static_cast<std::size_t>(length);
    if (data.size() < frameSize) {
        return RequestResult::NeedMoreData;
    }

    // Echo the complete frame, including its length header.
    connection.queue_write(data.substr(0, frameSize));
    connection.consume_received(frameSize);
    return RequestResult::Processed;
}

bool EchoServer::acceptAndStore() {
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
    return true;
}

Connection* EchoServer::findConnection(int fd) noexcept {
    if (fd < 0 || static_cast<std::size_t>(fd) >= connections_.size()) {
        return nullptr;
    }
    return connections_[fd].get();
}

void EchoServer::removeConnection(int fd) noexcept {
    if (findConnection(fd)) {
        connections_[fd].reset();
    }
}

void EchoServer::appendPollArgs(std::vector<pollfd>& args) const {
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

