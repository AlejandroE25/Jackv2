#include <catch2/catch_test_macros.hpp>
#include "protocol/codec.hpp"
#include <msgpack.hpp>

using namespace jack::protocol;

TEST_CASE("Codec can encode and decode messages", "[codec]") {
    SECTION("Simple message round-trip") {
        // Create a test message
        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["name"] = msgpack::object(std::string("test-peer"), z);

        Message original = Codec::create_message("peer_register", payload);

        // Encode
        auto encoded = Codec::encode(original);
        REQUIRE(encoded.size() > 4);  // At least length prefix + some data

        // Decode
        size_t bytes_consumed = 0;
        auto decoded = Codec::decode(encoded, bytes_consumed);

        REQUIRE(decoded.has_value());
        REQUIRE(bytes_consumed == encoded.size());
        REQUIRE(decoded->id == original.id);
        REQUIRE(decoded->type == original.type);
        REQUIRE(decoded->ts == original.ts);
    }

    SECTION("Incomplete message returns nullopt") {
        Message msg = Codec::create_message("test", {});
        auto encoded = Codec::encode(msg);

        // Take only half the message
        std::vector<uint8_t> partial(encoded.begin(), encoded.begin() + encoded.size() / 2);

        size_t bytes_consumed = 0;
        auto decoded = Codec::decode(partial, bytes_consumed);

        REQUIRE_FALSE(decoded.has_value());
        REQUIRE(bytes_consumed == 0);
    }

    SECTION("Length prefix is correctly formatted") {
        Message msg = Codec::create_message("test", {});
        auto encoded = Codec::encode(msg);

        // Extract length prefix (big-endian)
        uint32_t network_len;
        std::memcpy(&network_len, encoded.data(), 4);
        uint32_t payload_len = ntohl(network_len);

        // Verify total size
        REQUIRE(encoded.size() == 4 + payload_len);
    }
}

TEST_CASE("MessageBuffer handles incremental decoding", "[codec]") {
    SECTION("Can extract complete message from buffer") {
        MessageBuffer buffer;

        msgpack::zone z;
        std::map<std::string, msgpack::object> payload;
        payload["test"] = msgpack::object(std::string("data"), z);

        Message original = Codec::create_message("test_type", payload);
        auto encoded = Codec::encode(original);

        // Append data
        buffer.append(encoded.data(), encoded.size());

        // Decode
        auto decoded = buffer.try_decode();
        REQUIRE(decoded.has_value());
        REQUIRE(decoded->id == original.id);
        REQUIRE(decoded->type == original.type);
        REQUIRE(buffer.size() == 0);  // Buffer should be empty after consuming message
    }

    SECTION("Handles partial messages") {
        MessageBuffer buffer;

        Message msg = Codec::create_message("test", {});
        auto encoded = Codec::encode(msg);

        // Append only first half
        size_t half = encoded.size() / 2;
        buffer.append(encoded.data(), half);

        // Should return nullopt
        auto decoded = buffer.try_decode();
        REQUIRE_FALSE(decoded.has_value());
        REQUIRE(buffer.size() == half);  // Data still in buffer

        // Append rest
        buffer.append(encoded.data() + half, encoded.size() - half);

        // Now should succeed
        decoded = buffer.try_decode();
        REQUIRE(decoded.has_value());
        REQUIRE(buffer.size() == 0);
    }

    SECTION("Handles multiple messages in buffer") {
        MessageBuffer buffer;

        Message msg1 = Codec::create_message("msg1", {});
        Message msg2 = Codec::create_message("msg2", {});

        auto encoded1 = Codec::encode(msg1);
        auto encoded2 = Codec::encode(msg2);

        // Append both messages
        buffer.append(encoded1.data(), encoded1.size());
        buffer.append(encoded2.data(), encoded2.size());

        // Decode first message
        auto decoded1 = buffer.try_decode();
        REQUIRE(decoded1.has_value());
        REQUIRE(decoded1->type == "msg1");

        // Decode second message
        auto decoded2 = buffer.try_decode();
        REQUIRE(decoded2.has_value());
        REQUIRE(decoded2->type == "msg2");

        // Buffer should be empty
        REQUIRE(buffer.size() == 0);
    }
}

TEST_CASE("UUID generation creates valid format", "[codec]") {
    auto uuid = Codec::generate_uuid();

    // Check format: xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx
    REQUIRE(uuid.length() == 36);
    REQUIRE(uuid[8] == '-');
    REQUIRE(uuid[13] == '-');
    REQUIRE(uuid[18] == '-');
    REQUIRE(uuid[23] == '-');
    REQUIRE(uuid[14] == '4');  // Version 4

    // Each call should generate unique UUID
    auto uuid2 = Codec::generate_uuid();
    REQUIRE(uuid != uuid2);
}

TEST_CASE("Timestamp generation returns milliseconds", "[codec]") {
    auto ts1 = Codec::current_timestamp_ms();
    auto ts2 = Codec::current_timestamp_ms();

    // Second timestamp should be >= first
    REQUIRE(ts2 >= ts1);

    // Should be a reasonable Unix timestamp (after 2020)
    REQUIRE(ts1 > 1577836800000);  // Jan 1, 2020 00:00:00 UTC in ms
}
