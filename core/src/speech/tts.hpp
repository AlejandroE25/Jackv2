#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace jack::speech {

// Text-to-Speech engine using Piper subprocess
// Generates 16-bit mono PCM audio at 16kHz
class TTS {
public:
    // Construct with default paths (looks for piper in PATH)
    TTS();

    // Construct with custom Piper binary path
    explicit TTS(const std::string& piper_binary);

    // Construct with custom binary and model paths
    TTS(const std::string& piper_binary, const std::string& model_path);

    ~TTS();

    // Disable copy (manages subprocess resources)
    TTS(const TTS&) = delete;
    TTS& operator=(const TTS&) = delete;

    // Set Piper binary path
    void set_piper_binary(const std::string& path);

    // Set model path (.onnx file)
    void set_model_path(const std::string& path);

    // Get configured binary path
    std::string get_piper_binary() const;

    // Get configured model path
    std::string get_model_path() const;

    // Synthesize text to WAV file
    // Returns false on error
    bool synthesize_to_file(const std::string& text, const std::string& output_path);

    // Synthesize text to audio buffer (16-bit mono PCM)
    // Returns false on error, audio buffer is filled on success
    bool synthesize(const std::string& text, std::vector<int16_t>& audio);

    // Get output sample rate (detected from generated WAV)
    int get_sample_rate() const { return sample_rate_; }

    // Get output channels (always 1 for mono)
    int get_channels() const { return 1; }

    // Get output bits per sample (always 16)
    int get_bits_per_sample() const { return 16; }

private:
    std::string piper_binary_;
    std::string model_path_;
    int sample_rate_ = 22050; // Default for Piper, updated when WAV is loaded

    // Internal helper to invoke Piper subprocess
    bool invoke_piper(const std::string& text, const std::string& output_wav);

    // Internal helper to load WAV file into buffer
    bool load_wav_to_buffer(const std::string& wav_path, std::vector<int16_t>& audio);
};

} // namespace jack::speech
