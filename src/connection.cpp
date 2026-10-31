#include "connection.hpp"

#include <array>
#include <cerrno>
#include <cstring>
#include <system_error>

namespace {
bool wouldBlock(const std::system_error& error) noexcept {
    const int code = error.code().value();
    return code == EAGAIN || code == EWOULDBLOCK;
}
}

void Connection::on_readable() {
    if (!want_read()) {
        return;
    }

    std::array<std::uint8_t, kReadChunkSize> buffer;
    ssize_t received;
    try {
        received = socket_.read(buffer.data(), buffer.size());
    } catch (const std::system_error& error) {
        if (!wouldBlock(error)) {
            closeRequested_ = true;
        }
        return;
    }

    if (received == 0) {
        // Minimal policy: EOF closes the connection, including incomplete input.
        closeRequested_ = true;
        return;
    }

    const auto count = static_cast<std::size_t>(received);
    readBuffer_.insert(readBuffer_.end(), buffer.begin(), buffer.begin() + count);

    while (!closeRequested_ && try_one_request()) {
    }

    if (want_write()) {
        // Nonblocking: an immediate write may succeed or leave pending output.
        on_writable();
    }
}

void Connection::on_writable() {
    if (!want_write()) {
        return;
    }

    ssize_t sent;
    try {
        sent = socket_.write(writeBuffer_.data() + writeOffset_,
                             writeBuffer_.size() - writeOffset_);
    } catch (const std::system_error& error) {
        if (!wouldBlock(error)) {
            closeRequested_ = true;
        }
        return;
    }

    if (sent == 0) {
        closeRequested_ = true;
        return;
    }

    writeOffset_ += static_cast<std::size_t>(sent);
    if (writeOffset_ == writeBuffer_.size()) {
        writeBuffer_.clear();
        writeOffset_ = 0;
    }
}

bool Connection::try_one_request() {
    constexpr auto headerSize = sizeof(std::uint32_t);
    if (readBuffer_.size() < headerSize) {
        return false;
    }

    // Preserve the existing client's native-endian length header.
    std::uint32_t length = 0;
    std::memcpy(&length, readBuffer_.data(), headerSize);
    if (length > kMaxMessageSize) {
        closeRequested_ = true;
        return false;
    }

    const auto frameSize = headerSize + static_cast<std::size_t>(length);
    if (readBuffer_.size() < frameSize) {
        return false;
    }

    // Echo the complete frame, including its length header.
    const auto frameEnd = readBuffer_.begin() + frameSize;
    writeBuffer_.insert(writeBuffer_.end(), readBuffer_.begin(), frameEnd);
    readBuffer_.erase(readBuffer_.begin(), frameEnd);
    return true;
}
