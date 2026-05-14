#include "router.hpp"
#include <spdlog/spdlog.h>

namespace jack::ipc {

Router::Router(Server& server)
    : server_(server)
    , running_(false) {
}

void Router::register_handler(const std::string& message_type, MessageHandler handler) {
    handlers_[message_type] = std::move(handler);
    spdlog::debug("Registered handler for message type: {}", message_type);
}

void Router::unregister_handler(const std::string& message_type) {
    handlers_.erase(message_type);
    spdlog::debug("Unregistered handler for message type: {}", message_type);
}

void Router::start() {
    if (running_) {
        spdlog::warn("Router already running");
        return;
    }

    running_ = true;

    // Set the server's message callback to route through this router
    server_.set_message_callback([this](const std::string& peer_id, const protocol::Message& msg) {
        route_message(peer_id, msg);
    });

    spdlog::info("Message router started");
}

void Router::stop() {
    if (!running_) {
        return;
    }

    running_ = false;
    spdlog::info("Message router stopped");
}

void Router::route_message(const std::string& peer_id, const protocol::Message& msg) {
    auto it = handlers_.find(msg.type);
    if (it == handlers_.end()) {
        spdlog::warn("No handler registered for message type: {} from peer_id={}", msg.type, peer_id);
        return;
    }

    try {
        it->second(peer_id, msg);
    } catch (const std::exception& e) {
        spdlog::error("Handler for message type {} threw exception: {}", msg.type, e.what());
    }
}

} // namespace jack::ipc
