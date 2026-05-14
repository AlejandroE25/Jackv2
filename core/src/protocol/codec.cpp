#include "codec.hpp"
#include <spdlog/spdlog.h>
#include <random>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <arpa/inet.h>

namespace jack::protocol {

std::vector<uint8_t> Codec::encode(const Message& msg) {
    // Serialize to MessagePack
    msgpack::sbuffer sbuf;
    msgpack::pack(sbuf, msg);

    // Create length-prefixed frame: [4-byte length][msgpack payload]
    uint32_t payload_len = static_cast<uint32_t>(sbuf.size());
    uint32_t network_len = htonl(payload_len);  // Convert to big-endian

    std::vector<uint8_t> result;
    result.reserve(4 + payload_len);

    // Write length prefix
    auto len_bytes = reinterpret_cast<const uint8_t*>(&network_len);
    result.insert(result.end(), len_bytes, len_bytes + 4);

    // Write payload
    result.insert(result.end(), sbuf.data(), sbuf.data() + sbuf.size());

    spdlog::debug("Encoded message type={} id={} size={} bytes", msg.type, msg.id, result.size());

    return result;
}

std::optional<Message> Codec::decode(const std::vector<uint8_t>& buffer, size_t& bytes_consumed) {
    bytes_consumed = 0;

    // Need at least 4 bytes for length prefix
    if (buffer.size() < 4) {
        return std::nullopt;
    }

    // Read length prefix (big-endian)
    uint32_t network_len;
    std::memcpy(&network_len, buffer.data(), 4);
    uint32_t payload_len = ntohl(network_len);

    // Check if we have the complete message
    size_t total_len = 4 + payload_len;
    if (buffer.size() < total_len) {
        return std::nullopt;
    }

    // Deserialize MessagePack payload
    try {
        msgpack::object_handle oh = msgpack::unpack(
            reinterpret_cast<const char*>(buffer.data() + 4),
            payload_len
        );

        // Parse the message object manually to handle payload conversion
        msgpack::object obj = oh.get();

        if (obj.type != msgpack::type::MAP) {
            spdlog::error("MessagePack decode error: expected MAP, got {}", static_cast<int>(obj.type));
            return std::nullopt;
        }

        Message msg;
        msgpack::object_map map = obj.via.map;

        // Extract fields from map
        for (uint32_t i = 0; i < map.size; ++i) {
            std::string key = map.ptr[i].key.as<std::string>();
            msgpack::object& value = map.ptr[i].val;

            if (key == "id") {
                msg.id = value.as<std::string>();
            } else if (key == "type") {
                msg.type = value.as<std::string>();
            } else if (key == "ts") {
                msg.ts = value.as<int64_t>();
            } else if (key == "payload") {
                // Store payload as nested map of msgpack objects
                if (value.type == msgpack::type::MAP) {
                    msgpack::object_map payload_map = value.via.map;
                    for (uint32_t j = 0; j < payload_map.size; ++j) {
                        std::string payload_key = payload_map.ptr[j].key.as<std::string>();
                        // Store the object directly (it references data in oh which we keep alive)
                        msg.payload[payload_key] = payload_map.ptr[j].val;
                    }
                }
            }
        }

        bytes_consumed = total_len;

        spdlog::debug("Decoded message type={} id={} consumed={} bytes", msg.type, msg.id, bytes_consumed);

        return msg;
    } catch (const msgpack::type_error& e) {
        spdlog::error("MessagePack decode error: {}", e.what());
        return std::nullopt;
    } catch (const std::bad_cast& e) {
        spdlog::error("MessagePack decode error: std::bad_cast");
        return std::nullopt;
    }
}

std::string Codec::generate_uuid() {
    // Simple UUID v4 generation using random
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<uint64_t> dis;

    uint64_t data1 = dis(gen);
    uint64_t data2 = dis(gen);

    std::ostringstream oss;
    oss << std::hex << std::setfill('0')
        << std::setw(8) << (data1 >> 32)
        << '-'
        << std::setw(4) << ((data1 >> 16) & 0xFFFF)
        << '-'
        << std::setw(4) << (0x4000 | ((data1 & 0x0FFF)))  // Version 4
        << '-'
        << std::setw(4) << (0x8000 | ((data2 >> 48) & 0x3FFF))  // Variant 10
        << '-'
        << std::setw(12) << (data2 & 0xFFFFFFFFFFFF);

    return oss.str();
}

int64_t Codec::current_timestamp_ms() {
    auto now = std::chrono::system_clock::now();
    auto duration = now.time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
}

Message Codec::create_message(const std::string& type,
                               const std::map<std::string, msgpack::object>& payload) {
    Message msg;
    msg.id = generate_uuid();
    msg.type = type;
    msg.ts = current_timestamp_ms();
    msg.payload = payload;
    return msg;
}

// MessageBuffer implementation
void MessageBuffer::append(const uint8_t* data, size_t len) {
    buffer_.insert(buffer_.end(), data, data + len);
}

std::optional<Message> MessageBuffer::try_decode() {
    size_t bytes_consumed = 0;
    auto msg = Codec::decode(buffer_, bytes_consumed);

    if (msg.has_value()) {
        // Remove consumed bytes from buffer
        buffer_.erase(buffer_.begin(), buffer_.begin() + bytes_consumed);
    }

    return msg;
}

} // namespace jack::protocol
