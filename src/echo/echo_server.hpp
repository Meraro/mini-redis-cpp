/**
 * @file
 * @brief Learning server that echoes complete length-prefixed frames, separate from RESP.
 */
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

/** @brief Own an event loop and connections for the learning frame protocol, not Redis commands. */
class EchoServer {
public:
    /** @brief Create a listener and configure it for nonblocking event processing. */
    EchoServer(const std::string& ip, std::uint16_t port,
               int domain = AF_INET, int backlog = SOMAXCONN);

    /** @brief Poll connections and echo complete frames indefinitely. */
    void run();

private:
    enum class RequestResult { NeedMoreData, Processed, ProtocolError };
    static constexpr std::size_t kMaxMessageSize = 4096;

    TcpServer server_;
    std::vector<std::unique_ptr<Connection>> connections_;

    bool acceptAndStore();
    /** @brief Advance I/O and frame processing; false requests connection cleanup. */
    bool handleConnection(Connection& connection, short ready);
    /** @brief Queue and consume only the first complete frame, including its native-order length header. */
    RequestResult tryOneRequest(Connection& connection);
    Connection* findConnection(int fd) noexcept;
    void removeConnection(int fd) noexcept;
    void appendPollArgs(std::vector<pollfd>& args) const;
};

#endif
