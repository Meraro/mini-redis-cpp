#ifndef ECHO_SERVER_H
#define ECHO_SERVER_H

#include "net/server.hpp"
#include "net/connection.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <poll.h>
#include <string>
#include <vector>

class EchoServer {
public:
    EchoServer(const std::string& ip, std::uint16_t port,
               int domain = AF_INET, int backlog = SOMAXCONN);

    void run();

private:
    enum class RequestResult { NeedMoreData, Processed, ProtocolError };
    static constexpr std::size_t kMaxMessageSize = 4096;

    TcpServer server_;
    std::vector<std::unique_ptr<Connection>> connections_;

    bool acceptAndStore();
    bool handleConnection(Connection& connection, short ready);
    RequestResult tryOneRequest(Connection& connection);
    Connection* findConnection(int fd) noexcept;
    void removeConnection(int fd) noexcept;
    void appendPollArgs(std::vector<pollfd>& args) const;
};

#endif
