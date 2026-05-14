#include "vad.hpp"
#include <spdlog/spdlog.h>
#include <cmath>
#include <algorithm>

namespace jack::audio {

VAD::VAD(VADSensitivity sensitivity)
    : sensitivity_(sensitivity)
    , speech_active_(false)
    , silence_frames_(0)
    , silence_threshold_(100) { // 100 frames (~1.6 seconds at 16kHz, 256 samples/frame) before ending speech

    // Set energy threshold based on sensitivity
    switch (sensitivity) {
        case VADSensitivity::Low:
            energy_threshold_ = 5000000.0; // Higher threshold = less sensitive
            break;
        case VADSensitivity::Medium:
            energy_threshold_ = 1000000.0;
            break;
        case VADSensitivity::High:
            energy_threshold_ = 200000.0; // Lower threshold = more sensitive
            break;
    }

    spdlog::debug("VAD initialized with sensitivity {}",
                  static_cast<int>(sensitivity));
}

VAD::~VAD() {
}

double VAD::calculate_energy(const int16_t* samples, size_t num_samples) {
    if (!samples || num_samples == 0) {
        return 0.0;
    }

    double sum = 0.0;
    for (size_t i = 0; i < num_samples; ++i) {
        double sample = static_cast<double>(samples[i]);
        sum += sample * sample;
    }

    return sum / num_samples; // Average energy
}

VADResult VAD::process(const int16_t* samples, size_t num_samples) {
    if (!samples || num_samples == 0) {
        return VADResult::Silence;
    }

    // Calculate energy of this frame
    double energy = calculate_energy(samples, num_samples);
    bool is_speech = energy > energy_threshold_;

    VADResult result;

    if (is_speech) {
        // Speech detected in this frame
        silence_frames_ = 0;

        if (!speech_active_) {
            // Transition: Silence -> Speech
            speech_active_ = true;
            result = VADResult::SpeechStart;
            spdlog::debug("VAD: Speech started (energy: {:.0f})", energy);
        } else {
            // Already in speech
            result = VADResult::SpeechContinue;
        }

        // Buffer this audio
        utterance_buffer_.insert(utterance_buffer_.end(), samples, samples + num_samples);

    } else {
        // Silence detected in this frame

        if (speech_active_) {
            // We're in speech mode but detected silence
            silence_frames_++;

            // Still buffer during silence (allows for pauses in speech)
            utterance_buffer_.insert(utterance_buffer_.end(), samples, samples + num_samples);

            if (silence_frames_ >= silence_threshold_) {
                // Enough silence - end speech
                speech_active_ = false;
                silence_frames_ = 0;
                result = VADResult::SpeechEnd;
                spdlog::debug("VAD: Speech ended (buffered {} samples)",
                             utterance_buffer_.size());
            } else {
                // Still in speech, just a brief pause
                result = VADResult::SpeechContinue;
            }
        } else {
            // Already in silence
            result = VADResult::Silence;
        }
    }

    return result;
}

bool VAD::is_speech_active() const {
    return speech_active_;
}

std::vector<int16_t> VAD::get_utterance() {
    std::vector<int16_t> result = std::move(utterance_buffer_);
    utterance_buffer_.clear();
    return result;
}

void VAD::reset() {
    speech_active_ = false;
    silence_frames_ = 0;
    utterance_buffer_.clear();
    spdlog::debug("VAD reset");
}

} // namespace jack::audio
