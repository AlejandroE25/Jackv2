#pragma once

#include "protocol/codec.hpp"
#include "server.hpp"
#include <functional>
#include <unordered_map>
#include <string>
#include <memory>

namespace jack::ipc {

// Handler function type for message types
using MessageHandler = std::function<void(const std::string& peer_id, const protocol::Message& msg)>;

// Routes messages between IPC server and handlers based on message type
class Router {
public:
    explicit Router(Server& server);

    // Register a handler for a specific message type
    void register_handler(const std::string& message_type, MessageHandler handler);

    // Unregister a handler for a message type
    void unregister_handler(const std::string& message_type);

    // Start routing (connects to server callback)
    void start();

    // Stop routing
    void stop();

private:
    void route_message(const std::string& peer_id, const protocol::Message& msg);

    Server& server_;
    std::unordered_map<std::string, MessageHandler> handlers_;
    bool running_;
};

} // namespace jack::ipc
