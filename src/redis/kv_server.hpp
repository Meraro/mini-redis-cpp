/**
 * @file
 * @brief Connection lifecycle, idle timers and the poll loop for the RESP service.
 */
#ifndef KV_SERVER_H
#define KV_SERVER_H

#include "net/server.hpp"
#include "net/connection.hpp"
#include "command_executor.hpp"

#include <chrono>
#include <cstdint>
#include <list>
#include <memory>
#include <poll.h>
#include <string>
#include <vector>

/** @brief Own connections and idle timers, coordinating parsing, execution and RESP output through poll. */
class KvServer {
public:
    /** @brief Initialize the listener and executor, then make the listener nonblocking. */
    KvServer(const std::string& ip, std::uint16_t port,
               int domain = AF_INET, int backlog = SOMAXCONN,
               KeyValueStore::Backend backend = KeyValueStore::Backend::HashTable,
               ReclaimOptions reclaimOptions = {});

    /** @brief Run indefinitely, processing I/O and timers; unrecoverable listener/poll failures propagate. */
    void run();

private:
    /** @brief Describe one request attempt; only Processed allows immediate processing of the next buffered request. */
    enum class RequestResult {
        NeedMoreData,
        Processed,
        ProtocolError,
        EncodingError,
        NotImplemented
    };

    using Clock = std::chrono::steady_clock;
    static constexpr auto kIdleTimeout = std::chrono::seconds{60};

    /**
     * @brief Keep transport ownership with server-side activity metadata.
     * idlePosition is valid only while connection is registered in idleOrder_.
     */
    struct ManagedConnection {
        std::unique_ptr<Connection> connection;
        Clock::time_point lastActive{};
        std::list<int>::iterator idlePosition{};
    };

    TcpServer server_;
    std::list<int> idleOrder_; ///< Oldest activity first; fixed timeouts preserve deadline order.
    std::vector<ManagedConnection> connections_; ///< FD-indexed slots; empty slots are retained for reuse.
    CommandExecutor executor_; ///< One database shared by all client connections.

    /** @brief Register one accepted connection, completing allocations before publishing it; EAGAIN returns false. */
    bool acceptAndStore();
    /** @brief Handle readiness and complete requests; return false when the connection must be removed. */
    bool handleConnection(Connection& connection, short ready);
    /** @brief Borrow a registered connection; invalid, out-of-range or empty slots return nullptr. */
    [[nodiscard]]
    Connection* findConnection(int fd) noexcept;
    /** @brief Unlink idle registration before releasing the connection; ignore already-removed descriptors. */
    void removeConnection(int fd) noexcept;
    /** @brief Append the listener and active connections with their current read/write interests. */
    void appendPollArgs(std::vector<pollfd>& args) const;
    /** @brief Refresh activity after transferred bytes and move the connection to the idle list tail. */
    void touchConnection(int fd, Clock::time_point now) noexcept;
    /** @brief Round up the nearest idle or key-expiration deadline to milliseconds; return -1 for none or 0 if already due. */
    [[nodiscard]] int nextTimeoutMs(Clock::time_point now) const noexcept;
    /** @brief Remove due connections from the list front, stopping at the first future deadline. */
    void processTimeouts(Clock::time_point now) noexcept;
    /** @brief Process idle deadlines and a bounded batch of expired database keys. */
    void processTimers(Clock::time_point now);
	
    /**
     * @brief Parse, execute and enqueue one response before consuming exactly that request's bytes.
     * NeedMoreData retains input and returns control to the event loop.
     */
    RequestResult tryOneRequest(Connection& connection);
};

#endif
