/**
 * @file
 * @brief Socket creation, address conversion, ownership transfer and system-call wrappers.
 */
#include "socket.hpp"

#include <system_error>
#include <utility>
#include <stdexcept>
#include <cassert>
#include <fcntl.h>

Socket::Socket(int domain, int type, int protocol)
    : fd_(::socket(domain, type, protocol)), domain_(domain)
{
    if (fd_ < 0) {
        const int error = errno;
        throw std::system_error(
            error,
            std::system_category(),
            "socket"
        );
    }
}

Socket::~Socket() {
    close();
}

Socket::Socket(Socket&& other) noexcept
    : fd_(std::exchange(other.fd_, -1)),
      domain_(other.domain_),
      reuseAddr_(other.reuseAddr_),
      reusePort_(other.reusePort_),
      nonBlock_(other.nonBlock_)
{
}

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        close();

        fd_ = std::exchange(other.fd_, -1);
        domain_ = other.domain_;
        reuseAddr_ = other.reuseAddr_;
        reusePort_ = other.reusePort_;
        nonBlock_ = other.nonBlock_;
    }
    return *this;
}

int Socket::getFd() const noexcept { return fd_; }

bool Socket::isValid() const noexcept { return fd_ >= 0; }

Socket Socket::tcp4() {
    return Socket(AF_INET, SOCK_STREAM);
}

Socket Socket::udp4() {
    return Socket(AF_INET, SOCK_DGRAM);
}

Socket Socket::tcp6() {
    return Socket(AF_INET6, SOCK_STREAM);
}

Socket Socket::udp6() {
    return Socket(AF_INET6, SOCK_DGRAM);
}

void Socket::setReuseAddress(bool enable) {
    int val = enable ? 1 : 0;
    int res = ::setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &val, sizeof(val));
    if (res < 0) {
        const int error = errno;
        throw std::system_error(error, std::system_category(), "setsockopt(SO_REUSEADDR)");
    }
    reuseAddr_ = enable;
}

void Socket::setReusePort(bool enable) {
    int val = enable ? 1 : 0;
    int res = ::setsockopt(fd_, SOL_SOCKET, SO_REUSEPORT, &val, sizeof(val));
    if (res < 0) {
        const int error = errno;
        throw std::system_error(error, std::system_category(), "setsockopt(SO_REUSEPORT)");
    }
    reusePort_ = enable;
}

void Socket::setNonblocking(bool enable) {
    int flags = ::fcntl(fd_, F_GETFL, 0);
    if (flags < 0) {
        const int error = errno;
        throw std::system_error(error, std::system_category(), "fcntl(F_GETFL)");
    }

    if (enable) {
        flags |= O_NONBLOCK;
    } else {
        flags &= ~O_NONBLOCK;
    }

    if (::fcntl(fd_, F_SETFL, flags) == -1) {
        const int error = errno;
        throw std::system_error(
            error, std::system_category(), "fcntl(F_SETFL)"
        );
    }

    nonBlock_ = enable;
}

void Socket::bind(const std::string& ip, std::uint16_t port) {
    socklen_t length = 0;
    const auto address = makeAddress(ip, port, length);
    if (::bind(fd_, reinterpret_cast<const sockaddr*>(&address), length) < 0) {
        const int error = errno;
        throw std::system_error(error, std::system_category(), "bind");
    }
}

void Socket::listen(int backlog) {
    if (::listen(fd_, backlog) < 0) {
        throw::std::system_error(
            errno,
            std::system_category(),
            "listen"
        );
    }
}

void Socket::connect(const std::string& ip, std::uint16_t port) {
    socklen_t length = 0;
    const auto address = makeAddress(ip, port, length);
    
    if (::connect(fd_, reinterpret_cast<const sockaddr*>(&address), length) < 0) {
        const int error = errno;
        throw std::system_error(error, std::system_category(), "connect");
    }
}

Socket Socket::accept() {
    sockaddr_storage clientAddr{};
    socklen_t addrLen = sizeof(clientAddr);

    int connfd = ::accept(
        fd_,
        reinterpret_cast<sockaddr *>(&clientAddr),
        &addrLen
    );

    if (connfd < 0) {
        throw std::system_error(
            errno,
            std::system_category(),
            "accept"
        );
    }
    
    return Socket(connfd, domain_, AdoptFd{});
}

void Socket::close() noexcept {
    if (isValid()) {
        ::close(std::exchange(fd_, -1));
    }
}

ssize_t Socket::read(void *buf, size_t len) {
    return recv(buf, len);
}

ssize_t Socket::recv(
    void *buf,
    size_t len,
    int flags
) {
    while (true) {
        const ssize_t n = ::recv(fd_, buf, len, flags);
        if (n >= 0) {
            return n;
        }
        const int error = errno;
        if (error == EINTR) {
            continue;
        }
        throw std::system_error(error, std::system_category(), "recv");
    }
}

ssize_t Socket::write(const void *buf, size_t len) {
    return send(buf, len);
}

ssize_t Socket::send(
    const void *buf, 
    size_t len, 
    int flags
) {
    while (true) {
        const ssize_t n = ::send(fd_, buf, len, flags | MSG_NOSIGNAL);
        if (n >= 0) {
            return n;
        }
        const int error = errno;
        if (error == EINTR) {
            continue;
        }
        throw std::system_error(error, std::system_category(), "send");
    }
}

bool Socket::readFull(void *buf, size_t len) {
    auto* cursor = static_cast<char *>(buf);

    while (len > 0) {
        const auto received = read(cursor, len);
        if (received == 0) {
            return false; // Error;
        }

        const auto count =
            static_cast<size_t>(received);
        cursor += count;
        len -= count;
    }
    return true;
}

bool Socket::writeAll(const void *buf, size_t len) {
    auto* cursor = 
        static_cast<const char *>(buf);
    
    while (len > 0) {
        const auto sent = write(cursor, len);
        if (sent == 0) {
            return false;
        }

        const auto count =
            static_cast<size_t>(sent);
        cursor += count;
        len -= count;
    }
    return true;
}

Socket::Socket(int fd, int domain, AdoptFd)
    : fd_(fd), domain_(domain) {}

sockaddr_storage Socket::makeAddress(const std::string& ip, std::uint16_t port,
                             socklen_t& length) const {
    sockaddr_storage storage{};
    if (domain_ == AF_INET) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        parseAddress(ip, &address.sin_addr);
        length = sizeof(address);
        std::memcpy(&storage, &address, sizeof(address));
    } else if (domain_ == AF_INET6) {
        sockaddr_in6 address{};
        address.sin6_family = AF_INET6;
        address.sin6_port = htons(port);
        parseAddress(ip, &address.sin6_addr);
        length = sizeof(address);
        std::memcpy(&storage, &address, sizeof(address));
    } else {
        throw std::logic_error("Only IPv4 and IPv6 addresses are supported");
    }
    return storage;
}

void Socket::parseAddress(const std::string& ip, void* destination) const {
    const int result = ::inet_pton(domain_, ip.c_str(), destination);
    if (result == 0) {
        throw std::invalid_argument("Invalid IP address for socket address family");
    }
    if (result < 0) {
        const int error = errno;
        throw std::system_error(error, std::system_category(), "inet_pton");
    }
}
