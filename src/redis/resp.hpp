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

using Request = std::vector<std::string>;

inline constexpr std::size_t MaxArgumentCount = 1024;
inline constexpr std::size_t MaxBulkStringSize = 512 * 1024 * 1024;
inline constexpr std::size_t MaxNestingDepth = 64;
inline constexpr std::size_t MaxTotalValues = 4096;
inline constexpr std::size_t MaxLineSize = 64 * 1024;
inline constexpr std::size_t MaxEncodedValueSize = MaxBulkStringSize + MaxLineSize;

struct SimpleString { std::string text; };
struct Error { std::string message; };
struct BulkString { std::string data; };
struct NullBulkString {};
struct NullArray {};

struct Value {
    using Array = std::vector<Value>;
    using Storage = std::variant<SimpleString, Error, std::int64_t, BulkString,
                                 NullBulkString, Array, NullArray>;
    Storage data;
};

enum class ParseStatus { NeedMoreData, Complete, ProtocolError, NotImplemented };

struct ValueParseResult {
    ParseStatus status = ParseStatus::NeedMoreData;
    std::optional<Value> value;
    std::size_t consumed = 0;
};

// Parses one RESP2 value, including nested and heterogeneous arrays.
// Partial/error results have no value and consume zero bytes.
[[nodiscard]]
ValueParseResult parseValue(std::string_view data);

// Encodes one RESP2 value, including nested arrays, within the parser's limits.
// Returns nullopt for invalid content or exceeded limits; no partial output.
[[nodiscard]]
std::optional<std::string> encodeValue(const Value& value);

struct ParseResult {
    ParseStatus status = ParseStatus::NotImplemented;
    Request request;
    std::size_t consumed = 0;
};

// Validates a RESP value as a Redis command: an array of non-null bulk strings.
[[nodiscard]]
ParseResult parseCommand(std::string_view data);

// Compatibility entry point; delegates to parseCommand().
// Parse one RESP2 array of bulk strings directly from the receive buffer.
// No outer four-byte length header. Do not consume input inside the parser.
// On Complete, request owns its strings and consumed covers exactly one request.
// On other results, consumed is zero and request is empty.
[[nodiscard]]
ParseResult parseRequest(std::string_view data);

// Implemented: +text\r\n. CR and LF in text are rejected with nullopt.
[[nodiscard]]
std::optional<std::string> encodeSimpleString(std::string_view text);

[[nodiscard]]
std::optional<std::string> encodeError(std::string_view message);
[[nodiscard]]
std::string encodeInteger(std::int64_t value);
[[nodiscard]]
std::string encodeBulkString(std::string_view data);
[[nodiscard]]
std::string encodeNullBulkString();

} // namespace resp

#endif
