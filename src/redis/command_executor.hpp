/**
 * @file
 * @brief Database ownership and command execution, independent of network I/O.
 */
#ifndef MINIREDIS_COMMAND_EXECUTOR_HPP
#define MINIREDIS_COMMAND_EXECUTOR_HPP

#include "resp.hpp"
#include "storage/key_value_store.hpp"

/**
 * @brief Own the database shared by all connections and implement command semantics.
 * Return protocol values without touching sockets. Concurrent access is not synchronized.
 */
class CommandExecutor {
public:
    using Clock = KeyValueStore::Clock;
    using TimePoint = Clock::time_point;
    /** @brief Initialize an empty database with the selected backend. */
    explicit CommandExecutor(
        KeyValueStore::Backend backend = KeyValueStore::Backend::HashTable);

    /**
     * @brief Validate name/basic arity and dispatch to a handler.
     * Command errors become RESP Error values; allocation and internal storage exceptions propagate.
     * The supplied timestamp is shared by all operations in this synchronous command.
     */
    [[nodiscard]] resp::Value execute(const resp::Request& request, TimePoint now = Clock::now());

    /** @brief Event-loop expiration work, independent of incoming commands. */
    void processTimers(TimePoint now);
    [[nodiscard]] std::optional<TimePoint> nextExpiration() const noexcept;

private:
    static constexpr std::size_t kExpirationWorkBudget = 64;
    KeyValueStore store_;
    TimePoint commandTime_{}; // One consistent timestamp for the synchronous request.

    /** @brief Return PONG or echo the optional argument as a Bulk String. */
    resp::Value executePing(const resp::Request& request);
    /** @brief Store a string, replacing any prior type; SET options are not supported. */
    resp::Value executeSet(const resp::Request& request);
    /** @brief Return a string or null; a SortedSet key yields WRONGTYPE. */
    resp::Value executeGet(const resp::Request& request);
    /** @brief Count actual key deletions regardless of type; duplicate keys are removed only once. */
    resp::Value executeDel(const resp::Request& request);
    /** @brief Count existing key arguments, including repeated occurrences of the same key. */
    resp::Value executeExists(const resp::Request& request);
    /** @brief Return none, string or zset based on presence and stored type. */
    resp::Value executeType(const resp::Request& request);
    /**
     * @brief Validate every score before mutation, then count newly inserted members.
     * Options are unsupported. Allocation failure does not roll back earlier completed members of a batch.
     */
    resp::Value executeZadd(const resp::Request& request);
    /** @brief Return the score as a RESP2 Bulk String, or null for a missing key/member. */
    resp::Value executeZscore(const resp::Request& request);
    /** @brief Count actual member deletions and remove the outer key when the collection becomes empty. */
    resp::Value executeZrem(const resp::Request& request);
    /** @brief Return the member count, or zero for a missing key. */
    resp::Value executeZcard(const resp::Request& request);
    /** @brief Return a zero-based rank or null; WITHSCORE is not implemented. */
    resp::Value executeZrank(const resp::Request& request);
    /**
     * @brief Convert inclusive ranks to offset/count and build an array response.
     * Support negative indexes and WITHSCORES; oversized arrays yield an Error rather than a dropped connection.
     */
    resp::Value executeZrange(const resp::Request& request);
    resp::Value executeExpire(const resp::Request& request);
    resp::Value executePexpire(const resp::Request& request);
    resp::Value executeTtl(const resp::Request& request);
    resp::Value executePttl(const resp::Request& request);
    resp::Value executePersist(const resp::Request& request);
    resp::Value setExpiration(const resp::Request& request, bool seconds);
};

#endif
