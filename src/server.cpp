#include "server.hpp"
#include <array>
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

Socket TcpServer::accept() { return listener_.accept(); }

void TcpServer::acceptAndStore() {
    Socket client = listener_.accept();
    int fd = client.getFd();

    clients_.emplace(fd, std::move(client));
}

void TcpServer::initialize(const std::string& ip, std::uint16_t port) {
    listener_.setReuseAddress(true);
    listener_.bind(ip, port);
    listener_.listen(backlog_);
}

void TcpServer::clearClients() {
    clients_.clear();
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
