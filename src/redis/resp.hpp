/**
 * @file
 * @brief RESP2 wire values, owning command arguments, parser results and encoder contracts.
 */
#ifndef MINIREDIS_RESP_HPP
#define MINIREDIS_RESP_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace resp {

/** @brief Own the command name and arguments in wire order, independently of the receive buffer. */
using Request = std::vector<std::string>;

/** @brief Project-specific array limit shared by parsing and encoding, not a general Redis database limit. */
inline constexpr std::size_t MaxArgumentCount = 1024;
inline constexpr std::size_t MaxBulkStringSize = 512 * 1024 * 1024;
inline constexpr std::size_t MaxNestingDepth = 64;
inline constexpr std::size_t MaxTotalValues = 4096;
inline constexpr std::size_t MaxLineSize = 64 * 1024;
inline constexpr std::size_t MaxEncodedValueSize = MaxBulkStringSize + MaxLineSize;

/** @brief Single-line success text such as OK or PONG; CR/LF are rejected when encoding. */
struct SimpleString { std::string text; };
/** @brief Single-line command error; distinct from a malformed incoming protocol frame. */
struct Error { std::string message; };
/** @brief Length-prefixed binary text; empty data is valid and differs from null. */
struct BulkString { std::string data; };
/** @brief RESP2 null bulk string ($-1), distinct from an empty BulkString. */
struct NullBulkString {};
/** @brief RESP2 null array (*-1), distinct from an array with zero elements. */
struct NullArray {};

/**
 * @brief Represent a wire value, with recursively owned heterogeneous arrays.
 * This is not the database's RedisValue representation.
 */
struct Value {
    using Array = std::vector<Value>;
    using Storage = std::variant<SimpleString, Error, std::int64_t, BulkString,
                                 NullBulkString, Array, NullArray>;
    Storage data;
};

/** @brief Distinguish incomplete input, completion and invalid input; NotImplemented is a legacy skeleton state. */
enum class ParseStatus { NeedMoreData, Complete, ProtocolError, NotImplemented };

/** @brief Expose a value and consumed length only on completion; incomplete/error results consume zero bytes. */
struct ValueParseResult {
    ParseStatus status = ParseStatus::NeedMoreData;
    std::optional<Value> value;
    std::size_t consumed = 0;
};

/**
 * @brief Parse the first RESP2 value, including nested arrays.
 * The caller consumes the returned length; following pipelined bytes remain untouched.
 */
[[nodiscard]]
ValueParseResult parseValue(std::string_view data);

/**
 * @brief Serialize a complete value within content, size and depth limits.
 * Return nullopt without exposing partial output on validation failure; allocation exceptions still propagate.
 */
[[nodiscard]]
std::optional<std::string> encodeValue(const Value& value);

/** @brief Own a parsed command; request and consumed are actionable only when status is Complete. */
struct ParseResult {
    ParseStatus status = ParseStatus::NotImplemented;
    Request request;
    std::size_t consumed = 0;
};

/**
 * @brief Require a RESP array of non-null Bulk Strings as a command.
 * A valid generic RESP value can still be an invalid command shape.
 */
[[nodiscard]]
ParseResult parseCommand(std::string_view data);

/** @brief Compatibility alias for parseCommand; no outer four-byte length header is used. */
[[nodiscard]]
ParseResult parseRequest(std::string_view data);

/** @brief Encode one line, rejecting CR/LF with nullopt. */
[[nodiscard]]
std::optional<std::string> encodeSimpleString(std::string_view text);

/** @brief Encode an Error line, rejecting CR/LF in its message. */
[[nodiscard]]
std::optional<std::string> encodeError(std::string_view message);
/** @brief Encode a signed integer; the current implementation adds an explicit + for positive values. */
[[nodiscard]]
std::string encodeInteger(std::int64_t value);
/**
 * @brief Encode raw bytes while preserving empty data, NUL and CRLF.
 * This primitive does not enforce aggregate resource limits; service responses use encodeValue.
 */
[[nodiscard]]
std::string encodeBulkString(std::string_view data);
/** @brief Encode null separately from an empty string. */
[[nodiscard]]
std::string encodeNullBulkString();

} // namespace resp

#endif
