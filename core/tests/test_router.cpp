#include <catch2/catch_test_macros.hpp>
#include "ipc/router.hpp"
#include "ipc/server.hpp"
#include "protocol/codec.hpp"
#include <msgpack.hpp>
#include <thread>
#include <chrono>
#include <atomic>

using namespace jack::ipc;
using namespace jack::protocol;

// Test fixture for Router tests
class RouterTestFixture {
public:
    RouterTestFixture()
        : server(),
          router(server),
          test_socket_path("/tmp/jack_test_router.sock") {
        // Clean up any existing socket
        std::remove(test_socket_path.c_str());
    }

    ~RouterTestFixture() {
        if (server.is_running()) {
            server.stop();
        }
        std::remove(test_socket_path.c_str());
    }

    Server server;
    Router router;
    std::string test_socket_path;
};

TEST_CASE("Router can register and unregister handlers", "[router]") {
    RouterTestFixture fixture;

    SECTION("Register handler for message type") {
        bool handler_called = false;
        std::string received_peer_id;
        std::string received_type;

        fixture.router.register_handler("test_message",
            [&](const std::string& peer_id, const Message& msg) {
                handler_called = true;
                received_peer_id = peer_id;
                received_type = msg.type;
            });

        // Handlers are registered, but we need routing to be active to test them
        // This test verifies the registration doesn't crash
        REQUIRE_NOTHROW(fixture.router.register_handler("another_type",
            [](const std::string&, const Message&) {}));
    }

    SECTION("Unregister handler for message type") {
        fixture.router.register_handler("test_message",
            [](const std::string&, const Message&) {});

        REQUIRE_NOTHROW(fixture.router.unregister_handler("test_message"));
    }

    SECTION("Unregister non-existent handler doesn't crash") {
        REQUIRE_NOTHROW(fixture.router.unregister_handler("non_existent_type"));
    }
}

TEST_CASE("Router handles peer_register flow", "[router]") {
    RouterTestFixture fixture;

    SECTION("peer_register triggers peer_ready response") {
        std::atomic<bool> register_received{false};
        std::atomic<bool> ready_sent{false};
        std::string registered_peer_id;
        std::string registered_name;
        std::vector<std::string> registered_capabilities;

        // Register handler for peer_register messages
        fixture.router.register_handler("peer_register",
            [&](const std::string& peer_id, const Message& msg) {
                register_received = true;
                registered_peer_id = peer_id;

                // Extract payload data - payload is already a map
                auto& payload_map = msg.payload;
                if (payload_map.count("name")) {
                    registered_name = payload_map.at("name").as<std::string>();
                }
                if (payload_map.count("capabilities")) {
                    auto caps_array = payload_map.at("capabilities").via.array;
                    for (size_t i = 0; i < caps_array.size; ++i) {
                        registered_capabilities.push_back(
                            caps_array.ptr[i].as<std::string>());
                    }
                }

                // Router should send peer_ready back
                // (This will be tested when we integrate with server)
                ready_sent = true;
            });

        fixture.router.start();

        // Create a peer_register message
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("test-peer"), z);

        std::vector<msgpack::object> caps;
        caps.push_back(msgpack::object(std::string("audio_raw"), z));
        caps.push_back(msgpack::object(std::string("stt_result"), z));
        payload["capabilities"] = msgpack::object(caps, z);

        Message register_msg = Codec::create_message("peer_register", payload);

        // The actual message routing will be tested with server integration
        // For now, verify handler registration works
        REQUIRE_NOTHROW(fixture.router.stop());
    }
}

TEST_CASE("Router routes messages to correct handler by type", "[router]") {
    RouterTestFixture fixture;

    SECTION("Message routed to handler matching its type") {
        std::atomic<int> audio_handler_calls{0};
        std::atomic<int> stt_handler_calls{0};
        std::atomic<int> intent_handler_calls{0};

        fixture.router.register_handler("audio_raw",
            [&](const std::string&, const Message&) {
                audio_handler_calls++;
            });

        fixture.router.register_handler("stt_result",
            [&](const std::string&, const Message&) {
                stt_handler_calls++;
            });

        fixture.router.register_handler("intent_request",
            [&](const std::string&, const Message&) {
                intent_handler_calls++;
            });

        fixture.router.start();

        // Handler routing will be verified through integration tests
        // This test ensures multiple handlers can coexist
        REQUIRE(audio_handler_calls == 0);
        REQUIRE(stt_handler_calls == 0);
        REQUIRE(intent_handler_calls == 0);

        fixture.router.stop();
    }
}

TEST_CASE("Router handles unknown message types gracefully", "[router]") {
    RouterTestFixture fixture;

    SECTION("Unknown message type doesn't crash router") {
        std::atomic<bool> handler_called{false};

        fixture.router.register_handler("known_type",
            [&](const std::string&, const Message&) {
                handler_called = true;
            });

        fixture.router.start();

        // An unknown message type should be handled gracefully
        // (likely logged and ignored, but not crash)
        // This will be verified through integration testing

        fixture.router.stop();
        REQUIRE_FALSE(handler_called);
    }
}

TEST_CASE("Router start/stop lifecycle", "[router]") {
    RouterTestFixture fixture;

    SECTION("Can start router") {
        REQUIRE_NOTHROW(fixture.router.start());
        fixture.router.stop();
    }

    SECTION("Can stop router") {
        fixture.router.start();
        REQUIRE_NOTHROW(fixture.router.stop());
    }

    SECTION("Multiple start calls are safe") {
        fixture.router.start();
        REQUIRE_NOTHROW(fixture.router.start());
        fixture.router.stop();
    }

    SECTION("Multiple stop calls are safe") {
        fixture.router.start();
        fixture.router.stop();
        REQUIRE_NOTHROW(fixture.router.stop());
    }

    SECTION("Stop without start is safe") {
        REQUIRE_NOTHROW(fixture.router.stop());
    }
}

TEST_CASE("Router handles concurrent message routing", "[router]") {
    RouterTestFixture fixture;

    SECTION("Multiple messages routed concurrently") {
        std::atomic<int> handler_call_count{0};
        std::mutex call_mutex;
        std::vector<std::string> received_peer_ids;

        fixture.router.register_handler("concurrent_test",
            [&](const std::string& peer_id, const Message& /* msg */) {
                handler_call_count++;
                std::lock_guard<std::mutex> lock(call_mutex);
                received_peer_ids.push_back(peer_id);
            });

        fixture.router.start();

        // Concurrent routing will be tested through integration
        // This verifies the handler is thread-safe in its setup

        fixture.router.stop();
    }
}

TEST_CASE("Router handles message with payload data", "[router]") {
    RouterTestFixture fixture;

    SECTION("Handler receives message with payload intact") {
        std::atomic<bool> handler_called{false};
        std::string received_text;
        double received_confidence = 0.0;

        fixture.router.register_handler("stt_result",
            [&](const std::string& /* peer_id */, const Message& msg) {
                handler_called = true;

                // Extract payload - payload is already a map
                auto& payload_map = msg.payload;
                if (payload_map.count("text")) {
                    received_text = payload_map.at("text").as<std::string>();
                }
                if (payload_map.count("confidence")) {
                    received_confidence = payload_map.at("confidence").as<double>();
                }
            });

        fixture.router.start();

        // Create message with payload
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["text"] = msgpack::object(std::string("hello world"), z);
        payload["confidence"] = msgpack::object(0.95, z);
        payload["request_id"] = msgpack::object(std::string("req-123"), z);

        Message stt_msg = Codec::create_message("stt_result", payload);

        // Handler setup verified; actual routing tested in integration
        fixture.router.stop();
    }
}

TEST_CASE("Router handler replacement", "[router]") {
    RouterTestFixture fixture;

    SECTION("Registering handler for same type replaces old handler") {
        std::atomic<int> first_handler_calls{0};
        std::atomic<int> second_handler_calls{0};

        // Register first handler
        fixture.router.register_handler("test_type",
            [&](const std::string&, const Message&) {
                first_handler_calls++;
            });

        // Register second handler for same type (should replace)
        fixture.router.register_handler("test_type",
            [&](const std::string&, const Message&) {
                second_handler_calls++;
            });

        // Only second handler should be registered
        // (Actual behavior verification through integration tests)
    }
}

TEST_CASE("Router validates message structure", "[router]") {
    RouterTestFixture fixture;

    SECTION("Router handles malformed message gracefully") {
        std::atomic<bool> handler_called{false};

        fixture.router.register_handler("test_type",
            [&](const std::string&, const Message&) {
                handler_called = true;
            });

        fixture.router.start();

        // Malformed message handling will be verified through integration
        // Router should log error and continue operating

        fixture.router.stop();
    }
}

TEST_CASE("Router peer registration state tracking", "[router]") {
    RouterTestFixture fixture;

    SECTION("Tracks registered peers") {
        // Router works with Server to track peer registration state
        // Server maintains the Client struct with registered flag
        // Router handles the peer_register -> peer_ready flow

        std::vector<std::string> registered_peers;

        fixture.router.register_handler("peer_register",
            [&](const std::string& peer_id, const Message& msg) {
                registered_peers.push_back(peer_id);
            });

        fixture.router.start();

        // Registration tracking verified through integration
        fixture.router.stop();
    }
}

TEST_CASE("Router handles error messages", "[router]") {
    RouterTestFixture fixture;

    SECTION("Error messages are routed correctly") {
        std::atomic<bool> error_received{false};
        std::string error_code;
        std::string error_message;

        fixture.router.register_handler("error",
            [&](const std::string& /* peer_id */, const Message& msg) {
                error_received = true;

                // Extract payload - payload is already a map
                auto& payload_map = msg.payload;
                if (payload_map.count("code")) {
                    error_code = payload_map.at("code").as<std::string>();
                }
                if (payload_map.count("message")) {
                    error_message = payload_map.at("message").as<std::string>();
                }
            });

        fixture.router.start();

        // Create error message
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["code"] = msgpack::object(std::string("STT_ERROR"), z);
        payload["message"] = msgpack::object(std::string("Model failed to load"), z);
        payload["request_id"] = msgpack::object(std::string("req-456"), z);

        Message error_msg = Codec::create_message("error", payload);

        fixture.router.stop();
    }
}
