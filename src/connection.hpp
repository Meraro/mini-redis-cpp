#ifndef CONNECTION_H
#define CONNECTION_H

#include "socket.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

class Connection {
public:
    explicit Connection(Socket client) noexcept
        : socket_(std::move(client)) {}

    [[nodiscard]] bool want_read() const noexcept {
        return !closeRequested_ && !want_write();
    }
    [[nodiscard]] bool want_write() const noexcept {
        return !closeRequested_ && writeOffset_ < writeBuffer_.size();
    }
    [[nodiscard]] bool want_close() const noexcept { return closeRequested_; }
    [[nodiscard]] int getFd() const noexcept { return socket_.getFd(); }

    void on_readable();
    void on_writable();

private:
    static constexpr std::size_t kMaxMessageSize = 4096;
    static constexpr std::size_t kReadChunkSize = 64 * 1024;

    Socket socket_;
    std::vector<std::uint8_t> readBuffer_;
    std::vector<std::uint8_t> writeBuffer_;
    std::size_t writeOffset_ = 0;
    bool closeRequested_ = false;

    bool try_one_request();
};

#endif
