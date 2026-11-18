/**
 * @file
 * @brief Recursive RESP2 parsing/encoding with completeness checks and resource limits.
 */
#include "resp.hpp"

#include <charconv>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace {
    /**
     * @brief Borrow the bytes preceding CRLF and advance offset only for a complete line.
     * A final bare CR needs more data; a bare LF or invalid CRLF is a protocol error.
     */
    resp::ParseStatus readLine(
        std::string_view data,
        std::size_t& offset,
        std::string_view& line
    ) {
        if (offset > data.size()) {
            throw std::out_of_range("readLine offset exceeds input size");
        }

        const auto lineEnd = data.find_first_of("\r\n", offset);
        if (lineEnd == std::string_view::npos) {
            return data.size() - offset > resp::MaxLineSize
                ? resp::ParseStatus::ProtocolError : resp::ParseStatus::NeedMoreData;
        }
        if (lineEnd - offset > resp::MaxLineSize) {
            return resp::ParseStatus::ProtocolError;
        }

        if (data[lineEnd] == '\n') {
            return resp::ParseStatus::ProtocolError;
        }
        if (data.size() - lineEnd < 2) {
            return resp::ParseStatus::NeedMoreData;
        }
        if (data[lineEnd + 1] != '\n') {
            return resp::ParseStatus::ProtocolError;
        }

        line = data.substr(offset, lineEnd - offset);
        offset = lineEnd + 2;

        return resp::ParseStatus::Complete;
    }

    /** @brief Read a length/count, checking overflow before multiplication and addition. */
    std::optional<std::size_t> parseNonNegativeDecimal(std::string_view digits) {
        if (digits.empty()) {
            return std::nullopt;
        }

        constexpr auto maxValue = std::numeric_limits<std::size_t>::max();
        std::size_t value = 0;
        for (const char character : digits) {
            if (character < '0' || character > '9') {
                return std::nullopt;
            }
            const auto digit = static_cast<std::size_t>(character - '0');
            if (value > (maxValue - digit) / 10) {
                return std::nullopt;
            }
            value = value * 10 + digit;
        }
        return value;
    }

    /** @brief Read a signed RESP integer with full-input and 64-bit range checks. */
    std::optional<std::int64_t> parseInteger(std::string_view digits) {
        if (digits.empty()) {
            return std::nullopt;
        }
        if (digits.front() == '+') {
            digits.remove_prefix(1);
            if (digits.empty() || digits.front() < '0' || digits.front() > '9') {
                return std::nullopt;
            }
        }
        std::int64_t value = 0;
        const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), value);
        if (result.ec != std::errc{} || result.ptr != digits.data() + digits.size()) {
            return std::nullopt;
        }
        return value;
    }

    /**
     * @brief Dispatch one value by its type marker using a local parsing cursor.
     * Publish offset/value only on success; depth and remainingValues bound recursion and work.
     */
    resp::ParseStatus readValue(
        std::string_view data,
        std::size_t& offset,
        resp::Value& value,
        std::size_t depth,
        std::size_t& remainingValues
    );

    // The header excludes the type marker; offset points to the payload.
    // Commit the value and offset only after parsing succeeds.
    /** @brief Validate payload length and trailing CRLF, committing body offset/value only on success. */
    resp::ParseStatus readBulkString(
        std::string_view data,
        std::string_view content,
        std::size_t& offset,
        resp::Value& value
    ) {
        using resp::ParseStatus;
        if (content == "-1") {
            value.data = resp::NullBulkString{};
            return ParseStatus::Complete;
        }
        const auto length = parseNonNegativeDecimal(content);
        if (!length || *length > resp::MaxBulkStringSize ||
            resp::MaxEncodedValueSize - offset < 2 ||
            *length > resp::MaxEncodedValueSize - offset - 2) {
            return ParseStatus::ProtocolError;
        }
        if (*length > data.size() - offset) {
            return ParseStatus::NeedMoreData;
        }
        const auto payloadEnd = offset + *length;
        if (payloadEnd == data.size()) {
            return ParseStatus::NeedMoreData;
        }
        if (data[payloadEnd] != '\r') {
            return ParseStatus::ProtocolError;
        }
        if (data.size() - payloadEnd < 2) {
            return ParseStatus::NeedMoreData;
        }
        if (data[payloadEnd + 1] != '\n') {
            return ParseStatus::ProtocolError;
        }
        value.data = resp::BulkString{std::string(data.substr(offset, *length))};
        offset = payloadEnd + 2;
        return ParseStatus::Complete;
    }

    /** @brief Build a local recursive array before publishing it, enforcing shared depth/value budgets. */
    resp::ParseStatus readArray(
        std::string_view data,
        std::string_view content,
        std::size_t& offset,
        resp::Value& value,
        std::size_t depth,
        std::size_t& remainingValues
    ) {
        using resp::ParseStatus;
        if (content == "-1") {
            value.data = resp::NullArray{};
            return ParseStatus::Complete;
        }
        const auto count = parseNonNegativeDecimal(content);
        if (!count || *count > resp::MaxArgumentCount || *count > remainingValues) {
            return ParseStatus::ProtocolError;
        }
        auto cursor = offset;
        resp::Value::Array elements;
        elements.reserve(*count);
        for (std::size_t i = 0; i < *count; ++i) {
            resp::Value element;
            const auto status = readValue(data, cursor, element, depth + 1, remainingValues);
            if (status != ParseStatus::Complete) {
                return status;
            }
            elements.push_back(std::move(element));
        }
        value.data = std::move(elements);
        offset = cursor;
        return ParseStatus::Complete;
    }

    resp::ParseStatus readValue(
        std::string_view data,
        std::size_t& offset,
        resp::Value& value,
        std::size_t depth,
        std::size_t& remainingValues
    ) {
        using resp::ParseStatus;
        if (depth > resp::MaxNestingDepth || remainingValues == 0 ||
            offset >= resp::MaxEncodedValueSize) {
            return ParseStatus::ProtocolError;
        }
        if (offset == data.size()) {
            return ParseStatus::NeedMoreData;
        }
        const char type = data[offset];
        if (std::string_view("+-:$*").find(type) == std::string_view::npos) {
            return ParseStatus::ProtocolError;
        }

        auto cursor = offset;
        std::string_view header;
        auto status = readLine(data, cursor, header);
        if (status != ParseStatus::Complete) {
            return status;
        }
        if (cursor > resp::MaxEncodedValueSize) {
            return ParseStatus::ProtocolError;
        }
        --remainingValues;
        const auto content = header.substr(1);
        resp::Value parsed;
        switch (type) {
        case '+':
            parsed.data = resp::SimpleString{std::string(content)};
            break;
        case '-':
            parsed.data = resp::Error{std::string(content)};
            break;
        case ':': {
            const auto integer = parseInteger(content);
            if (!integer) {
                return ParseStatus::ProtocolError;
            }
            parsed.data = *integer;
            break;
        }
        case '$':
            status = readBulkString(data, content, cursor, parsed);
            break;
        case '*':
            status = readArray(data, content, cursor, parsed, depth, remainingValues);
            break;
        }
        if (status != ParseStatus::Complete) {
            return status;
        }

        value = std::move(parsed);
        offset = cursor;
        return ParseStatus::Complete;
    }

    /** @brief Append only within the aggregate byte limit; partial output stays inside the top-level encoder. */
    bool appendEncodedPart(std::string& output, std::string_view part) {
        if (part.size() > resp::MaxEncodedValueSize - output.size()) {
            return false;
        }
        output.append(part);
        return true;
    }

    /** @brief Visit the active variant and recursively encode arrays with depth and total-value budgets. */
    bool appendValue(
        const resp::Value& value,
        std::string& output,
        std::size_t depth,
        std::size_t& remainingValues
    ) {
        if (depth > resp::MaxNestingDepth || remainingValues == 0 ||
            value.data.valueless_by_exception()) {
            return false;
        }
        --remainingValues;

        return std::visit([&](const auto& item) -> bool {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, resp::SimpleString>) {
                // readLine's limit includes the leading type marker.
                if (item.text.size() >= resp::MaxLineSize) {
                    return false;
                }
                const auto encoded = resp::encodeSimpleString(item.text);
                return encoded && appendEncodedPart(output, *encoded);
            } else if constexpr (std::is_same_v<T, resp::Error>) {
                if (item.message.size() >= resp::MaxLineSize) {
                    return false;
                }
                const auto encoded = resp::encodeError(item.message);
                return encoded && appendEncodedPart(output, *encoded);
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                return appendEncodedPart(output, resp::encodeInteger(item));
            } else if constexpr (std::is_same_v<T, resp::BulkString>) {
                if (item.data.size() > resp::MaxBulkStringSize) {
                    return false;
                }
                // Append the payload directly, avoiding a temporary bulk copy.
                return appendEncodedPart(output, "$" + std::to_string(item.data.size()) + "\r\n") &&
                       appendEncodedPart(output, item.data) &&
                       appendEncodedPart(output, "\r\n");
            } else if constexpr (std::is_same_v<T, resp::NullBulkString>) {
                return appendEncodedPart(output, resp::encodeNullBulkString());
            } else if constexpr (std::is_same_v<T, resp::Value::Array>) {
                if (item.size() > resp::MaxArgumentCount || item.size() > remainingValues) {
                    return false;
                }
                if (!appendEncodedPart(output, "*" + std::to_string(item.size()) + "\r\n")) {
                    return false;
                }
                for (const auto& element : item) {
                    if (!appendValue(element, output, depth + 1, remainingValues)) {
                        return false;
                    }
                }
                return true;
            } else if constexpr (std::is_same_v<T, resp::NullArray>) {
                return appendEncodedPart(output, "*-1\r\n");
            } else {
                static_assert(std::is_same_v<T, void>, "Unhandled RESP value type");
            }
        }, value.data);
    }
}

namespace resp {

std::optional<std::string> encodeValue(const Value& value) {
    std::string output;
    std::size_t remainingValues = MaxTotalValues;
    if (!appendValue(value, output, 0, remainingValues)) {
        return std::nullopt;
    }
    return output;
}

ValueParseResult parseValue(std::string_view data) {
    std::size_t offset = 0;
    std::size_t remainingValues = MaxTotalValues;
    Value value;
    const auto status = readValue(data, offset, value, 0, remainingValues);
    if (status != ParseStatus::Complete) {
        return {status, std::nullopt, 0};
    }
    return {ParseStatus::Complete, std::move(value), offset};
}

ParseResult parseCommand(std::string_view data) {
    if (!data.empty() && data.front() != '*') {
        return {ParseStatus::ProtocolError, {}, 0};
    }
    auto parsed = parseValue(data);
    if (parsed.status != ParseStatus::Complete) {
        return {parsed.status, {}, 0};
    }
    auto* elements = std::get_if<Value::Array>(&parsed.value->data);
    if (!elements) {
        return {ParseStatus::ProtocolError, {}, 0};
    }
    Request request;
    request.reserve(elements->size());
    for (auto& element : *elements) {
        auto* bulk = std::get_if<BulkString>(&element.data);
        if (!bulk) {
            return {ParseStatus::ProtocolError, {}, 0};
        }
        request.push_back(std::move(bulk->data));
    }
    return {ParseStatus::Complete, std::move(request), parsed.consumed};
}

ParseResult parseRequest(std::string_view data) {
    return parseCommand(data);
}

std::optional<std::string> encodeSimpleString(std::string_view text) {
    if (text.find_first_of("\r\n") != std::string_view::npos) {
        return std::nullopt;
    }

    std::string encoded = "+";
    encoded.append(text);
    encoded.append("\r\n");
    return encoded;
}

std::optional<std::string> encodeError(std::string_view message) {
    // TODO: -<message>\r\n; reject CR/LF, just like Simple String.
    if (message.find_first_of("\r\n") != std::string_view::npos) {
        return std::nullopt;
    }

    std::string encoded = "-";
    encoded.append(message);
    encoded.append("\r\n");
    return encoded;
}

std::string encodeInteger(std::int64_t value) {
    // TODO: :<signed decimal integer>\r\n.

    std::string encoded = ":";
    // Omit the optional positive sign for compatibility with older hiredis clients.
    encoded.append(std::to_string(value));
    encoded.append("\r\n");
    return encoded;
}

std::string encodeBulkString(std::string_view data) {
    // TODO : limits up to 512MB
    // TODO: $<byte length>\r\n<data>\r\n. Preserve binary and empty data.
    size_t len = data.size();
    std::string encoded = "$";
    encoded.append(std::to_string(len));
    encoded.append("\r\n");
    encoded.append(data);
    encoded.append("\r\n");

    return encoded;
}

std::string encodeNullBulkString() {
    // TODO: RESP2's null bulk string, distinct from an empty bulk string.
    return std::string("$-1\r\n");
}

} // namespace resp
