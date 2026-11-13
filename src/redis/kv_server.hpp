#ifndef KV_SERVER_H
#define KV_SERVER_H

#include "net/server.hpp"
#include "net/connection.hpp"
#include "resp.hpp"
#include "command_executor.hpp"

#include <cstdint>
#include <memory>
#include <poll.h>
#include <string>
#include <vector>

class KvServer {
public:
    KvServer(const std::string& ip, std::uint16_t port,
               int domain = AF_INET, int backlog = SOMAXCONN,
               KeyValueStore::Backend backend = KeyValueStore::Backend::HashTable);

    void run();

private:
    enum class RequestResult {
        NeedMoreData,
        Processed,
        ProtocolError,
        EncodingError,
        NotImplemented
    };

    TcpServer server_;
    std::vector<std::unique_ptr<Connection>> connections_;
    CommandExecutor executor_;

    bool acceptAndStore();
    bool handleConnection(Connection& connection, short ready);
    [[nodiscard]]
    Connection* findConnection(int fd) noexcept;
    void removeConnection(int fd) noexcept;
    void appendPollArgs(std::vector<pollfd>& args) const;
	
    RequestResult tryOneRequest(Connection& connection);
};

#endif
