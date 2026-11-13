/**
 * @file
 * @brief Nonblocking input/output state for one connection, without command or timer policy.
 */
#ifndef CONNECTION_H
#define CONNECTION_H

#include "socket.hpp"
#include "stream_buffer.hpp"

#include <cstddef>
#include <string_view>
#include <system_error>

/**
 * @brief Own one nonblocking socket, input/output buffers and terminal I/O state.
 * Each callback attempts one transfer; the service event loop decides when to call again.
 */
class Connection {
public:
    /** @brief Take socket ownership and configure nonblocking I/O. */
    explicit Connection(Socket client);

    /**
     * @brief Request input only while healthy, before EOF, and without pending output.
     * Pausing reads while output is queued provides simple backpressure.
     */
    [[nodiscard]] bool want_read() const noexcept {
        return !readEof_ && !ioError_ && !want_write();
    }
    /** @brief Report whether a healthy connection has unsent output. */
    [[nodiscard]] bool want_write() const noexcept {
        return !ioError_ && !writeBuffer_.empty();
    }
    /** @brief Report peer send-side shutdown; pending responses can still be written. */
    [[nodiscard]] bool read_eof() const noexcept { return readEof_; }
    /** @brief Return the recorded I/O failure; EAGAIN is not recorded as a failure. */
    [[nodiscard]] std::error_code io_error() const noexcept { return ioError_; }
    /** @brief Borrow the connection descriptor; Connection retains ownership. */
    [[nodiscard]] int getFd() const noexcept { return socket_.getFd(); }

    /** @brief Borrow unconsumed input; receiving or consuming input invalidates the view contract. */
    [[nodiscard]] std::string_view received_data() const noexcept;
    /** @brief Discard only successfully processed request bytes, retaining any incomplete following request. */
    void consume_received(std::size_t count);
    /** @brief Copy response bytes into the output buffer; this does not transmit them yet. */
    void queue_write(std::string_view data);

    /**
     * @brief Attempt one read and append the received bytes.
     * @return Bytes transferred; for 0, inspect read_eof() and io_error() to distinguish EOF, failure and no progress.
     */
    std::size_t on_readable();
    /**
     * @brief Attempt one write and consume only the transmitted prefix.
     * @return Bytes transferred. Only positive progress should refresh an activity timer.
     */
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
