/**
 * @file
 * @brief Development tracing, safe byte previews and command-line port validation.
 */
#ifndef MINIREDIS_UTILITY_HPP
#define MINIREDIS_UTILITY_HPP

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace dev {

/** @brief Read MINIREDIS_TRACE once; only the value 1 enables development tracing. */
inline bool traceEnabled() noexcept {
    static const bool enabled = [] {
        const char* value = std::getenv("MINIREDIS_TRACE");
        return value && std::string_view(value) == "1";
    }();
    return enabled;
}

// Escape binary bytes instead of writing terminal control characters.
/** @brief Render binary bytes without executing terminal control characters. */
inline std::string escapeBytes(std::string_view data) {
    std::ostringstream out;
    for (const unsigned char byte : data) {
        if (byte == '\\' || byte == '"') {
            out << '\\' << static_cast<char>(byte);
        } else if (byte >= 0x20 && byte <= 0x7e) {
            out << static_cast<char>(byte);
        } else {
            out << "\\x" << std::hex << std::setfill('0') << std::setw(2)
                << static_cast<unsigned int>(byte);
        }
    }
    return out.str();
}

/** @brief Render bytes as two-digit hexadecimal values without modifying input. */
inline std::string hexBytes(std::string_view data) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    bool first = true;
    for (const unsigned char byte : data) {
        if (!first) {
            out << ' ';
        }
        out << std::setw(2) << static_cast<unsigned int>(byte);
        first = false;
    }
    return out.str();
}

/** @brief Write stage, descriptor and optional details to stderr when tracing is enabled. */
inline void traceEvent(std::string_view stage, int fd, std::string_view detail = {}) {
    if (traceEnabled()) {
        std::cerr << "[trace] stage=" << stage << " fd=" << fd;
        if (!detail.empty()) {
            std::cerr << ' ' << detail;
        }
        std::cerr << '\n' << std::flush;
    }
}

// A bounded preview keeps a large payload from producing unbounded log output.
/** @brief Limit binary previews to avoid flooding logs with large payloads. */
inline void traceBytes(std::string_view stage, int fd, std::string_view data,
                       std::size_t limit = 256) {
    if (!traceEnabled()) {
        return;
    }
    const auto preview = data.substr(0, limit);
    std::cerr << "[trace] stage=" << stage << " fd=" << fd
              << " bytes=" << data.size() << " shown=" << preview.size()
              << " hex=" << hexBytes(preview)
              << " text=\"" << escapeBytes(preview) << '"';
    if (preview.size() < data.size()) {
        std::cerr << " truncated";
    }
    std::cerr << '\n' << std::flush;
}

/** @brief Validate a decimal command-line port in 1..65535; invalid input throws invalid_argument. */
inline std::uint16_t parsePort(std::string_view text) {
    if (text.empty()) {
        throw std::invalid_argument("Port must be an integer from 1 to 65535");
    }
    unsigned int value = 0;
    for (const char digit : text) {
        if (digit < '0' || digit > '9') {
            throw std::invalid_argument("Port must be an integer from 1 to 65535");
        }
        value = value * 10 + static_cast<unsigned int>(digit - '0');
        if (value > 65535) {
            throw std::invalid_argument("Port must be an integer from 1 to 65535");
        }
    }
    if (value == 0) {
        throw std::invalid_argument("Port must be an integer from 1 to 65535");
    }
    return static_cast<std::uint16_t>(value);
}

} // namespace dev

#endif
