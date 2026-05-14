#include "tts.hpp"
#include <spdlog/spdlog.h>
#include <array>
#include <cstdio>
#include <memory>
#include <fstream>
#include <filesystem>
#include <cstring>

namespace jack::speech {

TTS::TTS()
    : piper_binary_("piper")
    , model_path_("") {
}

TTS::TTS(const std::string& piper_binary)
    : piper_binary_(piper_binary)
    , model_path_("") {
}

TTS::TTS(const std::string& piper_binary, const std::string& model_path)
    : piper_binary_(piper_binary)
    , model_path_(model_path) {
}

TTS::~TTS() {
}

void TTS::set_piper_binary(const std::string& path) {
    piper_binary_ = path;
}

void TTS::set_model_path(const std::string& path) {
    model_path_ = path;
}

std::string TTS::get_piper_binary() const {
    return piper_binary_;
}

std::string TTS::get_model_path() const {
    return model_path_;
}

bool TTS::invoke_piper(const std::string& text, const std::string& output_wav) {
    if (piper_binary_.empty()) {
        spdlog::error("Piper binary path not set");
        return false;
    }

    // Check if piper binary exists
    if (!std::filesystem::exists(piper_binary_)) {
        spdlog::error("Piper binary not found: {}", piper_binary_);
        return false;
    }

    // Build command
    // Piper usage: piper --model <model> --output_file <output> < input.txt
    // We'll use echo to pipe text
    std::string command;

    if (model_path_.empty()) {
        // No model specified - let Piper use default or fail
        command = "echo \"" + text + "\" | \"" + piper_binary_ + "\" --output_file \"" + output_wav + "\" 2>&1";
    } else {
        command = "echo \"" + text + "\" | \"" + piper_binary_ + "\" --model \"" + model_path_ +
                  "\" --output_file \"" + output_wav + "\" 2>&1";
    }

    spdlog::debug("Invoking Piper: {}", command);

    // Execute command
    std::array<char, 128> buffer;
    std::string result;
    std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(command.c_str(), "r"), pclose);

    if (!pipe) {
        spdlog::error("Failed to invoke Piper subprocess");
        return false;
    }

    // Capture output
    while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) {
        result += buffer.data();
    }

    int return_code = pclose(pipe.release());

    if (return_code != 0) {
        spdlog::error("Piper failed with code {}: {}", return_code, result);
        return false;
    }

    // Verify output file was created
    if (!std::filesystem::exists(output_wav)) {
        spdlog::error("Piper did not create output file: {}", output_wav);
        return false;
    }

    spdlog::debug("Piper synthesis successful: {}", output_wav);
    return true;
}

bool TTS::load_wav_to_buffer(const std::string& wav_path, std::vector<int16_t>& audio) {
    std::ifstream file(wav_path, std::ios::binary);
    if (!file) {
        spdlog::error("Cannot open WAV file: {}", wav_path);
        return false;
    }

    // Read WAV header
    char riff[4];
    file.read(riff, 4);
    if (std::strncmp(riff, "RIFF", 4) != 0) {
        spdlog::error("Not a valid WAV file: {}", wav_path);
        return false;
    }

    // Skip file size
    file.seekg(4, std::ios::cur);

    // Read WAVE marker
    char wave[4];
    file.read(wave, 4);
    if (std::strncmp(wave, "WAVE", 4) != 0) {
        spdlog::error("Not a valid WAV file (missing WAVE): {}", wav_path);
        return false;
    }

    // Find fmt chunk to get sample rate
    file.seekg(12); // Start of chunks
    char chunk_id[4];
    uint32_t chunk_size;
    bool found_fmt = false;

    while (file.read(chunk_id, 4)) {
        file.read(reinterpret_cast<char*>(&chunk_size), 4);

        if (std::strncmp(chunk_id, "fmt ", 4) == 0) {
            // Read format data
            uint16_t audio_format;
            uint16_t num_channels;
            uint32_t sample_rate;

            file.read(reinterpret_cast<char*>(&audio_format), 2);
            file.read(reinterpret_cast<char*>(&num_channels), 2);
            file.read(reinterpret_cast<char*>(&sample_rate), 4);

            // Store the sample rate
            sample_rate_ = sample_rate;
            found_fmt = true;

            spdlog::debug("WAV format: {}Hz, {} channels", sample_rate, num_channels);

            // Skip rest of fmt chunk (we've read 8 bytes so far: 2+2+4)
            file.seekg(chunk_size - 8, std::ios::cur);
        } else if (std::strncmp(chunk_id, "data", 4) == 0) {
            // Found data chunk
            if (!found_fmt) {
                spdlog::error("Found data chunk before fmt chunk in WAV");
                return false;
            }

            // Read audio samples
            size_t num_samples = chunk_size / sizeof(int16_t);
            audio.resize(num_samples);
            file.read(reinterpret_cast<char*>(audio.data()), chunk_size);

            if (!file) {
                spdlog::error("Failed to read WAV audio data: {}", wav_path);
                return false;
            }

            spdlog::debug("Loaded {} samples from WAV file: {}", num_samples, wav_path);
            return true;
        } else {
            // Skip unknown chunk
            file.seekg(chunk_size, std::ios::cur);
        }
    }

    spdlog::error("WAV file missing data chunk: {}", wav_path);
    return false;
}

bool TTS::synthesize_to_file(const std::string& text, const std::string& output_path) {
    return invoke_piper(text, output_path);
}

bool TTS::synthesize(const std::string& text, std::vector<int16_t>& audio) {
    // Generate temporary WAV file
    std::string temp_wav = "/tmp/jack_tts_" + std::to_string(std::time(nullptr)) + ".wav";

    // Synthesize to temp file
    if (!invoke_piper(text, temp_wav)) {
        return false;
    }

    // Load WAV into buffer
    bool success = load_wav_to_buffer(temp_wav, audio);

    // Clean up temp file
    std::filesystem::remove(temp_wav);

    return success;
}

} // namespace jack::speech
