#include "connection.hpp"

#include <array>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace {
bool wouldBlock(const std::system_error& error) noexcept {
    const int code = error.code().value();
    return code == EAGAIN || code == EWOULDBLOCK;
}
}

Connection::Connection(Socket client)
    : socket_(std::move(client))
{
    socket_.setNonblocking(true);
}

std::string_view Connection::received_data() const noexcept {
    if (readBuffer_.empty()) {
        return {};
    }
    return {readBuffer_.data(), readBuffer_.size()};
}

void Connection::consume_received(std::size_t count) {
    if (count > readBuffer_.size()) {
        throw std::out_of_range("Cannot consume more than the received data");
    }
    readBuffer_.erase(readBuffer_.begin(), readBuffer_.begin() + count);
}

void Connection::queue_write(std::string_view data) {
    if (!data.empty()) {
        writeBuffer_.insert(writeBuffer_.end(), data.begin(), data.end());
    }
}

void Connection::on_readable() {
    if (!want_read()) {
        return;
    }

    std::array<char, kReadChunkSize> buffer;
    ssize_t received;
    try {
        received = socket_.read(buffer.data(), buffer.size());
    } catch (const std::system_error& error) {
        if (!wouldBlock(error)) {
            ioError_ = error.code();
        }
        return;
    }

    if (received == 0) {
        // The peer stopped sending; queued output can still be written.
        readEof_ = true;
        return;
    }

    const auto count = static_cast<std::size_t>(received);
    readBuffer_.insert(readBuffer_.end(), buffer.begin(), buffer.begin() + count);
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
            ioError_ = error.code();
        }
        return;
    }

    if (sent == 0) {
        ioError_ = std::make_error_code(std::errc::io_error);
        return;
    }

    writeOffset_ += static_cast<std::size_t>(sent);
    if (writeOffset_ == writeBuffer_.size()) {
        writeBuffer_.clear();
        writeOffset_ = 0;
    }
}
