/**
 * @file
 * @brief Single I/O attempts, byte buffering, EOF handling and persistent error state.
 */
#include "connection.hpp"

#include <array>
#include <cerrno>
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
    return readBuffer_.readable();
}

void Connection::consume_received(std::size_t count) {
    readBuffer_.consume(count);
}

void Connection::queue_write(std::string_view data) {
    writeBuffer_.append(data);
}

std::size_t Connection::on_readable() {
    if (!want_read()) {
        return 0;
    }

    std::array<char, kReadChunkSize> buffer;
    ssize_t received;
    try {
        received = socket_.read(buffer.data(), buffer.size());
    } catch (const std::system_error& error) {
        if (!wouldBlock(error)) {
            ioError_ = error.code();
        }
        return 0;
    }

    if (received == 0) {
        // The peer stopped sending; queued output can still be written.
        readEof_ = true;
        return 0;
    }

    const auto count = static_cast<std::size_t>(received);
    readBuffer_.append({buffer.data(), count});
    return count;
}

std::size_t Connection::on_writable() {
    if (!want_write()) {
        return 0;
    }

    ssize_t sent;
    try {
        const auto pending = writeBuffer_.readable();
        sent = socket_.write(pending.data(), pending.size());
    } catch (const std::system_error& error) {
        if (!wouldBlock(error)) {
            ioError_ = error.code();
        }
        return 0;
    }

    if (sent == 0) {
        ioError_ = std::make_error_code(std::errc::io_error);
        return 0;
    }

    const auto count = static_cast<std::size_t>(sent);
    writeBuffer_.consume(count);
    return count;
}
