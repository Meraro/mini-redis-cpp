#include "server.hpp"

#include <cerrno>
#include <poll.h>
#include <system_error>
#include <vector>

int main() {
    TcpServer server("127.0.0.1", 1234);
    server.setNonblocking(true);
    std::vector<pollfd> pollArgs;

    while (true) {
        pollArgs.clear();
        server.appendPollArgs(pollArgs);

        const int rv = ::poll(pollArgs.data(),
                              static_cast<nfds_t>(pollArgs.size()), -1);
        if (rv < 0) {
            const int error = errno;
            if (error == EINTR) {
                continue;
            }
            throw std::system_error(error, std::system_category(), "poll");
        }

        const short listenerReady = pollArgs.front().revents;
        if (listenerReady & (POLLERR | POLLHUP | POLLNVAL)) {
            throw std::runtime_error("Listening socket failed");
        }
        if (listenerReady & POLLIN) {
            server.acceptAndStore();
        }

        for (std::size_t i = 1; i < pollArgs.size(); ++i) {
            const int fd = pollArgs[i].fd;
            const short ready = pollArgs[i].revents;
            Connection* connection = server.findConnection(fd);
            if (!connection || ready == 0) {
                continue;
            }

            if (ready & (POLLERR | POLLNVAL)) {
                server.removeConnection(fd);
                continue;
            }
            if (ready & (POLLIN | POLLHUP)) {
                connection->on_readable();
            }
            if (!connection->want_close() && (ready & POLLOUT)) {
                connection->on_writable();
            }
            if (connection->want_close()) {
                server.removeConnection(fd);
            }
        }
    }
}
