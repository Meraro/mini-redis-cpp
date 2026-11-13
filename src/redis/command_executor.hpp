#ifndef MINIREDIS_COMMAND_EXECUTOR_HPP
#define MINIREDIS_COMMAND_EXECUTOR_HPP

#include "resp.hpp"
#include "storage/key_value_store.hpp"

// Owns the database and executes commands independently of network I/O.
class CommandExecutor {
public:
    explicit CommandExecutor(
        KeyValueStore::Backend backend = KeyValueStore::Backend::HashTable);

    [[nodiscard]] resp::Value execute(const resp::Request& request);

private:
    KeyValueStore store_;

    resp::Value executePing(const resp::Request& request);
    resp::Value executeSet(const resp::Request& request);
    resp::Value executeGet(const resp::Request& request);
    resp::Value executeDel(const resp::Request& request);
    resp::Value executeExists(const resp::Request& request);
    resp::Value executeType(const resp::Request& request);
    resp::Value executeZadd(const resp::Request& request);
    resp::Value executeZscore(const resp::Request& request);
    resp::Value executeZrem(const resp::Request& request);
    resp::Value executeZcard(const resp::Request& request);
    resp::Value executeZrank(const resp::Request& request);
    resp::Value executeZrange(const resp::Request& request);
};

#endif
