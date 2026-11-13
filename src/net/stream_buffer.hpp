/**
 * @file
 * @brief Contiguous byte storage with deferred compaction of consumed input.
 */
#ifndef STREAM_BUFFER_H
#define STREAM_BUFFER_H

#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>


/**
 * @brief Own contiguous bytes and consume them by advancing an offset.
 * Readable data occupies [read_offset_, buffer_.size()); capacity is not readable size.
 */
class StreamBuffer {
public:
    /** @brief Reserve initial storage while leaving the readable size at zero. */
    explicit StreamBuffer(std::size_t initialCapacity = 4096) {
        buffer_.reserve(initialCapacity);
    }

    StreamBuffer(const StreamBuffer&) = default;
    StreamBuffer& operator=(const StreamBuffer&) = default;

    StreamBuffer(StreamBuffer&& other) noexcept
        : buffer_(std::move(other.buffer_)),
          read_offset_(std::exchange(other.read_offset_, 0)) {
        other.buffer_.clear();
    }

    StreamBuffer& operator=(StreamBuffer&& other) noexcept {
        if (this != &other) {
            buffer_ = std::move(other.buffer_);
            read_offset_ = std::exchange(other.read_offset_, 0);
            other.buffer_.clear();
        }
        return *this;
    }

    /** @brief Return unconsumed byte count, not vector size or capacity. */
    [[nodiscard]] std::size_t size() const noexcept {
        return buffer_.size() - read_offset_;
    }

    /** @brief Test whether any unconsumed bytes remain. */
    [[nodiscard]] bool empty() const noexcept { return size() == 0; }

    /** @brief Borrow the readable region; do not retain it across mutation or a move. */
    [[nodiscard]] std::string_view readable() const noexcept {
        if (empty()) {
            return {};
        }
        return {buffer_.data() + read_offset_, size()};
    }

    /**
     * @brief Advance the read offset; reset the vector size when all bytes are consumed.
     * @throws std::out_of_range If count exceeds readable size.
     */
    void consume(std::size_t count) {
        if (count > size()) {
            throw std::out_of_range("Cannot consume more than the buffered data");
        }
        read_offset_ += count;
        if (read_offset_ == buffer_.size()) {
            buffer_.clear();
            read_offset_ = 0;
        }
    }

    /**
     * @brief Copy bytes to the tail, compacting consumed space only when tail capacity is insufficient.
     * @pre data must not refer to this buffer's own storage.
     */
    void append(std::string_view data) {
        if (data.empty()) {
            return;
        }
        if (data.size() > buffer_.max_size() - size()) {
            throw std::length_error("StreamBuffer is too large");
        }
        if (data.size() > buffer_.capacity() - buffer_.size() && read_offset_ > 0) {
            compact();
        }
        buffer_.insert(buffer_.end(), data.begin(), data.end());
    }
    
private:
    std::vector<char> buffer_;
    std::size_t read_offset_ = 0;

    /** @brief Move unread bytes to the front with memmove because the regions may overlap. */
    void compact() {
        const auto remaining = size();
        std::memmove(buffer_.data(), buffer_.data() + read_offset_, remaining);
        buffer_.resize(remaining);
        read_offset_ = 0;
    }
};

#endif
