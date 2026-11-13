#ifndef KV_SERVER_H
#define KV_SERVER_H

#include "net/server.hpp"
#include "net/connection.hpp"
#include "resp.hpp"
#include "command_executor.hpp"

#include <chrono>
#include <cstdint>
#include <list>
#include <memory>
#include <poll.h>
#include <string>
#include <vector>

class KvServer {
public:
    KvServer(const std::string& ip, std::uint16_t port,
               int domain = AF_INET, int backlog = SOMAXCONN,
               KeyValueStore::Backend backend = KeyValueStore::Backend::HashTable);

    void run();

private:
    enum class RequestResult {
        NeedMoreData,
        Processed,
        ProtocolError,
        EncodingError,
        NotImplemented
    };

    using Clock = std::chrono::steady_clock;
    static constexpr auto kIdleTimeout = std::chrono::seconds{60};

    struct ManagedConnection {
        std::unique_ptr<Connection> connection;
        Clock::time_point lastActive{};
        std::list<int>::iterator idlePosition{};
    };

    TcpServer server_;
    std::list<int> idleOrder_;
    std::vector<ManagedConnection> connections_;
    CommandExecutor executor_;

    bool acceptAndStore();
    bool handleConnection(Connection& connection, short ready);
    [[nodiscard]]
    Connection* findConnection(int fd) noexcept;
    void removeConnection(int fd) noexcept;
    void appendPollArgs(std::vector<pollfd>& args) const;
    void touchConnection(int fd, Clock::time_point now) noexcept;
    [[nodiscard]] int nextTimeoutMs(Clock::time_point now) const noexcept;
    void processTimeouts(Clock::time_point now) noexcept;
	
    RequestResult tryOneRequest(Connection& connection);
};

#endif
