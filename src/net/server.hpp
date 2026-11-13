/**
 * @file
 * @brief TCP listener and UDP datagram wrappers, independent of service event loops.
 */
#ifndef SERVER_H
#define SERVER_H

#include "socket.hpp"
#include <sys/socket.h>
#include <cstdint>
#include <string>
#include <string_view>


/**
 * @brief Own a listening socket, performing bind/listen during construction.
 * Connection collections, polling and application commands belong to higher layers.
 */
class TcpServer {
public:
    /** @brief Create and bind the listener at a numeric IP and host-order port. */
    TcpServer(const std::string& ip, std::uint16_t port,
              int domain = AF_INET, int backlog = SOMAXCONN);

    ~TcpServer() = default;
    
    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    TcpServer(TcpServer&&) noexcept = default;
    TcpServer& operator=(TcpServer&&) noexcept = default;

    /** @brief Return ownership of one accepted connection; readiness behavior follows the listener mode. */
    Socket accept();

    /** @brief Change listener mode; accepted connection mode is configured separately. */
    void setNonblocking(bool enable) { listener_.setNonblocking(enable); }

    /** @brief Borrow the listening descriptor for event-loop registration. */
    int getFd() const noexcept { return listener_.getFd(); }

private:
    Socket listener_;
    int backlog_;

    void initialize(const std::string& ip, std::uint16_t port);

};

/** @brief Receive and reply to independent datagrams without a TCP-style accept step. */
class UdpServer {
public:
    /** @brief Own received bytes and retain the sender address needed for a reply. */
    struct Datagram {
        std::string data;

    private:
        friend class UdpServer;
        sockaddr_storage sender_{};
        socklen_t senderLength_ = 0;
    };

    /** @brief Create and bind a UDP socket; no listen operation is needed. */
    UdpServer(const std::string& ip, std::uint16_t port, int domain = AF_INET);

    ~UdpServer() = default;
    UdpServer(const UdpServer&) = delete;
    UdpServer& operator=(const UdpServer&) = delete;
    UdpServer(UdpServer&&) noexcept = default;
    UdpServer& operator=(UdpServer&&) noexcept = default;

    /** @brief Receive one datagram with its sender; an empty datagram is valid. */
    Datagram receive();
    /**
     * @brief Send one datagram to the sender retained in request.
     * @throws std::invalid_argument If request has no sender address.
     */
    void reply(const Datagram& request, std::string_view data);

private:
    Socket socket_;
};

#endif
