/**
 * @file
 * @brief Legacy length-prefixed learning protocol; incompatible with KvServer RESP2.
 */
#ifndef SIMPLE_PROTOCOL_H
#define SIMPLE_PROTOCOL_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/** @brief Legacy frames use a 32-bit body length and host-native integer byte order, not RESP. */
namespace simple_protocol {
using Request = std::vector<std::string>;

/** @brief Split learning input on ASCII whitespace without interpreting quotes or escapes. */
[[nodiscard]]
Request commandToRequest(std::string_view command);

enum class Status : std::uint32_t {
    Ok = 0,
    Error = 1,
    NotFound = 2
};
/** @brief Own a result body; absence is represented by the status code rather than optional data. */
struct Response {
    Status status = Status::Ok;
    std::string data;
};

enum class RequestResult { 
    NeedMoreData,
    Ready,
    Processed,
    ProtocolError,
    EncodingError,
};

/** @brief Describe the first frame; body borrows the input storage and must not outlive it. */
struct FrameResult {
    RequestResult state = RequestResult::NeedMoreData;
    std::string_view body;
    std::size_t frameSize = 0;
};

/**
 * @brief Check header and body availability without consuming input.
 * body and frameSize are meaningful only for Ready; this does not validate body arguments.
 */
[[nodiscard]]
FrameResult extractFrame(std::string_view data);


inline constexpr std::size_t HeaderSize = sizeof(std::uint32_t);
inline constexpr std::size_t MaxBodySize = 4096;

/** @brief Encode argument count, lengths and bytes, returning nullopt on body-size limit violations. */
[[nodiscard]]
std::optional<std::string> encodeRequest(const Request& args);
/** @brief Encode status and result bytes in one length-prefixed frame, or return nullopt if oversized. */
[[nodiscard]]
std::optional<std::string> encodeResponse(const Response& response);
/** @brief Read an exactly HeaderSize-byte header and reject invalid or oversized lengths. */
[[nodiscard]]
std::optional<uint32_t> readBodyLength(std::string_view header);
/** @brief Inspect the first header without requiring the body to have arrived. */
[[nodiscard]]
std::optional<std::uint32_t> getBodyLength(std::string_view data);
/**
 * @brief Parse an owning argument list from the body without its outer length header.
 * Reject invalid counts, lengths and trailing bytes with nullopt.
 */
[[nodiscard]]
std::optional<Request> parseRequestBody(std::string_view body);
[[nodiscard]]
/** @brief Check frame completeness only; Ready does not imply a valid request body. */
RequestResult hasEnoughData(std::string_view data);
/** @brief Print argument bytes with control characters escaped. */
void printRequest(const simple_protocol::Request& request);

}
#endif 
