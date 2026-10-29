#include "socket.hpp"
#include <iostream>

using std::endl;

static void do_something(int connfd) {
    char buffer[64]{};

    ssize_t n = read(connfd, buffer, sizeof(buffer));

    if (n < 0) {
        std::cerr << "read() error\n";
        return;
    };

    std::string message(buffer, n);
    std::cout << "client says: " << message << endl;

    std::string response = "world";
    write(connfd, response.data(), response.size());
}

int main() {
    Socket socket = Socket::tcp4();
    socket.bind("0.0.0.0", 1234);
    socket.listen();

    while (true) {
        // TODO
    }
}