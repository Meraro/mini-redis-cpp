#include "socket.hpp"
#include "server.hpp"
#include <cstdint>
#include <iostream>
#include <string_view>

const uint32_t kMaxMsg = 4096;

bool oneRequest(Socket& client) {
    uint32_t len = 0;

    if (!client.readFull(&len, sizeof(len))) {
        return false;
    }

    if (len > kMaxMsg) {
        std::cerr << "Message too long\n";
        return false;
    }

    std::string request(len, '\0');
    if (!client.readFull(request.data(), request.size())) {
        return false;
    }

    std::cout << "Client: " << request << '\n';

    constexpr std::string_view reply = "world";
    uint32_t replyLen = static_cast<uint32_t>(reply.size());

    if (!client.writeAll(&replyLen, sizeof(replyLen))) {
        return false;
    }

    if (!client.writeAll(reply.data(), reply.size())) {
        return false;
    }

    return true;
}

int main() {
    TcpServer server("127.0.0.1", 1234);

    while (true) {
        Socket client = server.accept();
        try {
            while (true) {
                if (!oneRequest(client)) {
                    break;
                }
            }
        } catch (const std::exception& error) {
            std::cerr << "client error: " << error.what() << '\n';
        }
    }

    return 0;
}
