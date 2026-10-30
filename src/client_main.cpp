#include "socket.hpp"

#include <cstdint>
#include <iostream>
#include <string>

const uint32_t kMaxMsg = 4096;

bool query(Socket& server, const std::string& text) {
    uint32_t len = static_cast<uint32_t>(text.size());
    if (len > kMaxMsg) {
        return false;
    }

    if (!server.writeAll(&len, sizeof(len))) {
        return false;
    }

    if (!server.writeAll(text.data(), text.size())) {
        return false;
    }

    uint32_t replyLen = 0;
    if (!server.readFull(&replyLen, sizeof(replyLen)) || replyLen > kMaxMsg) {
        return false;
    }

    std::string reply(replyLen, '\0');
    if (!server.readFull(reply.data(), replyLen)) {
        return false;
    }

    std::cout << "Server: " << reply << '\n';
    return true;
}

int main() {
    try {
        Socket socket = Socket::tcp4();
        socket.connect("127.0.0.1", 1234);

        for (const auto text : {"hello1", "hello2", "hello3"}) {
            if (!query(socket, text)) {
                std::cerr << "query failed\n";
                return 1;
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "client error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
