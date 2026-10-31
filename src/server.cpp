#include "server.hpp"
#include <array>
#include <optional>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>

TcpServer::TcpServer(
    const std::string& ip,
    std::uint16_t port,
    int domain,
    int backlog
) : listener_(domain, SOCK_STREAM, IPPROTO_TCP), backlog_(backlog)
{
    initialize(ip, port);
}

bool TcpServer::acceptAndStore() {
    std::optional<Socket> accepted;
    while (!accepted) {
        try {
            accepted.emplace(listener_.accept());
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
    client.setNonblocking(true);
    const int fd = client.getFd();
    const auto index = static_cast<std::size_t>(fd);

    if (connections_.size() <= index) {
        connections_.resize(index + 1);
    }
    connections_[index] = std::make_unique<Connection>(std::move(client));
    return true;
}

Connection* TcpServer::findConnection(int fd) noexcept {
    if (fd < 0 || static_cast<std::size_t>(fd) >= connections_.size()) {
        return nullptr;
    }
    return connections_[fd].get();
}

void TcpServer::removeConnection(int fd) noexcept {
    if (findConnection(fd)) {
        connections_[fd].reset();
    }
}

void TcpServer::appendPollArgs(std::vector<pollfd>& args) const {
    args.push_back({listener_.getFd(), POLLIN, 0});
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

void TcpServer::initialize(const std::string& ip, std::uint16_t port) {
    listener_.setReuseAddress(true);
    listener_.bind(ip, port);
    listener_.listen(backlog_);
}

UdpServer::UdpServer(const std::string& ip, std::uint16_t port, int domain)
    : socket_(domain, SOCK_DGRAM, IPPROTO_UDP)
{
    socket_.bind(ip, port);
}

UdpServer::Datagram UdpServer::receive() {
    std::array<char, 65535> buffer{};
    Datagram result;
    ssize_t received;
    do {
        result.senderLength_ = sizeof(result.sender_);
        received = ::recvfrom(socket_.getFd(), buffer.data(), buffer.size(), 0,
                              reinterpret_cast<sockaddr*>(&result.sender_),
                              &result.senderLength_);
    } while (received < 0 && errno == EINTR);

    if (received < 0) {
        const int error = errno;
        throw std::system_error(error, std::system_category(), "recvfrom");
    }
    result.data.assign(buffer.data(), static_cast<std::size_t>(received));
    return result;
}

void UdpServer::reply(const Datagram& request, std::string_view data) {
    if (request.senderLength_ == 0) {
        throw std::invalid_argument("Datagram has no sender address");
    }
    ssize_t sent;
    do {
        sent = ::sendto(socket_.getFd(), data.empty() ? "" : data.data(), data.size(), 0,
                        reinterpret_cast<const sockaddr*>(&request.sender_),
                        request.senderLength_);
    } while (sent < 0 && errno == EINTR);

    if (sent < 0) {
        const int error = errno;
        throw std::system_error(error, std::system_category(), "sendto");
    }
    if (static_cast<std::size_t>(sent) != data.size()) {
        throw std::runtime_error("Incomplete UDP datagram send");
    }
}
