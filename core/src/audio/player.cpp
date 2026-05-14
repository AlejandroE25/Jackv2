#include "player.hpp"
#include <portaudio.h>
#include <spdlog/spdlog.h>
#include <queue>
#include <mutex>
#include <algorithm>
#include <fstream>
#include <cstring>

namespace jack::audio {

// Internal implementation details
struct Player::Impl {
    std::queue<std::vector<int16_t>> audio_queue;
    std::vector<int16_t> current_buffer;
    size_t current_position = 0;
    std::mutex queue_mutex;
    bool initialized = false;

    size_t total_queued_samples() const {
        size_t total = 0;
        std::queue<std::vector<int16_t>> temp_queue = audio_queue;
        while (!temp_queue.empty()) {
            total += temp_queue.front().size();
            temp_queue.pop();
        }
        if (current_position < current_buffer.size()) {
            total += (current_buffer.size() - current_position);
        }
        return total;
    }
};

// PortAudio callback function
static int pa_callback(const void* /* input_buffer */,
                       void* output_buffer,
                       unsigned long frames_per_buffer,
                       const PaStreamCallbackTimeInfo* /* time_info */,
                       PaStreamCallbackFlags /* status_flags */,
                       void* user_data) {
    Player::Impl* impl = static_cast<Player::Impl*>(user_data);
    int16_t* out = static_cast<int16_t*>(output_buffer);
    std::lock_guard<std::mutex> lock(impl->queue_mutex);

    unsigned long frames_to_write = frames_per_buffer;
    unsigned long frames_written = 0;

    while (frames_written < frames_to_write) {
        // If current buffer is exhausted, get next from queue
        if (impl->current_position >= impl->current_buffer.size()) {
            if (impl->audio_queue.empty()) {
                // No more audio, fill rest with silence
                std::memset(out + frames_written, 0,
                           (frames_to_write - frames_written) * sizeof(int16_t));
                return paContinue;
            }

            impl->current_buffer = std::move(impl->audio_queue.front());
            impl->audio_queue.pop();
            impl->current_position = 0;
        }

        // Copy samples from current buffer
        size_t samples_available = impl->current_buffer.size() - impl->current_position;
        size_t samples_needed = frames_to_write - frames_written;
        size_t samples_to_copy = std::min(samples_available, samples_needed);

        std::memcpy(out + frames_written,
                   impl->current_buffer.data() + impl->current_position,
                   samples_to_copy * sizeof(int16_t));

        impl->current_position += samples_to_copy;
        frames_written += samples_to_copy;
    }

    return paContinue;
}

Player::Player(int sample_rate)
    : sample_rate_(sample_rate)
    , device_index_(-1)
    , volume_(1.0)
    , playing_(false)
    , actual_device_rate_(sample_rate)
    , stream_(nullptr)
    , impl_(new Impl()) {

    // Initialize PortAudio on first use
    if (!impl_->initialized) {
        PaError err = Pa_Initialize();
        if (err != paNoError) {
            spdlog::error("PortAudio initialization failed: {}", Pa_GetErrorText(err));
        } else {
            impl_->initialized = true;
            spdlog::debug("PortAudio initialized");
        }
    }
}

Player::~Player() {
    stop();
    delete impl_;
}

bool Player::start() {
    if (playing_) {
        spdlog::warn("Player already started");
        return false;
    }

    if (!impl_->initialized) {
        spdlog::error("PortAudio not initialized");
        return false;
    }

    // Use default output device if not set
    if (device_index_ < 0) {
        device_index_ = Pa_GetDefaultOutputDevice();
    }

    if (device_index_ == paNoDevice) {
        spdlog::error("No default output device");
        return false;
    }

    const PaDeviceInfo* device_info = Pa_GetDeviceInfo(device_index_);

    // Use device's native sample rate for best compatibility
    actual_device_rate_ = (int)device_info->defaultSampleRate;

    if (actual_device_rate_ != sample_rate_) {
        spdlog::info("Resampling {}Hz → {}Hz for device compatibility",
                     sample_rate_, actual_device_rate_);
    }

    // Setup output parameters - use device's native rate
    PaStreamParameters output_params;
    output_params.device = device_index_;
    output_params.channelCount = 1; // Mono
    output_params.sampleFormat = paInt16;
    output_params.suggestedLatency = device_info->defaultLowOutputLatency;
    output_params.hostApiSpecificStreamInfo = nullptr;

    // Open stream at device's native rate
    PaError err = Pa_OpenStream(
        reinterpret_cast<PaStream**>(&stream_),
        nullptr, // No input
        &output_params,
        actual_device_rate_,
        256, // Frames per buffer
        paClipOff,
        pa_callback,
        impl_
    );

    if (err != paNoError) {
        spdlog::error("Failed to open audio stream: {}", Pa_GetErrorText(err));
        return false;
    }

    // Start stream
    err = Pa_StartStream(static_cast<PaStream*>(stream_));
    if (err != paNoError) {
        spdlog::error("Failed to start audio stream: {}", Pa_GetErrorText(err));
        Pa_CloseStream(static_cast<PaStream*>(stream_));
        stream_ = nullptr;
        return false;
    }

    playing_ = true;
    spdlog::info("Audio player started: input={}Hz, output={}Hz, device {}",
                 sample_rate_, actual_device_rate_, device_index_);
    return true;
}

void Player::stop() {
    if (!playing_) {
        return;
    }

    if (stream_) {
        Pa_StopStream(static_cast<PaStream*>(stream_));
        Pa_CloseStream(static_cast<PaStream*>(stream_));
        stream_ = nullptr;
    }

    playing_ = false;
    spdlog::info("Audio player stopped");
}

bool Player::is_playing() const {
    return playing_;
}

std::vector<int16_t> Player::resample(const int16_t* input, size_t input_samples,
                                       int from_rate, int to_rate) {
    if (from_rate == to_rate) {
        // No resampling needed
        return std::vector<int16_t>(input, input + input_samples);
    }

    // Linear interpolation resampling
    double ratio = static_cast<double>(to_rate) / from_rate;
    size_t output_samples = static_cast<size_t>(input_samples * ratio);
    std::vector<int16_t> output(output_samples);

    for (size_t i = 0; i < output_samples; ++i) {
        double src_pos = i / ratio;
        size_t src_index = static_cast<size_t>(src_pos);
        double frac = src_pos - src_index;

        if (src_index + 1 < input_samples) {
            // Linear interpolation between two samples
            double val = input[src_index] * (1.0 - frac) + input[src_index + 1] * frac;
            output[i] = static_cast<int16_t>(val);
        } else {
            output[i] = input[src_index];
        }
    }

    return output;
}

bool Player::queue(const int16_t* samples, size_t num_samples) {
    if (!playing_) {
        return false;
    }

    if (samples == nullptr || num_samples == 0) {
        return true; // Accept empty buffer as no-op
    }

    // Resample if needed
    std::vector<int16_t> resampled = resample(samples, num_samples, sample_rate_, actual_device_rate_);

    std::lock_guard<std::mutex> lock(impl_->queue_mutex);

    // Apply volume scaling to resampled audio
    std::vector<int16_t> buffer(resampled.size());
    for (size_t i = 0; i < resampled.size(); ++i) {
        double scaled = resampled[i] * volume_;
        // Clamp to int16 range
        if (scaled > 32767.0) scaled = 32767.0;
        if (scaled < -32768.0) scaled = -32768.0;
        buffer[i] = static_cast<int16_t>(scaled);
    }

    impl_->audio_queue.push(std::move(buffer));
    spdlog::debug("Queued {} samples (resampled to {}), queue size now: {}",
                  num_samples, resampled.size(), impl_->audio_queue.size());

    return true;
}

size_t Player::queue_size() const {
    std::lock_guard<std::mutex> lock(impl_->queue_mutex);
    return impl_->total_queued_samples();
}

bool Player::is_queue_empty() const {
    std::lock_guard<std::mutex> lock(impl_->queue_mutex);
    return impl_->audio_queue.empty() &&
           impl_->current_position >= impl_->current_buffer.size();
}

void Player::clear_queue() {
    std::lock_guard<std::mutex> lock(impl_->queue_mutex);

    // Clear queue
    while (!impl_->audio_queue.empty()) {
        impl_->audio_queue.pop();
    }

    // Clear current buffer
    impl_->current_buffer.clear();
    impl_->current_position = 0;

    spdlog::debug("Audio queue cleared");
}

void Player::set_volume(double volume) {
    // Clamp to valid range
    if (volume < 0.0) volume = 0.0;
    if (volume > 1.0) volume = 1.0;

    volume_ = volume;
    spdlog::debug("Volume set to {:.2f}", volume_);
}

double Player::get_volume() const {
    return volume_;
}

bool Player::set_device(int device_index) {
    if (playing_) {
        spdlog::warn("Cannot change device while playing");
        return false;
    }

    // Validate device index
    int device_count = Pa_GetDeviceCount();
    if (device_index < 0 || device_index >= device_count) {
        spdlog::error("Invalid device index: {}", device_index);
        return false;
    }

    const PaDeviceInfo* device_info = Pa_GetDeviceInfo(device_index);
    if (device_info == nullptr || device_info->maxOutputChannels < 1) {
        spdlog::error("Device {} has no output channels", device_index);
        return false;
    }

    device_index_ = device_index;
    spdlog::info("Output device set to {}: {}", device_index, device_info->name);
    return true;
}

bool Player::play_wav_file(const std::string& filepath) {
    if (!playing_) {
        spdlog::error("Player not started, cannot play WAV file");
        return false;
    }

    std::ifstream file(filepath, std::ios::binary);
    if (!file) {
        spdlog::error("Cannot open WAV file: {}", filepath);
        return false;
    }

    // Read WAV header
    char riff[4];
    file.read(riff, 4);
    if (std::strncmp(riff, "RIFF", 4) != 0) {
        spdlog::error("Not a valid WAV file (missing RIFF): {}", filepath);
        return false;
    }

    file.seekg(8);
    char wave[4];
    file.read(wave, 4);
    if (std::strncmp(wave, "WAVE", 4) != 0) {
        spdlog::error("Not a valid WAV file (missing WAVE): {}", filepath);
        return false;
    }

    // Find fmt chunk
    file.seekg(12);
    char fmt[4];
    file.read(fmt, 4);
    if (std::strncmp(fmt, "fmt ", 4) != 0) {
        spdlog::error("WAV file missing fmt chunk: {}", filepath);
        return false;
    }

    uint32_t fmt_size;
    file.read(reinterpret_cast<char*>(&fmt_size), 4);

    uint16_t audio_format, num_channels, bits_per_sample;
    uint32_t sample_rate;

    file.read(reinterpret_cast<char*>(&audio_format), 2);
    file.read(reinterpret_cast<char*>(&num_channels), 2);
    file.read(reinterpret_cast<char*>(&sample_rate), 4);
    file.seekg(6, std::ios::cur); // Skip byte rate and block align
    file.read(reinterpret_cast<char*>(&bits_per_sample), 2);

    // Validate format
    if (audio_format != 1) { // PCM
        spdlog::error("WAV file is not PCM format: {}", filepath);
        return false;
    }

    if (num_channels != 1) {
        spdlog::error("WAV file is not mono: {}", filepath);
        return false;
    }

    if (bits_per_sample != 16) {
        spdlog::error("WAV file is not 16-bit: {}", filepath);
        return false;
    }

    // Find data chunk
    file.seekg(12 + 8 + fmt_size);
    char data[4];
    file.read(data, 4);
    if (std::strncmp(data, "data", 4) != 0) {
        spdlog::error("WAV file missing data chunk: {}", filepath);
        return false;
    }

    uint32_t data_size;
    file.read(reinterpret_cast<char*>(&data_size), 4);

    // Read audio data
    size_t num_samples = data_size / sizeof(int16_t);
    std::vector<int16_t> samples(num_samples);
    file.read(reinterpret_cast<char*>(samples.data()), data_size);

    if (!file) {
        spdlog::error("Failed to read WAV data: {}", filepath);
        return false;
    }

    // Queue the audio
    bool queued = queue(samples.data(), num_samples);
    if (queued) {
        spdlog::info("Loaded WAV file: {} ({} samples, {}Hz)",
                     filepath, num_samples, sample_rate);
    }

    return queued;
}

std::vector<AudioDevice> Player::get_output_devices() {
    std::vector<AudioDevice> devices;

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
        if (info && info->maxOutputChannels > 0) {
            AudioDevice device;
            device.index = i;
            device.name = info->name;
            device.max_output_channels = info->maxOutputChannels;
            device.default_sample_rate = info->defaultSampleRate;
            devices.push_back(device);
        }
    }

    spdlog::debug("Found {} output devices", devices.size());
    return devices;
}

} // namespace jack::audio
