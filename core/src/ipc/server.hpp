#pragma once

#include "protocol/codec.hpp"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <thread>
#include <atomic>
#include <vector>

namespace jack::ipc {

// Client connection info
struct Client {
    int fd;                          // Socket file descriptor
    std::string peer_id;             // UUID assigned to this peer
    std::string name;                // Peer name (e.g., "parakeet", "claude-api")
    std::vector<std::string> capabilities;  // Message types this peer handles
    protocol::MessageBuffer buffer;  // Incoming message buffer
    bool registered;                 // Whether peer has completed registration
};

// Callback type for received messages
using MessageCallback = std::function<void(const std::string& peer_id, const protocol::Message& msg)>;

// Unix domain socket IPC server
class Server {
public:
    Server();
    ~Server();

    // Start listening on the given socket path
    // Creates parent directories if needed
    bool start(const std::string& socket_path);

    // Stop the server and disconnect all clients
    void stop();

    // Send a message to a specific peer
    bool send(const std::string& peer_id, const protocol::Message& msg);

    // Broadcast a message to all connected peers with a specific capability
    void broadcast(const std::string& capability, const protocol::Message& msg);

    // Set callback for received messages
    void set_message_callback(MessageCallback callback);

    // Get list of connected peer IDs
    std::vector<std::string> get_connected_peers() const;

    // Check if server is running
    bool is_running() const { return running_.load(); }

private:
    void accept_loop();              // Accept incoming connections
    void client_loop(int client_fd); // Handle client communication
    void handle_message(Client& client, const protocol::Message& msg);
    void remove_client(int fd);

    int server_fd_;                  // Server socket file descriptor
    std::string socket_path_;        // Path to Unix socket
    std::atomic<bool> running_;      // Server running flag

    std::thread accept_thread_;      // Thread for accepting connections
    std::vector<std::thread> client_threads_;  // Threads for client communication

    mutable std::mutex clients_mutex_;
    std::unordered_map<int, std::unique_ptr<Client>> clients_;  // fd -> Client
    std::unordered_map<std::string, int> peer_id_to_fd_;        // peer_id -> fd

    MessageCallback message_callback_;
};

} // namespace jack::ipc
