#include "audio/capture.hpp"
#include "audio/vad.hpp"
#include "ipc/server.hpp"
#include "protocol/codec.hpp"
#include <spdlog/spdlog.h>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

using namespace jack;

std::atomic<bool> running{true};

void signal_handler(int) {
    running = false;
}

int main() {
    // Set log level
    spdlog::set_level(spdlog::level::info);

    std::cout << "=== Audio Capture → Parakeet STT Test ===\n\n";
    std::cout << "This test will:\n";
    std::cout << "1. Start IPC server on /tmp/jack_parakeet_test.sock\n";
    std::cout << "2. Wait for Parakeet peer to connect\n";
    std::cout << "3. Capture audio from microphone\n";
    std::cout << "4. Detect speech using VAD\n";
    std::cout << "5. Send audio to Parakeet for transcription\n";
    std::cout << "6. Display transcription results\n\n";

    std::cout << "Please start the Parakeet peer in another terminal:\n";
    std::cout << "  cd peers/parakeet\n";
    std::cout << "  python3 main.py --socket /tmp/jack_parakeet_test.sock\n\n";

    // Setup signal handler
    std::signal(SIGINT, signal_handler);

    // Start IPC server
    const std::string socket_path = "/tmp/jack_parakeet_test.sock";
    ipc::Server server;

    if (!server.start(socket_path)) {
        spdlog::error("Failed to start server");
        return 1;
    }

    std::cout << "Server started, waiting for Parakeet peer to connect...\n";

    // Wait for peer to register
    std::string parakeet_peer_id;
    std::atomic<int> transcription_count{0};

    // Setup message handler
    server.set_message_callback([&](const std::string& peer_id, const protocol::Message& msg) {
        spdlog::info("Received message type: {} from peer: {}", msg.type, peer_id);

        if (msg.type == "stt_result") {
            // Got transcription result
            auto text_it = msg.payload.find("text");
            if (text_it != msg.payload.end()) {
                std::string text = text_it->second.as<std::string>();
                std::cout << "\n>>> Transcription: " << text << "\n\n";
                transcription_count++;
            }
        }
    });

    // Wait for peer to connect (check connected peers list)
    auto start_wait = std::chrono::steady_clock::now();
    while (running) {
        auto peers = server.get_connected_peers();
        if (!peers.empty()) {
            parakeet_peer_id = peers[0];  // Take first peer
            std::cout << "✓ Peer connected: " << parakeet_peer_id << "\n\n";
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        auto elapsed = std::chrono::steady_clock::now() - start_wait;
        if (elapsed > std::chrono::seconds(30)) {
            std::cout << "Timeout waiting for Parakeet peer. Exiting.\n";
            server.stop();
            return 1;
        }
    }

    if (!running) {
        server.stop();
        return 0;
    }

    // Initialize audio capture
    std::cout << "Initializing audio capture...\n";
    audio::Capture capture(16000);

    // List available devices
    auto devices = audio::Capture::get_input_devices();
    std::cout << "\nAvailable input devices:\n";
    for (const auto& dev : devices) {
        std::cout << "  [" << dev.index << "] " << dev.name << "\n";
    }

    // Use device 1 (MacBook Pro Microphone) instead of default device 0
    std::cout << "\nUsing device 1 (MacBook Pro Microphone)...\n";
    if (!capture.set_device(1)) {
        spdlog::error("Failed to set audio device to index 1");
        server.stop();
        return 1;
    }

    if (!capture.start()) {
        spdlog::error("Failed to start audio capture");
        server.stop();
        return 1;
    }

    std::cout << "\n✓ Audio capture started\n";

    // Initialize VAD
    audio::VAD vad(audio::VADSensitivity::Medium);
    std::cout << "✓ VAD initialized\n\n";

    std::cout << "Ready! Speak into your microphone...\n";
    std::cout << "Press Ctrl+C to stop.\n\n";

    // Capture audio and process with VAD
    capture.set_callback([&](const int16_t* samples, size_t num_samples) {
        if (!running || parakeet_peer_id.empty()) return;

        // Process with VAD
        auto result = vad.process(samples, num_samples);

        if (result == audio::VADResult::SpeechStart) {
            std::cout << "[Speech detected...]\n";
        }
        else if (result == audio::VADResult::SpeechEnd) {
            std::cout << "[Speech ended, sending to Parakeet...]\n";

            // Get complete utterance
            auto utterance = vad.get_utterance();

            if (utterance.empty()) {
                std::cout << "[Warning: Empty utterance]\n";
                return;
            }

            // Convert to bytes
            std::vector<uint8_t> audio_bytes(
                reinterpret_cast<const uint8_t*>(utterance.data()),
                reinterpret_cast<const uint8_t*>(utterance.data() + utterance.size())
            );

            // Create audio_raw message
            msgpack::sbuffer sbuf;
            msgpack::packer<msgpack::sbuffer> pk(&sbuf);

            pk.pack_map(2);
            pk.pack("audio");
            pk.pack_bin(audio_bytes.size());
            pk.pack_bin_body(reinterpret_cast<const char*>(audio_bytes.data()), audio_bytes.size());
            pk.pack("sample_rate");
            pk.pack(16000);

            // Parse to map
            msgpack::object_handle oh = msgpack::unpack(sbuf.data(), sbuf.size());
            std::map<std::string, msgpack::object> payload = oh.get().as<std::map<std::string, msgpack::object>>();

            // Send via server
            auto msg = protocol::Codec::create_message("audio_raw", payload);
            server.send(parakeet_peer_id, msg);

            std::cout << "[Sent " << utterance.size() << " samples to Parakeet]\n";
        }
    });

    // Main loop
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    std::cout << "\nStopping...\n";

    // Cleanup
    capture.stop();
    server.stop();

    std::cout << "\nTotal transcriptions received: " << transcription_count << "\n";
    std::cout << "Test complete.\n";

    return 0;
}
