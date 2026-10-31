#ifndef SERVER_H
#define SERVER_H

#include "socket.hpp"
#include <sys/socket.h>
#include <poll.h>
#include <vector>
#include <cstdint>
#include <string>
#include <string_view>

#include "connection.hpp"
#include <memory>

class TcpServer {
public:
    TcpServer(const std::string& ip, std::uint16_t port,
              int domain = AF_INET, int backlog = SOMAXCONN);

    ~TcpServer() = default;
    
    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    TcpServer(TcpServer&&) noexcept = default;
    TcpServer& operator=(TcpServer&&) noexcept = default;

    bool acceptAndStore();

    Connection* findConnection(int fd) noexcept;
    void removeConnection(int fd) noexcept;

    // Append the listener first, followed by active client interests.
    void appendPollArgs(std::vector<pollfd>& args) const;

    void setNonblocking(bool enable) { listener_.setNonblocking(enable); }

    int getFd() const noexcept { return listener_.getFd(); }

private:
    Socket listener_;
    int backlog_;
    std::vector<std::unique_ptr<Connection>> connections_;

    void initialize(const std::string& ip, std::uint16_t port);

};

class UdpServer {
public:
    struct Datagram {
        std::string data;

    private:
        friend class UdpServer;
        sockaddr_storage sender_{};
        socklen_t senderLength_ = 0;
    };

    UdpServer(const std::string& ip, std::uint16_t port, int domain = AF_INET);

    ~UdpServer() = default;
    UdpServer(const UdpServer&) = delete;
    UdpServer& operator=(const UdpServer&) = delete;
    UdpServer(UdpServer&&) noexcept = default;
    UdpServer& operator=(UdpServer&&) noexcept = default;

    Datagram receive();
    void reply(const Datagram& request, std::string_view data);

private:
    Socket socket_;
};

#endif
