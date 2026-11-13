#ifndef CONNECTION_H
#define CONNECTION_H

#include "socket.hpp"
#include "stream_buffer.hpp"

#include <cstddef>
#include <string_view>
#include <system_error>

class Connection {
public:
    // Owns the socket and configures it for nonblocking I/O.
    explicit Connection(Socket client);

    [[nodiscard]] bool want_read() const noexcept {
        return !readEof_ && !ioError_ && !want_write();
    }
    [[nodiscard]] bool want_write() const noexcept {
        return !ioError_ && !writeBuffer_.empty();
    }
    [[nodiscard]] bool read_eof() const noexcept { return readEof_; }
    [[nodiscard]] std::error_code io_error() const noexcept { return ioError_; }
    [[nodiscard]] int getFd() const noexcept { return socket_.getFd(); }

    // Binary data; the view is invalidated by receiving or consuming input.
    [[nodiscard]] std::string_view received_data() const noexcept;
    void consume_received(std::size_t count);
    // Copies the bytes so the caller can release or consume the source data.
    void queue_write(std::string_view data);

    // Return transferred bytes; zero means no progress, EOF, or an I/O error.
    // Inspect read_eof() and io_error() to distinguish the latter cases.
    std::size_t on_readable();
    std::size_t on_writable();

private:
    static constexpr std::size_t kReadChunkSize = 64 * 1024;

    Socket socket_;
    StreamBuffer readBuffer_;
    StreamBuffer writeBuffer_;
    bool readEof_ = false;
    std::error_code ioError_;
};

#endif
