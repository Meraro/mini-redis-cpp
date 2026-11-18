/**
 * @file
 * @brief Command dispatch, argument validation, storage operations and RESP response construction.
 */
#include "command_executor.hpp"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace {
/** @brief Compare command names in ASCII case-insensitively; never normalize keys or members this way. */
bool iequals(std::string_view left, std::string_view right) noexcept {
    if (left.size() != right.size()) return false;
    const auto lower = [](unsigned char c) {
        return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
    };
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (lower(left[i]) != lower(right[i])) return false;
    }
    return true;
}

resp::Value wrongArity(std::string_view command) {
    return {resp::Error{"ERR wrong number of arguments for '" +
                        std::string(command) + "' command"}};
}

resp::Value wrongType() {
    return {resp::Error{
        "WRONGTYPE Operation against a key holding the wrong kind of value"}};
}

/**
 * @brief Consume a whole score string, rejecting NaN, whitespace, overflow and underflow to zero.
 * Explicit infinities are valid. The process is assumed to retain the default C numeric locale.
 */
std::optional<double> parseScore(const std::string& text) {
    if (text.empty()) return std::nullopt;
    const auto first = static_cast<unsigned char>(text.front());
    if (first == ' ' || (first >= '\t' && first <= '\r')) return std::nullopt;

    // Like Redis string2d, require a complete number and reject NaN/overflow
    // and underflow to zero. The server keeps the default C numeric locale.
    char* end = nullptr;
    errno = 0;
    const double score = std::strtod(text.c_str(), &end);
    if (end != text.data() + text.size() || std::isnan(score) ||
        (errno == ERANGE && (std::isinf(score) || score == 0))) {
        return std::nullopt;
    }
    return score;
}

/** @brief Parse canonical signed decimal integers, rejecting spellings such as +1, 01 and -0. */
std::optional<std::int64_t> parseInteger(std::string_view text) {
    // Redis integer arguments use canonical decimal spelling.
    if (text.empty() || (text.size() > 1 && text.front() == '0') ||
        (text.size() > 1 && text.front() == '-' && text[1] == '0')) {
        return std::nullopt;
    }
    std::int64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

/** @brief Preserve double round trips; decimal spelling may differ from Redis output. */
std::string formatScore(double score) {
    if (score == 0) return "0";
    if (std::isinf(score)) return score < 0 ? "-inf" : "inf";
    // Preserve all double bits when clients parse this RESP2 bulk string.
    char buffer[128];
    const int count = std::snprintf(buffer, sizeof(buffer), "%.*g",
        std::numeric_limits<double>::max_digits10, score);
    return std::string(buffer, static_cast<std::size_t>(count));
}

/** @brief Translate Redis negative/inclusive ranks to zero-based offset/count; count zero means empty. */
std::pair<std::size_t, std::size_t> normalizeRange(
    std::int64_t start, std::int64_t stop, std::size_t size) noexcept {
    if (size == 0) return {0, 0};
    const auto length = static_cast<std::int64_t>(size);
    if (start < 0) start += length;
    if (stop < 0) stop += length;
    if (start < 0) start = 0;
    if (stop < 0 || start >= length || start > stop) return {0, 0};
    if (stop >= length) stop = length - 1;
    return {static_cast<std::size_t>(start), static_cast<std::size_t>(stop - start + 1)};
}
} // namespace

CommandExecutor::CommandExecutor(KeyValueStore::Backend backend, ReclaimOptions reclaimOptions)
    : store_(backend, reclaimOptions) {}

void CommandExecutor::waitForReclamation() {
    store_.waitForReclamation();
}

resp::Value CommandExecutor::execute(const resp::Request& request, TimePoint now) {
    commandTime_ = now;
    store_.maintenanceStep();
    processTimers(now);
    if (request.empty()) return {resp::Error{"ERR empty command"}};

    using Handler = resp::Value (CommandExecutor::*)(const resp::Request&);
    struct Command {
        std::string_view name;
        std::size_t minimum;
        std::size_t maximum; // Zero means no upper arity bound.
        Handler handler;
    };
    static constexpr Command commands[] = {
        {"ping", 1, 2, &CommandExecutor::executePing},
        {"set", 3, 3, &CommandExecutor::executeSet},
        {"get", 2, 2, &CommandExecutor::executeGet},
        {"del", 2, 0, &CommandExecutor::executeDel},
        {"exists", 2, 0, &CommandExecutor::executeExists},
        {"type", 2, 2, &CommandExecutor::executeType},
        {"expire", 3, 3, &CommandExecutor::executeExpire},
        {"pexpire", 3, 3, &CommandExecutor::executePexpire},
        {"ttl", 2, 2, &CommandExecutor::executeTtl},
        {"pttl", 2, 2, &CommandExecutor::executePttl},
        {"persist", 2, 2, &CommandExecutor::executePersist},
        {"zadd", 4, 0, &CommandExecutor::executeZadd},
        {"zscore", 3, 3, &CommandExecutor::executeZscore},
        {"zrem", 3, 0, &CommandExecutor::executeZrem},
        {"zcard", 2, 2, &CommandExecutor::executeZcard},
        {"zrank", 3, 3, &CommandExecutor::executeZrank},
        {"zrange", 4, 0, &CommandExecutor::executeZrange},
    };
    for (const auto& command : commands) {
        if (!iequals(request[0], command.name)) continue;
        if (request.size() < command.minimum ||
            (command.maximum != 0 && request.size() > command.maximum)) {
            return wrongArity(command.name);
        }
        return (this->*command.handler)(request);
    }
    return {resp::Error{"ERR unknown command"}};
}

resp::Value CommandExecutor::executePing(const resp::Request& request) {
    if (request.size() == 1) return {resp::SimpleString{"PONG"}};
    return {resp::BulkString{request[1]}};
}

resp::Value CommandExecutor::executeSet(const resp::Request& request) {
    // SET replaces any prior value, including a SortedSet.
    store_.set(request[1], RedisValue{request[2]});
    return {resp::SimpleString{"OK"}};
}

resp::Value CommandExecutor::executeGet(const resp::Request& request) {
    const auto* value = store_.get(request[1], commandTime_);
    if (!value) return {resp::NullBulkString{}};
    const auto* text = std::get_if<std::string>(&value->data);
    return text ? resp::Value{resp::BulkString{*text}} : wrongType();
}

resp::Value CommandExecutor::executeDel(const resp::Request& request) {
    std::int64_t removed = 0;
    for (std::size_t i = 1; i < request.size(); ++i) removed += store_.erase(request[i], commandTime_);
    return {removed};
}

resp::Value CommandExecutor::executeExists(const resp::Request& request) {
    std::int64_t count = 0;
    for (std::size_t i = 1; i < request.size(); ++i) count += store_.exists(request[i], commandTime_);
    return {count};
}

resp::Value CommandExecutor::executeType(const resp::Request& request) {
    const auto* value = store_.get(request[1], commandTime_);
    if (!value) return {resp::SimpleString{"none"}};
    return {resp::SimpleString{
        std::holds_alternative<std::string>(value->data) ? "string" : "zset"}};
}

resp::Value CommandExecutor::executeZadd(const resp::Request& request) {
    if ((request.size() - 2) % 2 != 0) return wrongArity("zadd");

    // Validate the whole request before creating a key or modifying scores.
    std::vector<double> scores;
    scores.reserve((request.size() - 2) / 2);
    for (std::size_t i = 2; i < request.size(); i += 2) {
        const auto score = parseScore(request[i]);
        if (!score) return {resp::Error{"ERR value is not a valid float"}};
        scores.push_back(*score);
    }

    auto* value = store_.get(request[1], commandTime_);
    auto* set = value ? std::get_if<SortedSet>(&value->data) : nullptr;
    if (value && !set) return wrongType();

    std::int64_t added = 0;
    if (!set) {
        // Publish a new key only after populating its SortedSet successfully.
        SortedSet created;
        for (std::size_t i = 0; i < scores.size(); ++i) {
            added += created.insert_or_assign(request[3 + 2 * i], scores[i]);
        }
        store_.set(request[1], RedisValue{std::move(created)});
    } else {
        for (std::size_t i = 0; i < scores.size(); ++i) {
            added += set->insert_or_assign(request[3 + 2 * i], scores[i]);
        }
    }
    return {added};
}

resp::Value CommandExecutor::executeZscore(const resp::Request& request) {
    const auto* value = store_.get(request[1], commandTime_);
    if (!value) return {resp::NullBulkString{}};
    const auto* set = std::get_if<SortedSet>(&value->data);
    if (!set) return wrongType();
    const auto score = set->score(request[2]);
    if (!score) return {resp::NullBulkString{}};
    return {resp::BulkString{formatScore(*score)}};
}

resp::Value CommandExecutor::executeZrem(const resp::Request& request) {
    auto* value = store_.get(request[1], commandTime_);
    if (!value) return {std::int64_t{0}};
    auto* set = std::get_if<SortedSet>(&value->data);
    if (!set) return wrongType();
    std::int64_t removed = 0;
    for (std::size_t i = 2; i < request.size(); ++i) removed += set->erase(request[i]);
    if (set->empty()) (void)store_.erase(request[1], commandTime_);
    return {removed};
}

resp::Value CommandExecutor::executeZcard(const resp::Request& request) {
    const auto* value = store_.get(request[1], commandTime_);
    if (!value) return {std::int64_t{0}};
    const auto* set = std::get_if<SortedSet>(&value->data);
    if (!set) return wrongType();
    return {static_cast<std::int64_t>(set->size())};
}

resp::Value CommandExecutor::executeZrank(const resp::Request& request) {
    const auto* value = store_.get(request[1], commandTime_);
    if (!value) return {resp::NullBulkString{}};
    const auto* set = std::get_if<SortedSet>(&value->data);
    if (!set) return wrongType();
    const auto rank = set->rank(request[2]);
    if (!rank) return {resp::NullBulkString{}};
    return {static_cast<std::int64_t>(*rank)};
}

resp::Value CommandExecutor::executeZrange(const resp::Request& request) {
    const auto start = parseInteger(request[2]);
    const auto stop = parseInteger(request[3]);
    if (!start || !stop) return {resp::Error{"ERR value is not an integer or out of range"}};
    if (request.size() > 5 || (request.size() == 5 && !iequals(request[4], "WITHSCORES"))) {
        return {resp::Error{"ERR syntax error"}};
    }
    const bool withScores = request.size() == 5;
    const auto* value = store_.get(request[1], commandTime_);
    if (!value) return {resp::Value::Array{}};
    const auto* set = std::get_if<SortedSet>(&value->data);
    if (!set) return wrongType();

    const auto [offset, count] = normalizeRange(*start, *stop, set->size());
    const std::size_t fields = withScores ? 2 : 1;
    // Respect the existing RESP encoder's array limit without dropping clients.
    if (count > resp::MaxArgumentCount / fields) {
        return {resp::Error{"ERR response exceeds supported size"}};
    }
    auto entries = set->range(offset, count);
    resp::Value::Array result;
    result.reserve(entries.size() * fields);
    for (auto& entry : entries) {
        result.push_back(resp::Value{resp::BulkString{std::move(entry.second)}});
        if (withScores) result.push_back(resp::Value{resp::BulkString{formatScore(entry.first)}});
    }
    return {std::move(result)};
}

void CommandExecutor::processTimers(TimePoint now) {
    store_.processExpired(now, kExpirationWorkBudget);
}

std::optional<CommandExecutor::TimePoint> CommandExecutor::nextExpiration() const noexcept {
    return store_.nextExpiration();
}

resp::Value CommandExecutor::setExpiration(const resp::Request& request, bool seconds) {
    const auto duration = parseInteger(request[2]);
    if (!duration) return {resp::Error{"ERR value is not an integer or out of range"}};
    // Nonpositive EXPIRE values can be handled directly without multiplying.
    if (*duration <= 0) {
        return {static_cast<std::int64_t>(store_.expire(request[1], std::chrono::milliseconds{0}, commandTime_))};
    }
    if (seconds && *duration > std::numeric_limits<std::int64_t>::max() / 1000) {
        return {resp::Error{"ERR invalid expire time"}};
    }
    const auto milliseconds = seconds ? *duration * 1000 : *duration;
    try {
        return {static_cast<std::int64_t>(store_.expire(request[1],
            std::chrono::milliseconds{milliseconds}, commandTime_))};
    } catch (const std::out_of_range&) {
        return {resp::Error{"ERR invalid expire time"}};
    }
}

resp::Value CommandExecutor::executeExpire(const resp::Request& request) {
    return setExpiration(request, true);
}

resp::Value CommandExecutor::executePexpire(const resp::Request& request) {
    return setExpiration(request, false);
}

resp::Value CommandExecutor::executeTtl(const resp::Request& request) {
    const auto milliseconds = store_.ttl(request[1], commandTime_);
    // Redis rounds TTL to the nearest second; quotient/remainder avoids overflow.
    return {milliseconds < 0 ? milliseconds : milliseconds / 1000 + (milliseconds % 1000 >= 500)};
}

resp::Value CommandExecutor::executePttl(const resp::Request& request) {
    return {store_.ttl(request[1], commandTime_)};
}

resp::Value CommandExecutor::executePersist(const resp::Request& request) {
    return {static_cast<std::int64_t>(store_.persist(request[1], commandTime_))};
}
