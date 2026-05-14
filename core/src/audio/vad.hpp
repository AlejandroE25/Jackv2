#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace jack::audio {

// VAD sensitivity levels
enum class VADSensitivity {
    Low,    // Less sensitive - requires stronger signal to detect speech
    Medium, // Balanced
    High    // More sensitive - detects weaker signals as speech
};

// VAD result states
enum class VADResult {
    Silence,        // No speech detected
    SpeechStart,    // Speech just started
    SpeechContinue, // Speech ongoing
    SpeechEnd       // Speech just ended
};

// Voice Activity Detection
// Energy-based VAD for detecting speech vs silence
// Buffers utterances from start to end of speech
class VAD {
public:
    // Construct with sensitivity level
    explicit VAD(VADSensitivity sensitivity = VADSensitivity::Medium);
    ~VAD();

    // Disable copy
    VAD(const VAD&) = delete;
    VAD& operator=(const VAD&) = delete;

    // Process audio buffer and return VAD state
    // Returns current VAD state after processing this chunk
    VADResult process(const int16_t* samples, size_t num_samples);

    // Check if speech is currently active
    bool is_speech_active() const;

    // Get buffered utterance (from speech start to current position)
    // Returns complete utterance when speech ends
    // Note: Calling this clears the buffer
    std::vector<int16_t> get_utterance();

    // Reset VAD state and clear buffers
    void reset();

private:
    VADSensitivity sensitivity_;
    bool speech_active_;

    // Energy threshold based on sensitivity
    double energy_threshold_;

    // Silence counter for speech end detection
    int silence_frames_;
    int silence_threshold_; // How many silent frames before declaring end

    // Utterance buffer
    std::vector<int16_t> utterance_buffer_;

    // Calculate energy of audio frame
    double calculate_energy(const int16_t* samples, size_t num_samples);
};

} // namespace jack::audio
