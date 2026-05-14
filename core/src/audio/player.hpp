#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace jack::audio {

// Audio output device information
struct AudioDevice {
    int index;
    std::string name;
    int max_output_channels;
    double default_sample_rate;
};

// Audio player for PortAudio playback
// Supports queuing 16-bit mono PCM audio at specified sample rate
class Player {
public:
    // Construct player with specified sample rate (default: 16kHz)
    explicit Player(int sample_rate = 16000);
    ~Player();

    // Disable copy (manages audio stream resource)
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // Start the audio output stream
    bool start();

    // Stop the audio output stream
    void stop();

    // Check if player is currently playing/active
    bool is_playing() const;

    // Queue audio buffer for playback (16-bit mono PCM)
    // Returns false if player is not started or queue is full
    bool queue(const int16_t* samples, size_t num_samples);

    // Get number of samples currently queued
    size_t queue_size() const;

    // Check if queue is empty
    bool is_queue_empty() const;

    // Clear all queued audio and stop current playback
    void clear_queue();

    // Set playback volume (0.0 to 1.0, clamped)
    void set_volume(double volume);

    // Get current volume
    double get_volume() const;

    // Set output device by index
    // Returns false if device index is invalid
    bool set_device(int device_index);

    // Load and play a WAV file (queues the audio)
    // Returns false if file cannot be loaded or player not started
    bool play_wav_file(const std::string& filepath);

    // Get list of available output devices
    static std::vector<AudioDevice> get_output_devices();

    // Internal implementation details (public so callback can access)
    struct Impl;

private:
    int sample_rate_;
    int device_index_;
    double volume_;
    bool playing_;
    int actual_device_rate_; // Actual device sample rate (may differ from sample_rate_)

    // PortAudio stream handle (void* to avoid including portaudio.h here)
    void* stream_;

    Impl* impl_;

    // Helper to resample audio if needed
    std::vector<int16_t> resample(const int16_t* input, size_t input_samples,
                                   int from_rate, int to_rate);
};

} // namespace jack::audio
