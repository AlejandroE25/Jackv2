#include "capture.hpp"
#include <portaudio.h>
#include <spdlog/spdlog.h>

namespace jack::audio {

// Internal implementation details
struct Capture::Impl {
    bool initialized = false;
};

// PortAudio callback function for input
static int pa_input_callback(const void* input_buffer,
                              void* /* output_buffer */,
                              unsigned long frames_per_buffer,
                              const PaStreamCallbackTimeInfo* /* time_info */,
                              PaStreamCallbackFlags /* status_flags */,
                              void* user_data) {
    Capture* capture = static_cast<Capture*>(user_data);
    const int16_t* in = static_cast<const int16_t*>(input_buffer);

    // Invoke callback if set
    if (capture->callback_ && in) {
        capture->callback_(in, frames_per_buffer);
    }

    return paContinue;
}

Capture::Capture(int sample_rate)
    : sample_rate_(sample_rate)
    , device_index_(-1)
    , capturing_(false)
    , stream_(nullptr)
    , impl_(new Impl()) {

    // Initialize PortAudio on first use
    if (!impl_->initialized) {
        PaError err = Pa_Initialize();
        if (err != paNoError) {
            spdlog::error("PortAudio initialization failed: {}", Pa_GetErrorText(err));
        } else {
            impl_->initialized = true;
            spdlog::debug("PortAudio initialized for capture");
        }
    }
}

Capture::~Capture() {
    stop();
    delete impl_;
}

bool Capture::start() {
    if (capturing_) {
        spdlog::warn("Capture already started");
        return false;
    }

    if (!impl_->initialized) {
        spdlog::error("PortAudio not initialized");
        return false;
    }

    // Use default input device if not set
    if (device_index_ < 0) {
        device_index_ = Pa_GetDefaultInputDevice();
    }

    if (device_index_ == paNoDevice) {
        spdlog::error("No default input device");
        return false;
    }

    const PaDeviceInfo* device_info = Pa_GetDeviceInfo(device_index_);
    if (!device_info) {
        spdlog::error("Failed to get device info for index {}", device_index_);
        return false;
    }

    // Setup input parameters
    PaStreamParameters input_params;
    input_params.device = device_index_;
    input_params.channelCount = 1; // Mono
    input_params.sampleFormat = paInt16;
    input_params.suggestedLatency = device_info->defaultLowInputLatency;
    input_params.hostApiSpecificStreamInfo = nullptr;

    // Open stream
    PaError err = Pa_OpenStream(
        reinterpret_cast<PaStream**>(&stream_),
        &input_params,
        nullptr, // No output
        sample_rate_,
        256, // Frames per buffer
        paClipOff,
        pa_input_callback,
        this
    );

    if (err != paNoError) {
        spdlog::error("Failed to open audio input stream: {}", Pa_GetErrorText(err));
        return false;
    }

    // Start stream
    err = Pa_StartStream(static_cast<PaStream*>(stream_));
    if (err != paNoError) {
        spdlog::error("Failed to start audio input stream: {}", Pa_GetErrorText(err));
        Pa_CloseStream(static_cast<PaStream*>(stream_));
        stream_ = nullptr;
        return false;
    }

    capturing_ = true;
    spdlog::info("Audio capture started: {}Hz, device {}", sample_rate_, device_index_);
    return true;
}

void Capture::stop() {
    if (!capturing_) {
        return;
    }

    if (stream_) {
        Pa_StopStream(static_cast<PaStream*>(stream_));
        Pa_CloseStream(static_cast<PaStream*>(stream_));
        stream_ = nullptr;
    }

    capturing_ = false;
    spdlog::info("Audio capture stopped");
}

bool Capture::is_capturing() const {
    return capturing_;
}

void Capture::set_callback(AudioCallback callback) {
    callback_ = callback;
}

bool Capture::set_device(int device_index) {
    if (capturing_) {
        spdlog::warn("Cannot change device while capturing");
        return false;
    }

    // Validate device index
    int device_count = Pa_GetDeviceCount();
    if (device_index < 0 || device_index >= device_count) {
        spdlog::error("Invalid device index: {}", device_index);
        return false;
    }

    const PaDeviceInfo* device_info = Pa_GetDeviceInfo(device_index);
    if (device_info == nullptr || device_info->maxInputChannels < 1) {
        spdlog::error("Device {} has no input channels", device_index);
        return false;
    }

    device_index_ = device_index;
    spdlog::info("Input device set to {}: {}", device_index, device_info->name);
    return true;
}

std::vector<AudioInputDevice> Capture::get_input_devices() {
    std::vector<AudioInputDevice> devices;

    // Ensure PortAudio is initialized
    static bool pa_initialized = false;
    if (!pa_initialized) {
        PaError err = Pa_Initialize();
        if (err != paNoError) {
            spdlog::error("PortAudio initialization failed: {}", Pa_GetErrorText(err));
            return devices;
        }
        pa_initialized = true;
    }

    int device_count = Pa_GetDeviceCount();
    if (device_count < 0) {
        spdlog::error("Failed to get device count: {}", Pa_GetErrorText(device_count));
        return devices;
    }

    for (int i = 0; i < device_count; ++i) {
        const PaDeviceInfo* info = Pa_GetDeviceInfo(i);
        if (info && info->maxInputChannels > 0) {
            AudioInputDevice device;
            device.index = i;
            device.name = info->name;
            device.max_input_channels = info->maxInputChannels;
            device.default_sample_rate = info->defaultSampleRate;
            devices.push_back(device);
        }
    }

    spdlog::debug("Found {} input devices", devices.size());
    return devices;
}

} // namespace jack::audio
