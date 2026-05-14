#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include <functional>

namespace jack::audio {

// Audio input device information
struct AudioInputDevice {
    int index;
    std::string name;
    int max_input_channels;
    double default_sample_rate;
};

// Audio capture for microphone input
// Captures 16-bit mono PCM audio at specified sample rate
class Capture {
public:
    // Audio callback signature: (samples, num_samples)
    using AudioCallback = std::function<void(const int16_t*, size_t)>;

    // Construct capture with specified sample rate (default: 16kHz)
    explicit Capture(int sample_rate = 16000);
    ~Capture();

    // Disable copy (manages audio stream resource)
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    // Start audio capture stream
    bool start();

    // Stop audio capture stream
    void stop();

    // Check if currently capturing
    bool is_capturing() const;

    // Set callback for audio data
    // Callback is invoked from audio thread with captured samples
    void set_callback(AudioCallback callback);

    // Set input device by index
    // Returns false if device index is invalid or already capturing
    bool set_device(int device_index);

    // Get list of available input devices
    static std::vector<AudioInputDevice> get_input_devices();

    // Public for callback access
    AudioCallback callback_;

private:
    int sample_rate_;
    int device_index_;
    bool capturing_;

    // PortAudio stream handle (void* to avoid including portaudio.h here)
    void* stream_;

    // Internal implementation details
    struct Impl;
    Impl* impl_;
};

} // namespace jack::audio
