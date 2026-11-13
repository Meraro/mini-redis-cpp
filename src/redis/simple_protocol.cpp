/**
 * @file
 * @brief Legacy frames using native-endian 32-bit lengths and binary string arguments.
 */
#include "simple_protocol.hpp"
#include "utility.hpp"

#include <cstddef>
#include <cstring>
#include <iostream>
#include <optional>
#include <utility>

namespace simple_protocol {

Request commandToRequest(std::string_view command) {
    constexpr std::string_view whitespace = " \t\n\r\f\v";
    Request request;
    while (!command.empty()) {
        const auto start = command.find_first_not_of(whitespace);
        if (start == std::string_view::npos) {
            break;
        }
        command.remove_prefix(start);
        const auto end = command.find_first_of(whitespace);
        const auto length = end == std::string_view::npos ? command.size() : end;
        request.emplace_back(command.substr(0, length));
        command.remove_prefix(length);
    }
    return request;
}

/** @brief Append native-order bytes; this is not RESP or portable network-order integer encoding. */
void appendU32(std::string& buffer, std::uint32_t value) {
    buffer.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

/** @brief Copy an integer and advance the borrowed input only when enough bytes are available. */
[[nodiscard]]
std::optional<std::uint32_t> readU32(std::string_view& remaining) {
    constexpr std::size_t len = sizeof(std::uint32_t);
    
    if (remaining.size() < len) {
        return std::nullopt;
    }

    std::uint32_t value = 0;
    std::memcpy(&value, remaining.data(), len);
    remaining.remove_prefix(len);
    return value;
}

/** @brief Copy a fixed-length string; insufficient input leaves the source view unchanged. */
[[nodiscard]]
std::optional<std::string> readString(
    std::string_view& remaining, 
    std::size_t length
) {
    if (remaining.size() < length) {
        return std::nullopt;
    }
    std::string value(remaining.substr(0, length));
    remaining.remove_prefix(length);
    return value;
}

namespace {
/** @brief Calculate body size without overflow; the outer length header is excluded. */
bool requestSize(const Request& args, std::size_t& size) {
    if (args.size() > (MaxBodySize - HeaderSize) / HeaderSize) {
        return false;
    }

    std::size_t bodySize = HeaderSize;
    for (const auto& arg : args) {
        if (HeaderSize > MaxBodySize - bodySize) {
            return false;
        }
        bodySize += HeaderSize;
        if (arg.size() > MaxBodySize - bodySize) {
            return false;
        }
        bodySize += arg.size();
    }
    size = bodySize;
    return true;
}
}

[[nodiscard]] 
std::optional<std::string> encodeRequest(const Request& args) {
    std::size_t bodySize = 0;
    if (!requestSize(args, bodySize)) {
        return std::nullopt;
    }

    std::string encoded;
    encoded.reserve(HeaderSize + bodySize);

    appendU32(encoded, static_cast<std::uint32_t>(bodySize));
    appendU32(encoded, static_cast<std::uint32_t>(args.size()));
    for (const auto& arg : args) {
        appendU32(encoded, static_cast<std::uint32_t>(arg.size()));
        encoded.append(arg.data(), arg.size());
    }

    return encoded;
}

[[nodiscard]]
std::optional<std::string> encodeResponse(const Response& response) {
    constexpr std::size_t statusSize = sizeof(std::uint32_t);
    if (response.data.size() > MaxBodySize - statusSize) {
        return std::nullopt;
    }

    const auto bodySize = statusSize + response.data.size();
    std::string encoded;
    encoded.reserve(HeaderSize + bodySize);

    appendU32(encoded, static_cast<std::uint32_t>(bodySize));
    appendU32(encoded, static_cast<std::uint32_t>(response.status));
    encoded.append(response.data.data(), response.data.size());
    return encoded;
}

[[nodiscard]]
std::optional<uint32_t> readBodyLength(std::string_view header) {
    if (header.size() != HeaderSize) {
        return std::nullopt;
    }
    const auto length = readU32(header);
    if (!length || length.value() > MaxBodySize) {
        return std::nullopt;
    }

    return length;
}

std::optional<std::uint32_t> getBodyLength(std::string_view data) {
    if (data.size() < HeaderSize) {
        return std::nullopt;
    }
    return readBodyLength(data.substr(0, HeaderSize));
}

[[nodiscard]]
std::optional<Request> parseRequestBody(std::string_view body) {
    if (body.size() > MaxBodySize) {
        return std::nullopt;
    }

    const auto argSize = readU32(body);
    if (!argSize) {
        return std::nullopt;
    }
    const auto size = static_cast<std::size_t>(*argSize);
    if (size > body.size() / HeaderSize) {
        return std::nullopt;
    }

    Request requests;
    requests.reserve(size);
    
    for (std::size_t i = 0; i < size; ++i) {
        const auto length = readU32(body);
        if (!length) {
            return std::nullopt;
        }
        const auto len = static_cast<std::size_t>(*length);
        auto r = readString(body, len);
        if (!r) {
            return std::nullopt;
        }
        requests.push_back(std::move(*r));
    }

    if (!body.empty()) {
        return std::nullopt;
    }

    return requests;
}

FrameResult extractFrame(std::string_view data) {
    if (data.size() < HeaderSize) {
        return {RequestResult::NeedMoreData, {}, 0};
    }

    const auto length = getBodyLength(data);
    if (!length) {
        return {RequestResult::ProtocolError, {}, 0};
    }

    if (data.size() - HeaderSize < *length) {
        return {RequestResult::NeedMoreData, {}, 0};
    }
    return {RequestResult::Ready, data.substr(HeaderSize, *length),
            HeaderSize + static_cast<std::size_t>(*length)};
}

RequestResult hasEnoughData(std::string_view data) {
    return extractFrame(data).state;
}

void printRequest(const simple_protocol::Request& request) {
    for (const auto& r: request) {
        std::cout << dev::escapeBytes(r) << " ";
    }
    std::cout << '\n';
}

}
