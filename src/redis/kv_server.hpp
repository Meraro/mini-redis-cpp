#ifndef KV_SERVER_H
#define KV_SERVER_H

#include "net/server.hpp"
#include "net/connection.hpp"
#include "resp.hpp"

#include "storage/key_value_store.hpp"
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
	KeyValueStore store_;

    bool acceptAndStore();
    bool handleConnection(Connection& connection, short ready);
    [[nodiscard]]
    Connection* findConnection(int fd) noexcept;
    void removeConnection(int fd) noexcept;
    void appendPollArgs(std::vector<pollfd>& args) const;
	
    RequestResult tryOneRequest(Connection& connection);
    [[nodiscard]]
    resp::Value executeRequest(const resp::Request& request);
    [[nodiscard]]
    resp::Value executePing(const resp::Request& request);
    [[nodiscard]]
    resp::Value executeSet(const resp::Request& request);
    [[nodiscard]]
    resp::Value executeGet(const resp::Request& request);
    [[nodiscard]]
    resp::Value executeDel(const resp::Request& request);
    [[nodiscard]]
    resp::Value executeExists(const resp::Request& request);
	
};

#endif
