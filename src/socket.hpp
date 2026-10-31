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

class Socket {
public:
    Socket(int domain, int type, int protocol=0);

    ~Socket();

    Socket(const Socket&) = delete;

    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& other) noexcept;

    Socket& operator=(Socket&& other) noexcept;

    int getFd() const noexcept;

    bool isValid() const noexcept;

    static Socket tcp4();

    static Socket udp4();

    static Socket tcp6();

    static Socket udp6();
    
    void setReuseAddress(bool enable);

    void setReusePort(bool enable);

    void setNonblocking(bool enable);

    void bind(const std::string& ip, std::uint16_t port);

    void listen(int backlog = SOMAXCONN);

    void connect(const std::string& ip, std::uint16_t port);

    Socket accept();
    
    void close() noexcept;

    ssize_t read(void *buf) { return read(buf, sizeof(buf)); }
    
    ssize_t read(void *buf, size_t len);

    ssize_t recv(void *buf, size_t len, int flags=0);

    ssize_t write(void *buf) { return write(buf, sizeof(buf)); };

    ssize_t write(const void *buf, size_t len);

    ssize_t send(const void *buf, size_t len, int flags=0);

    bool readFull(void *buf, size_t len);

    bool writeAll(const void *buf, size_t len);

private:
    int fd_;
    int domain_;

    bool reuseAddr_ = false;
    bool reusePort_ = false;
    bool nonBlock_ = false;

    /* Empty struct which is used for creat socket with exist fd */
    struct AdoptFd {};

    /* Create socket with exist fd */
    Socket(int fd, int domain, AdoptFd);

    sockaddr_storage makeAddress(const std::string& ip, std::uint16_t port,
                                 socklen_t& length) const;

    void parseAddress(const std::string& ip, void* destination) const;
};

#endif
