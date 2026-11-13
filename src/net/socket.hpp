/**
 * @file
 * @brief Move-only ownership of an OS socket and basic IPv4/IPv6 operations.
 */
#ifndef SOCKET_H
#define SOCKET_H

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/types.h>
#include <unistd.h>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>

/**
 * @brief Exclusively owns one socket descriptor; destruction closes it.
 * Copying is disabled. Move operations transfer ownership and invalidate the source.
 * System-call failures, including EAGAIN, are reported as std::system_error.
 */
class Socket {
public:
    /**
     * @brief Create a socket without binding or connecting it.
     * @param domain Address family, typically AF_INET or AF_INET6.
     * @param type Socket kind, typically SOCK_STREAM or SOCK_DGRAM.
     * @param protocol Use 0 to select the default protocol for the socket kind.
     * @throws std::system_error If socket creation fails.
     */
    Socket(int domain, int type, int protocol=0);

    /** @brief Close the owned descriptor, if any. */
    ~Socket();

    Socket(const Socket&) = delete;

    Socket& operator=(const Socket&) = delete;

    /** @brief Take ownership; leave other without a valid descriptor. */
    Socket(Socket&& other) noexcept;

    /** @brief Close the current descriptor, then take ownership from other. */
    Socket& operator=(Socket&& other) noexcept;

    /** @brief Borrow the descriptor for poll or OS calls; do not close it separately. */
    int getFd() const noexcept;

    /** @brief Test descriptor ownership, not connection health or peer availability. */
    bool isValid() const noexcept;

    /** @brief Create an unbound IPv4 TCP socket. */
    static Socket tcp4();

    /** @brief Create an unbound IPv4 UDP socket. */
    static Socket udp4();

    /** @brief Create an unbound IPv6 TCP socket. */
    static Socket tcp6();

    /** @brief Create an unbound IPv6 UDP socket. */
    static Socket udp6();
    
    /** @brief Configure SO_REUSEADDR before binding the local address. */
    void setReuseAddress(bool enable);

    /** @brief Configure SO_REUSEPORT; availability and sharing rules depend on the OS. */
    void setReusePort(bool enable);

    /** @brief Toggle O_NONBLOCK while preserving the other descriptor flags. */
    void setNonblocking(bool enable);

    /**
     * @brief Bind a numeric IP and a host-order port to this socket.
     * The IP must match the address family; this function does not resolve hostnames.
     */
    void bind(const std::string& ip, std::uint16_t port);

    /** @brief Start accepting connection attempts on a bound stream socket. */
    void listen(int backlog = SOMAXCONN);

    /**
     * @brief Connect to a numeric remote address.
     * On nonblocking sockets, an in-progress connection is also reported as an exception.
     */
    void connect(const std::string& ip, std::uint16_t port);

    /** @brief Accept one connection and return its owning Socket; the listener remains open. */
    Socket accept();
    
    /** @brief Release and invalidate the descriptor; repeated calls are harmless. */
    void close() noexcept;

    /** @brief Delegate to recv; a stream read may return fewer than len bytes. */
    ssize_t read(void *buf, size_t len);

    /**
     * @brief Attempt reception, retrying EINTR.
     * @param buf Writable storage for at least len bytes.
     * @return Bytes received. For a nonzero stream read, 0 means EOF; UDP may carry an empty datagram.
     * @throws std::system_error On failure, including EAGAIN on a nonblocking socket.
     */
    ssize_t recv(void *buf, size_t len, int flags=0);

    /** @brief Delegate to send; the caller must retain any unsent suffix. */
    ssize_t write(const void *buf, size_t len);

    /**
     * @brief Attempt transmission, retrying EINTR and suppressing SIGPIPE with MSG_NOSIGNAL.
     * @param buf Readable storage for at least len bytes.
     * @return Bytes actually sent, which may be smaller than len.
     * @throws std::system_error On failure, including EAGAIN.
     */
    ssize_t send(const void *buf, size_t len, int flags=0);

    /**
     * @brief Fill exactly len bytes on a blocking byte stream.
     * @return true on completion, false on premature EOF; zero length succeeds.
     * @throws std::system_error On I/O failure. This helper does not wait for nonblocking readiness and is not for datagrams.
     */
    bool readFull(void *buf, size_t len);

    /**
     * @brief Send exactly len bytes on a blocking byte stream.
     * @return true on completion, false if a write makes zero progress.
     * @throws std::system_error On I/O failure, including EAGAIN. Completion does not imply peer-side command execution.
     */
    bool writeAll(const void *buf, size_t len);

private:
    int fd_;
    int domain_;

    bool reuseAddr_ = false;
    bool reusePort_ = false;
    bool nonBlock_ = false;

    /* Empty struct which is used for creat socket with exist fd */
    /** @brief Tag an existing descriptor so accept can adopt it without creating another socket. */
    struct AdoptFd {};

    /* Create socket with exist fd */
    Socket(int fd, int domain, AdoptFd);

    /** @brief Build the family-specific address and return its actual size through length. */
    sockaddr_storage makeAddress(const std::string& ip, std::uint16_t port,
                                 socklen_t& length) const;

    /** @brief Convert a numeric IP to binary form using this socket's address family. */
    void parseAddress(const std::string& ip, void* destination) const;
};

#endif
