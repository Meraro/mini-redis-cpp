/**
 * @file
 * @brief Legacy simple_protocol client with pipelined requests; not a RESP client.
 */
#include "net/socket.hpp"
#include "redis/simple_protocol.hpp"
#include "utility.hpp"

#include <array>
#include <cstring>
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

/** @brief Encode and fully send a legacy request on a blocking socket; read its response separately. */
bool sendRequest(Socket& server, const simple_protocol::Request& args) {
    const auto frame = simple_protocol::encodeRequest(args);
    if (!frame) {
        return false;
    }
    if (dev::traceEnabled()) {
        dev::traceEvent("encode", server.getFd(),
                        "args=" + std::to_string(args.size()) +
                        " body=" + std::to_string(frame->size() - simple_protocol::HeaderSize));
        dev::traceBytes("send_frame", server.getFd(), *frame);
    }
    const bool sent = server.writeAll(frame->data(), frame->size());
    if (sent) {
        dev::traceEvent("sent", server.getFd());
    }
    return sent;
}

/** @brief Validate and read one legacy response; malformed/incomplete data yields nullopt. */
std::optional<simple_protocol::Response> readResponse(Socket& server) {
    std::array<char, simple_protocol::HeaderSize> header{};
    if (!server.readFull(header.data(), header.size())) {
        return std::nullopt;
    }
    const auto length = simple_protocol::readBodyLength({header.data(), header.size()});
    constexpr auto statusSize = sizeof(std::uint32_t);
    if (!length || *length < statusSize) {
        return std::nullopt;
    }

    std::string body(*length, '\0');
    if (!server.readFull(body.data(), body.size())) {
        return std::nullopt;
    }
    dev::traceBytes("receive_response", server.getFd(), body);

    std::uint32_t status = 0;
    std::memcpy(&status, body.data(), statusSize);
    if (status > static_cast<std::uint32_t>(simple_protocol::Status::NotFound)) {
        return std::nullopt;
    }
    return simple_protocol::Response{static_cast<simple_protocol::Status>(status), body.substr(statusSize)};
}

int main(int argc, char* argv[]) {
    try {
        if (argc > 2) {
            throw std::invalid_argument("Usage: client [port]");
        }
        const auto port = argc == 2 ? dev::parsePort(argv[1]) : 1234;
        Socket socket = Socket::tcp4();
        socket.connect("127.0.0.1", port);
        dev::traceEvent("connect", socket.getFd());

        constexpr std::array<std::string_view, 3> commands{
            "set name alice", "get name", "del name"};
        for (const auto command : commands) {
            if (!sendRequest(socket, simple_protocol::commandToRequest(command))) {
                std::cerr << "send request failed\n";
                return 1;
            }
        }
        for (std::size_t i = 0; i < commands.size(); ++i) {
            const auto response = readResponse(socket);
            if (!response) {
                std::cerr << "invalid or incomplete response\n";
                return 1;
            }
            std::cout << "Server: [" << static_cast<std::uint32_t>(response->status)
                      << "] " << dev::escapeBytes(response->data) << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << "client error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
