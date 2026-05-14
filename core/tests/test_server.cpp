#include <catch2/catch_test_macros.hpp>
#include "ipc/server.hpp"
#include "protocol/codec.hpp"
#include <msgpack.hpp>
#include <thread>
#include <chrono>
#include <atomic>
#include <filesystem>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace jack::ipc;
using namespace jack::protocol;

// Helper class to create a Unix socket client for testing
class TestClient {
public:
    TestClient() : fd_(-1) {}

    ~TestClient() {
        disconnect();
    }

    bool connect(const std::string& socket_path) {
        fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd_ < 0) {
            return false;
        }

        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);

        if (::connect(fd_, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
            close(fd_);
            fd_ = -1;
            return false;
        }

        return true;
    }

    void disconnect() {
        if (fd_ >= 0) {
            close(fd_);
            fd_ = -1;
        }
    }

    bool send_message(const Message& msg) {
        if (fd_ < 0) return false;

        auto encoded = Codec::encode(msg);
        ssize_t sent = ::send(fd_, encoded.data(), encoded.size(), 0);
        return sent == static_cast<ssize_t>(encoded.size());
    }

    std::optional<Message> receive_message(int timeout_ms = 1000) {
        if (fd_ < 0) return std::nullopt;

        MessageBuffer buffer;
        auto start = std::chrono::steady_clock::now();

        while (true) {
            // Check timeout
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count();
            if (elapsed > timeout_ms) {
                return std::nullopt;
            }

            // Try to receive data
            uint8_t recv_buffer[4096];
            ssize_t bytes_read = recv(fd_, recv_buffer, sizeof(recv_buffer), MSG_DONTWAIT);

            if (bytes_read > 0) {
                buffer.append(recv_buffer, bytes_read);

                // Try to decode a message
                auto msg = buffer.try_decode();
                if (msg.has_value()) {
                    return msg;
                }
            } else if (bytes_read < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                // Error occurred
                return std::nullopt;
            }

            // Small sleep to avoid busy-waiting
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    int fd() const { return fd_; }

private:
    int fd_;
};

// Test fixture for Server tests
class ServerTestFixture {
public:
    ServerTestFixture()
        : test_socket_path("/tmp/jack_test_server.sock") {
        // Clean up any existing socket
        std::remove(test_socket_path.c_str());
    }

    ~ServerTestFixture() {
        if (server.is_running()) {
            server.stop();
        }
        std::remove(test_socket_path.c_str());
    }

    Server server;
    std::string test_socket_path;
};

TEST_CASE("Server can start and stop", "[server]") {
    ServerTestFixture fixture;

    SECTION("Server starts successfully") {
        bool started = fixture.server.start(fixture.test_socket_path);
        REQUIRE(started);
        REQUIRE(fixture.server.is_running());
        fixture.server.stop();
    }

    SECTION("Server stops successfully") {
        fixture.server.start(fixture.test_socket_path);
        REQUIRE_NOTHROW(fixture.server.stop());
        REQUIRE_FALSE(fixture.server.is_running());
    }

    SECTION("Cannot start server twice") {
        fixture.server.start(fixture.test_socket_path);
        bool started_again = fixture.server.start(fixture.test_socket_path);
        REQUIRE_FALSE(started_again);
        fixture.server.stop();
    }

    SECTION("Stopping non-running server is safe") {
        REQUIRE_NOTHROW(fixture.server.stop());
    }
}

TEST_CASE("Server accepts client connections", "[server]") {
    ServerTestFixture fixture;
    fixture.server.start(fixture.test_socket_path);

    // Give server time to start accepting
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    SECTION("Single client can connect") {
        TestClient client;
        bool connected = client.connect(fixture.test_socket_path);
        REQUIRE(connected);
    }

    SECTION("Multiple clients can connect") {
        TestClient client1, client2, client3;

        REQUIRE(client1.connect(fixture.test_socket_path));
        REQUIRE(client2.connect(fixture.test_socket_path));
        REQUIRE(client3.connect(fixture.test_socket_path));
    }

    SECTION("Client can disconnect cleanly") {
        TestClient client;
        client.connect(fixture.test_socket_path);
        REQUIRE_NOTHROW(client.disconnect());
    }
}

TEST_CASE("Server handles peer registration", "[server]") {
    ServerTestFixture fixture;
    fixture.server.start(fixture.test_socket_path);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    SECTION("Peer registration returns peer_ready") {
        TestClient client;
        REQUIRE(client.connect(fixture.test_socket_path));

        // Send peer_register message
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("test-peer"), z);

        std::vector<msgpack::object> caps;
        caps.push_back(msgpack::object(std::string("audio_raw"), z));
        payload["capabilities"] = msgpack::object(caps, z);

        Message register_msg = Codec::create_message("peer_register", payload);
        REQUIRE(client.send_message(register_msg));

        // Receive peer_ready response
        auto response = client.receive_message();
        REQUIRE(response.has_value());
        REQUIRE(response->type == "peer_ready");

        // Verify peer_id is in payload
        REQUIRE(response->payload.count("peer_id") > 0);
        std::string peer_id = response->payload.at("peer_id").as<std::string>();
        REQUIRE_FALSE(peer_id.empty());
    }

    SECTION("Registered peer appears in connected peers list") {
        TestClient client;
        client.connect(fixture.test_socket_path);

        // Register peer
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("test-peer"), z);
        payload["capabilities"] = msgpack::object(std::vector<msgpack::object>(), z);

        Message register_msg = Codec::create_message("peer_register", payload);
        client.send_message(register_msg);

        auto response = client.receive_message();
        REQUIRE(response.has_value());

        // Give server time to update internal state
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

        auto peers = fixture.server.get_connected_peers();
        REQUIRE(peers.size() == 1);
    }

    SECTION("Multiple peers can register") {
        TestClient client1, client2;
        client1.connect(fixture.test_socket_path);
        client2.connect(fixture.test_socket_path);

        // Register first peer
        msgpack::zone z1;
        std::map<std::string, msgpack::object> payload1;
        payload1["name"] = msgpack::object(std::string("peer1"), z1);
        payload1["capabilities"] = msgpack::object(std::vector<msgpack::object>(), z1);

        Message reg1 = Codec::create_message("peer_register", payload1);
        client1.send_message(reg1);

        // Wait for first response before sending second
        auto resp1 = client1.receive_message();
        REQUIRE(resp1.has_value());
        REQUIRE(resp1->type == "peer_ready");
        std::string peer_id1 = resp1->payload.at("peer_id").as<std::string>();

        // Now register second peer
        msgpack::zone z2;
        std::map<std::string, msgpack::object> payload2;
        payload2["name"] = msgpack::object(std::string("peer2"), z2);
        payload2["capabilities"] = msgpack::object(std::vector<msgpack::object>(), z2);

        Message reg2 = Codec::create_message("peer_register", payload2);
        client2.send_message(reg2);

        auto resp2 = client2.receive_message();
        REQUIRE(resp2.has_value());
        REQUIRE(resp2->type == "peer_ready");

        // Verify different peer IDs
        std::string peer_id2 = resp2->payload.at("peer_id").as<std::string>();
        REQUIRE(peer_id1 != peer_id2);
    }
}

TEST_CASE("Server routes messages through callback", "[server]") {
    ServerTestFixture fixture;

    std::atomic<int> message_count{0};
    std::string received_peer_id;
    std::string received_type;

    fixture.server.set_message_callback(
        [&](const std::string& peer_id, const Message& msg) {
            message_count++;
            received_peer_id = peer_id;
            received_type = msg.type;
        });

    fixture.server.start(fixture.test_socket_path);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    SECTION("Callback receives messages from registered peer") {
        TestClient client;
        client.connect(fixture.test_socket_path);

        // Register first
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("test-peer"), z);
        payload["capabilities"] = msgpack::object(std::vector<msgpack::object>(), z);

        Message register_msg = Codec::create_message("peer_register", payload);
        client.send_message(register_msg);

        auto ready = client.receive_message();
        REQUIRE(ready.has_value());

        // Now send a regular message
        std::map<std::string, msgpack::object> test_payload;
        test_payload["data"] = msgpack::object(std::string("hello"), z);
        Message test_msg = Codec::create_message("test_message", test_payload);
        client.send_message(test_msg);

        // Wait for callback
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        REQUIRE(message_count == 1);
        REQUIRE(received_type == "test_message");
        REQUIRE_FALSE(received_peer_id.empty());
    }

    SECTION("Unregistered peer messages are not forwarded") {
        TestClient client;
        client.connect(fixture.test_socket_path);

        // Send message WITHOUT registering
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["data"] = msgpack::object(std::string("hello"), z);
        Message msg = Codec::create_message("test_message", payload);
        client.send_message(msg);

        // Wait and verify no callback
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        REQUIRE(message_count == 0);
    }
}

TEST_CASE("Server can send messages to specific peers", "[server]") {
    ServerTestFixture fixture;
    fixture.server.start(fixture.test_socket_path);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    SECTION("Send to registered peer succeeds") {
        TestClient client;
        client.connect(fixture.test_socket_path);

        // Register
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("test-peer"), z);
        payload["capabilities"] = msgpack::object(std::vector<msgpack::object>(), z);

        Message register_msg = Codec::create_message("peer_register", payload);
        client.send_message(register_msg);

        auto ready = client.receive_message();
        REQUIRE(ready.has_value());
        std::string peer_id = ready->payload.at("peer_id").as<std::string>();

        // Server sends message to peer
        std::map<std::string, msgpack::object> test_payload;
        test_payload["text"] = msgpack::object(std::string("hello from server"), z);
        Message server_msg = Codec::create_message("server_message", test_payload);

        bool sent = fixture.server.send(peer_id, server_msg);
        REQUIRE(sent);

        // Client receives message
        auto received = client.receive_message();
        REQUIRE(received.has_value());
        REQUIRE(received->type == "server_message");
    }

    SECTION("Send to unknown peer fails") {
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        Message msg = Codec::create_message("test", payload);

        bool sent = fixture.server.send("unknown-peer-id", msg);
        REQUIRE_FALSE(sent);
    }
}

TEST_CASE("Server handles client disconnection", "[server]") {
    ServerTestFixture fixture;
    fixture.server.start(fixture.test_socket_path);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    SECTION("Disconnected peer is removed from peer list") {
        TestClient client;
        client.connect(fixture.test_socket_path);

        // Register
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("test-peer"), z);
        payload["capabilities"] = msgpack::object(std::vector<msgpack::object>(), z);

        Message register_msg = Codec::create_message("peer_register", payload);
        client.send_message(register_msg);
        client.receive_message(); // peer_ready

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        REQUIRE(fixture.server.get_connected_peers().size() == 1);

        // Disconnect
        client.disconnect();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        // Peer should be removed
        REQUIRE(fixture.server.get_connected_peers().size() == 0);
    }
}

TEST_CASE("Server handles partial messages correctly", "[server]") {
    ServerTestFixture fixture;
    fixture.server.start(fixture.test_socket_path);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    SECTION("Message split across multiple sends") {
        TestClient client;
        client.connect(fixture.test_socket_path);

        // Create a message and encode it
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("test-peer"), z);
        payload["capabilities"] = msgpack::object(std::vector<msgpack::object>(), z);

        Message register_msg = Codec::create_message("peer_register", payload);
        auto encoded = Codec::encode(register_msg);

        // Send first half
        size_t half = encoded.size() / 2;
        ::send(client.fd(), encoded.data(), half, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

        // Send second half
        ::send(client.fd(), encoded.data() + half, encoded.size() - half, 0);

        // Should still receive peer_ready
        auto response = client.receive_message();
        REQUIRE(response.has_value());
        REQUIRE(response->type == "peer_ready");
    }
}

TEST_CASE("Server broadcast functionality", "[server]") {
    ServerTestFixture fixture;
    fixture.server.start(fixture.test_socket_path);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    SECTION("Broadcast sends to all registered peers") {
        TestClient client1, client2, client3;

        // Connect all clients
        client1.connect(fixture.test_socket_path);
        client2.connect(fixture.test_socket_path);
        client3.connect(fixture.test_socket_path);

        // Register all peers
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("peer"), z);
        payload["capabilities"] = msgpack::object(std::vector<msgpack::object>(), z);

        Message reg = Codec::create_message("peer_register", payload);
        client1.send_message(reg);
        client2.send_message(reg);
        client3.send_message(reg);

        // Wait for all peer_ready responses
        client1.receive_message();
        client2.receive_message();
        client3.receive_message();

        std::this_thread::sleep_for(std::chrono::milliseconds(50));

        // Broadcast message
        std::map<std::string, msgpack::object> broadcast_payload;
        broadcast_payload["text"] = msgpack::object(std::string("broadcast test"), z);
        Message broadcast_msg = Codec::create_message("broadcast", broadcast_payload);

        fixture.server.broadcast("", broadcast_msg);

        // All clients should receive
        auto msg1 = client1.receive_message();
        auto msg2 = client2.receive_message();
        auto msg3 = client3.receive_message();

        REQUIRE(msg1.has_value());
        REQUIRE(msg2.has_value());
        REQUIRE(msg3.has_value());
        REQUIRE(msg1->type == "broadcast");
        REQUIRE(msg2->type == "broadcast");
        REQUIRE(msg3->type == "broadcast");
    }
}

TEST_CASE("Server cleanup on shutdown", "[server]") {
    ServerTestFixture fixture;
    fixture.server.start(fixture.test_socket_path);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    SECTION("Socket file is removed on stop") {
        REQUIRE(std::filesystem::exists(fixture.test_socket_path));
        fixture.server.stop();

        // Socket file should be removed
        REQUIRE_FALSE(std::filesystem::exists(fixture.test_socket_path));
    }

    SECTION("All client connections closed on stop") {
        TestClient client1, client2;
        client1.connect(fixture.test_socket_path);
        client2.connect(fixture.test_socket_path);

        fixture.server.stop();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        // Attempting to receive should fail (connection closed)
        auto msg = client1.receive_message(500);
        REQUIRE_FALSE(msg.has_value());
    }
}
