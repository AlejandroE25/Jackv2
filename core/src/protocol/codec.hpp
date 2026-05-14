#pragma once

#include <msgpack.hpp>
#include <string>
#include <vector>
#include <map>
#include <optional>
#include <cstdint>

namespace jack::protocol {

// Message envelope structure
struct Message {
    std::string id;                              // UUID v4
    std::string type;                            // Message type (e.g., "peer_register")
    int64_t ts;                                  // Timestamp in milliseconds
    std::map<std::string, msgpack::object> payload;  // Flexible payload

    MSGPACK_DEFINE_MAP(id, type, ts, payload);
};

// Codec class for encoding/decoding MessagePack messages with length-prefix framing
class Codec {
public:
    // Encode a message to MessagePack with 4-byte big-endian length prefix
    static std::vector<uint8_t> encode(const Message& msg);

    // Decode a length-prefixed MessagePack message
    // Returns nullopt if buffer doesn't contain a complete message
    static std::optional<Message> decode(const std::vector<uint8_t>& buffer, size_t& bytes_consumed);

    // Generate a UUID v4 string
    static std::string generate_uuid();

    // Get current timestamp in milliseconds
    static int64_t current_timestamp_ms();

    // Helper to create a message with current timestamp and generated UUID
    static Message create_message(const std::string& type,
                                   const std::map<std::string, msgpack::object>& payload);
};

// Helper class for incremental decoding (stateful buffer management)
class MessageBuffer {
public:
    MessageBuffer() = default;

    // Append data to internal buffer
    void append(const uint8_t* data, size_t len);

    // Try to extract next complete message
    // Returns nullopt if no complete message available
    std::optional<Message> try_decode();

    // Get number of bytes currently buffered
    size_t size() const { return buffer_.size(); }

    // Clear the buffer
    void clear() { buffer_.clear(); }

private:
    std::vector<uint8_t> buffer_;
};

} // namespace jack::protocol
