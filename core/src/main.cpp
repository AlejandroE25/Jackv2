#include <spdlog/spdlog.h>
#include "ipc/server.hpp"
#include "ipc/router.hpp"
#include <iostream>
#include <csignal>
#include <atomic>
#include <filesystem>
#include <thread>
#include <chrono>

namespace {
std::atomic<bool> shutdown_requested{false};

void signal_handler(int signal) {
    if (signal == SIGINT || signal == SIGTERM) {
        spdlog::info("Shutdown signal received");
        shutdown_requested.store(true);
    }
}

std::string expand_home_path(const std::string& path) {
    if (path.empty() || path[0] != '~') {
        return path;
    }

    const char* home = getenv("HOME");
    if (!home) {
        return path;
    }

    return std::string(home) + path.substr(1);
}
}

int main(int argc, char* argv[]) {
    // Parse command line arguments
    std::string socket_path = "~/.jack/core.sock";
    std::string log_level = "info";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--socket" && i + 1 < argc) {
            socket_path = argv[++i];
        } else if (arg == "--log-level" && i + 1 < argc) {
            log_level = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "JACK v3 Core - Voice-First Conversational Kernel\n\n"
                      << "Usage: jack-core [OPTIONS]\n\n"
                      << "Options:\n"
                      << "  --socket PATH      Unix socket path (default: ~/.jack/core.sock)\n"
                      << "  --log-level LEVEL  Logging level: debug, info, warn, error (default: info)\n"
                      << "  --help, -h         Show this help message\n"
                      << std::endl;
            return 0;
        }
    }

    // Set up logging
    if (log_level == "debug") {
        spdlog::set_level(spdlog::level::debug);
    } else if (log_level == "warn") {
        spdlog::set_level(spdlog::level::warn);
    } else if (log_level == "error") {
        spdlog::set_level(spdlog::level::err);
    } else {
        spdlog::set_level(spdlog::level::info);
    }

    spdlog::info("JACK v3 Core starting...");
    spdlog::info("Socket path: {}", socket_path);
    spdlog::info("Log level: {}", log_level);

    // Set up signal handlers
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Expand home directory in socket path
    socket_path = expand_home_path(socket_path);

    // Create IPC server
    jack::ipc::Server server;
    jack::ipc::Router router(server);

    // Register message handlers
    router.register_handler("stt_result", [&server](const std::string& peer_id, const jack::protocol::Message& msg) {
        spdlog::info("Received STT result from peer_id={}", peer_id);
        // TODO: Process STT result and emit intent_request
    });

    router.register_handler("intent_result", [&server](const std::string& peer_id, const jack::protocol::Message& msg) {
        spdlog::info("Received intent result from peer_id={}", peer_id);
        // TODO: Process intent result and trigger TTS
    });

    router.register_handler("audio_play", [](const std::string& peer_id, const jack::protocol::Message& msg) {
        spdlog::info("Received audio_play from peer_id={}", peer_id);
        // TODO: Play audio
    });

    // Start server
    if (!server.start(socket_path)) {
        spdlog::error("Failed to start IPC server");
        return 1;
    }

    // Start router
    router.start();

    spdlog::info("JACK v3 Core is running. Press Ctrl+C to stop.");

    // Main event loop
    while (!shutdown_requested.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        // TODO: Handle audio capture and VAD
        // TODO: Check peer health
        // TODO: Process audio pipeline
    }

    spdlog::info("JACK v3 Core shutting down...");

    // Clean shutdown
    router.stop();
    server.stop();

    spdlog::info("JACK v3 Core shut down successfully");
    return 0;
}
