#include "server.hpp"
#include <spdlog/spdlog.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <filesystem>
#include <cstring>

namespace jack::ipc {

Server::Server()
    : server_fd_(-1)
    , running_(false) {
}

Server::~Server() {
    stop();
}

bool Server::start(const std::string& socket_path) {
    if (running_.load()) {
        spdlog::warn("Server already running");
        return false;
    }

    socket_path_ = socket_path;

    // Create parent directories if needed
    std::filesystem::path path(socket_path);
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path());
    }

    // Remove existing socket file if present
    if (std::filesystem::exists(socket_path)) {
        std::filesystem::remove(socket_path);
    }

    // Create Unix domain socket
    server_fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd_ < 0) {
        spdlog::error("Failed to create socket: {}", strerror(errno));
        return false;
    }

    // Bind to socket path
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);

    if (bind(server_fd_, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        spdlog::error("Failed to bind socket to {}: {}", socket_path, strerror(errno));
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    // Listen for connections
    if (listen(server_fd_, 10) < 0) {
        spdlog::error("Failed to listen on socket: {}", strerror(errno));
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    running_.store(true);

    // Start accept thread
    accept_thread_ = std::thread(&Server::accept_loop, this);

    spdlog::info("IPC server listening on {}", socket_path);
    return true;
}

void Server::stop() {
    if (!running_.load()) {
        return;
    }

    spdlog::info("Stopping IPC server");
    running_.store(false);

    // Close server socket
    if (server_fd_ >= 0) {
        close(server_fd_);
        server_fd_ = -1;
    }

    // Join accept thread
    if (accept_thread_.joinable()) {
        accept_thread_.join();
    }

    // Close all client connections
    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        for (auto& [fd, client] : clients_) {
            close(fd);
        }
        clients_.clear();
        peer_id_to_fd_.clear();
    }

    // Join client threads
    for (auto& thread : client_threads_) {
        if (thread.joinable()) {
            thread.join();
        }
    }
    client_threads_.clear();

    // Remove socket file
    if (!socket_path_.empty() && std::filesystem::exists(socket_path_)) {
        std::filesystem::remove(socket_path_);
    }

    spdlog::info("IPC server stopped");
}

void Server::accept_loop() {
    while (running_.load()) {
        struct sockaddr_un client_addr{};
        socklen_t client_len = sizeof(client_addr);

        int client_fd = accept(server_fd_, (struct sockaddr*)&client_addr, &client_len);
        if (client_fd < 0) {
            if (running_.load()) {
                spdlog::error("Failed to accept connection: {}", strerror(errno));
            }
            continue;
        }

        spdlog::debug("New client connection: fd={}", client_fd);

        // Create client object
        {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            auto client = std::make_unique<Client>();
            client->fd = client_fd;
            client->registered = false;
            clients_[client_fd] = std::move(client);
        }

        // Start client handler thread
        client_threads_.emplace_back(&Server::client_loop, this, client_fd);
    }
}

void Server::client_loop(int client_fd) {
    while (running_.load()) {
        uint8_t buffer[4096];
        ssize_t bytes_read = recv(client_fd, buffer, sizeof(buffer), 0);

        if (bytes_read <= 0) {
            if (bytes_read < 0) {
                spdlog::error("Error reading from client fd={}: {}", client_fd, strerror(errno));
            } else {
                spdlog::debug("Client fd={} disconnected", client_fd);
            }
            remove_client(client_fd);
            break;
        }

        // Append to client buffer
        std::lock_guard<std::mutex> lock(clients_mutex_);
        auto it = clients_.find(client_fd);
        if (it == clients_.end()) {
            break;
        }

        Client& client = *it->second;
        client.buffer.append(buffer, bytes_read);

        // Try to decode messages
        while (auto msg = client.buffer.try_decode()) {
            handle_message(client, *msg);
        }
    }
}

void Server::handle_message(Client& client, const protocol::Message& msg) {
    spdlog::debug("Received message type={} from fd={}", msg.type, client.fd);

    if (msg.type == "peer_register") {
        // Handle peer registration
        if (client.registered) {
            spdlog::warn("Peer fd={} already registered", client.fd);
            return;
        }

        // Extract name and capabilities from payload
        // Note: This is simplified - in production you'd properly deserialize the payload
        client.peer_id = protocol::Codec::generate_uuid();
        client.registered = true;

        // Add to peer_id map
        peer_id_to_fd_[client.peer_id] = client.fd;

        // Send peer_ready response
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["peer_id"] = msgpack::object(client.peer_id, z);

        auto response = protocol::Codec::create_message("peer_ready", payload);
        auto encoded = protocol::Codec::encode(response);

        ::send(client.fd, encoded.data(), encoded.size(), 0);

        spdlog::info("Peer registered: fd={} peer_id={}", client.fd, client.peer_id);
    } else {
        // Forward to message callback if peer is registered
        if (!client.registered) {
            spdlog::warn("Received message from unregistered peer fd={}", client.fd);
            return;
        }

        if (message_callback_) {
            message_callback_(client.peer_id, msg);
        }
    }
}

void Server::remove_client(int fd) {
    std::lock_guard<std::mutex> lock(clients_mutex_);

    auto it = clients_.find(fd);
    if (it != clients_.end()) {
        // Remove from peer_id map
        if (!it->second->peer_id.empty()) {
            peer_id_to_fd_.erase(it->second->peer_id);
            spdlog::info("Peer disconnected: peer_id={}", it->second->peer_id);
        }

        close(fd);
        clients_.erase(it);
    }
}

bool Server::send(const std::string& peer_id, const protocol::Message& msg) {
    std::lock_guard<std::mutex> lock(clients_mutex_);

    auto it = peer_id_to_fd_.find(peer_id);
    if (it == peer_id_to_fd_.end()) {
        spdlog::warn("Cannot send to unknown peer_id={}", peer_id);
        return false;
    }

    int fd = it->second;
    auto encoded = protocol::Codec::encode(msg);

    ssize_t sent = ::send(fd, encoded.data(), encoded.size(), 0);
    if (sent < 0) {
        spdlog::error("Failed to send to peer_id={}: {}", peer_id, strerror(errno));
        return false;
    }

    spdlog::debug("Sent message type={} to peer_id={}", msg.type, peer_id);
    return true;
}

void Server::broadcast(const std::string& capability, const protocol::Message& msg) {
    std::lock_guard<std::mutex> lock(clients_mutex_);

    auto encoded = protocol::Codec::encode(msg);
    int sent_count = 0;

    for (const auto& [fd, client] : clients_) {
        if (!client->registered) continue;

        // Check if client has the required capability
        bool has_capability = capability.empty() ||
            std::find(client->capabilities.begin(), client->capabilities.end(), capability) != client->capabilities.end();

        if (has_capability) {
            ssize_t sent = ::send(fd, encoded.data(), encoded.size(), 0);
            if (sent > 0) {
                sent_count++;
            }
        }
    }

    spdlog::debug("Broadcast message type={} to {} peers with capability={}", msg.type, sent_count, capability);
}

void Server::set_message_callback(MessageCallback callback) {
    message_callback_ = std::move(callback);
}

std::vector<std::string> Server::get_connected_peers() const {
    std::lock_guard<std::mutex> lock(clients_mutex_);

    std::vector<std::string> peers;
    peers.reserve(peer_id_to_fd_.size());

    for (const auto& [peer_id, fd] : peer_id_to_fd_) {
        peers.push_back(peer_id);
    }

    return peers;
}

} // namespace jack::ipc
