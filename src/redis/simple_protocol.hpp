#ifndef SIMPLE_PROTOCOL_H
#define SIMPLE_PROTOCOL_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace simple_protocol {
using Request = std::vector<std::string>;

// Splits on ASCII whitespace; quoting and escaping are not interpreted.
[[nodiscard]]
Request commandToRequest(std::string_view command);

enum class Status : std::uint32_t {
    Ok = 0,
    Error = 1,
    NotFound = 2
};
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

struct FrameResult {
    RequestResult state = RequestResult::NeedMoreData;
    std::string_view body;
    std::size_t frameSize = 0;
};

// Does not consume input. body and frameSize are meaningful only when Ready.
// The returned body borrows data and must not outlive its backing storage.
[[nodiscard]]
FrameResult extractFrame(std::string_view data);


inline constexpr std::size_t HeaderSize = sizeof(std::uint32_t);
inline constexpr std::size_t MaxBodySize = 4096;

[[nodiscard]]
std::optional<std::string> encodeRequest(const Request& args);
[[nodiscard]]
std::optional<std::string> encodeResponse(const Response& response);
[[nodiscard]]
std::optional<uint32_t> readBodyLength(std::string_view header);
// Reads the first frame's header; the body need not have arrived yet.
[[nodiscard]]
std::optional<std::uint32_t> getBodyLength(std::string_view data);
[[nodiscard]]
std::optional<Request> parseRequestBody(std::string_view body);
[[nodiscard]]
// Checks frame completeness only; Ready does not validate the request body.
RequestResult hasEnoughData(std::string_view data);
void printRequest(const simple_protocol::Request& request);

}
#endif 
