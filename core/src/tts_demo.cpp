#include "audio/player.hpp"
#include "speech/tts.hpp"
#include <spdlog/spdlog.h>
#include <iostream>
#include <thread>
#include <chrono>
#include <filesystem>
#include <array>

int main(int argc, char* argv[]) {
    // Set log level to info
    spdlog::set_level(spdlog::level::info);

    std::string text = "Hello, I am Jack, a voice-first conversational kernel built with C++ and Test Driven Development.";

    // Parse arguments
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "JACK v3 TTS Demo\n";
            std::cout << "Usage: " << argv[0] << " [text]\n\n";
            std::cout << "Examples:\n";
            std::cout << "  " << argv[0] << " \"Hello world\"\n";
            std::cout << "  " << argv[0] << " \"Good morning\"\n";
            return 0;
        } else {
            text = arg;
        }
    }

    std::cout << "JACK v3 TTS Demo\n";
    std::cout << "================\n\n";
    std::cout << "Text to speak: \"" << text << "\"\n\n";

    // Check if Piper is installed
    std::cout << "Checking for Piper TTS...\n";
    if (system("which piper > /dev/null 2>&1") != 0) {
        std::cerr << "\nERROR: Piper TTS not found in PATH!\n";
        std::cerr << "Please install Piper: https://github.com/rhasspy/piper\n";
        std::cerr << "\nOn macOS with Homebrew:\n";
        std::cerr << "  brew install piper-tts\n\n";
        std::cerr << "Or download from releases and add to PATH.\n";
        return 1;
    }

    std::cout << "✓ Piper found\n\n";

    // Get full path to piper
    std::array<char, 256> buffer{};
    std::string piper_path;
    std::unique_ptr<FILE, decltype(&pclose)> pipe(popen("which piper", "r"), pclose);
    if (pipe && fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) {
        piper_path = buffer.data();
        // Remove trailing newline
        if (!piper_path.empty() && piper_path.back() == '\n') {
            piper_path.pop_back();
        }
    }

    if (piper_path.empty()) {
        std::cerr << "ERROR: Could not determine piper path!\n";
        return 1;
    }

    std::cout << "Using Piper at: " << piper_path << "\n\n";

    // JACK uses British Male voice
    const char* home = getenv("HOME");
    if (!home) {
        std::cerr << "ERROR: HOME environment variable not set!\n";
        return 1;
    }

    std::string model_path = std::string(home) + "/.local/share/piper/voices/en_GB-northern_english_male-medium.onnx";

    if (!std::filesystem::exists(model_path)) {
        std::cerr << "ERROR: JACK's voice model not found!\n";
        std::cerr << "Expected: " << model_path << "\n\n";
        std::cerr << "Download with:\n";
        std::cerr << "  piper --download-model en_GB-northern_english_male-medium\n";
        return 1;
    }

    std::cout << "Voice: British Male (JACK)\n";
    std::cout << "Model: " << model_path << "\n\n";

    // Initialize TTS
    std::cout << "Initializing TTS...\n";
    jack::speech::TTS tts(piper_path, model_path);

    // Synthesize text to audio
    std::cout << "Synthesizing speech...\n";
    std::vector<int16_t> audio;

    if (!tts.synthesize(text, audio)) {
        std::cerr << "\nERROR: Failed to synthesize speech!\n";
        std::cerr << "You may need to specify a model path.\n";
        std::cerr << "\nTry:\n";
        std::cerr << "  piper --download-dir ~/.piper/models\n";
        std::cerr << "  # Then set model path in code\n";
        return 1;
    }

    std::cout << "✓ Generated " << audio.size() << " audio samples\n\n";

    // Initialize audio player with TTS sample rate
    std::cout << "Initializing audio player...\n";
    jack::audio::Player player(tts.get_sample_rate());

    if (!player.start()) {
        std::cerr << "ERROR: Failed to start audio player!\n";
        return 1;
    }

    std::cout << "✓ Audio player started\n\n";

    // Play the audio
    std::cout << "Playing audio...\n";
    if (!player.queue(audio.data(), audio.size())) {
        std::cerr << "ERROR: Failed to queue audio!\n";
        player.stop();
        return 1;
    }

    // Wait for playback to complete
    while (!player.is_queue_empty()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    // Give a bit of extra time for audio to finish
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    std::cout << "✓ Playback complete!\n\n";

    // Cleanup
    player.stop();

    std::cout << "TTS Demo finished successfully.\n";
    return 0;
}
