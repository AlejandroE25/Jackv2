#include <catch2/catch_test_macros.hpp>
#include "audio/vad.hpp"
#include <vector>
#include <cmath>

using namespace jack::audio;

// Helper to generate silence (all zeros)
std::vector<int16_t> generate_silence(size_t num_samples) {
    return std::vector<int16_t>(num_samples, 0);
}

// Helper to generate noise/speech (random or sine wave)
std::vector<int16_t> generate_speech(size_t num_samples, int16_t amplitude = 5000) {
    std::vector<int16_t> samples(num_samples);
    for (size_t i = 0; i < num_samples; ++i) {
        // Simple sine wave to simulate speech energy
        double t = static_cast<double>(i) / 16000.0; // Assume 16kHz
        samples[i] = static_cast<int16_t>(amplitude * std::sin(2.0 * M_PI * 440.0 * t));
    }
    return samples;
}

TEST_CASE("VAD initializes with default settings", "[vad]") {
    VAD vad;

    REQUIRE_FALSE(vad.is_speech_active());
}

TEST_CASE("VAD initializes with custom sensitivity", "[vad]") {
    SECTION("Low sensitivity") {
        VAD vad(VADSensitivity::Low);
        REQUIRE_FALSE(vad.is_speech_active());
    }

    SECTION("Medium sensitivity") {
        VAD vad(VADSensitivity::Medium);
        REQUIRE_FALSE(vad.is_speech_active());
    }

    SECTION("High sensitivity") {
        VAD vad(VADSensitivity::High);
        REQUIRE_FALSE(vad.is_speech_active());
    }
}

TEST_CASE("VAD detects speech start", "[vad]") {
    VAD vad(VADSensitivity::Medium);

    // Feed silence first
    auto silence = generate_silence(1600); // 100ms at 16kHz
    VADResult result = vad.process(silence.data(), silence.size());

    REQUIRE(result == VADResult::Silence);
    REQUIRE_FALSE(vad.is_speech_active());

    // Feed speech
    auto speech = generate_speech(1600); // 100ms at 16kHz
    result = vad.process(speech.data(), speech.size());

    REQUIRE(result == VADResult::SpeechStart);
    REQUIRE(vad.is_speech_active());
}

TEST_CASE("VAD detects speech continuation", "[vad]") {
    VAD vad(VADSensitivity::Medium);

    // Start speech
    auto speech1 = generate_speech(1600);
    vad.process(speech1.data(), speech1.size());

    REQUIRE(vad.is_speech_active());

    // Continue speech
    auto speech2 = generate_speech(1600);
    VADResult result = vad.process(speech2.data(), speech2.size());

    REQUIRE(result == VADResult::SpeechContinue);
    REQUIRE(vad.is_speech_active());
}

TEST_CASE("VAD detects speech end", "[vad]") {
    VAD vad(VADSensitivity::Medium);

    // Start speech
    auto speech = generate_speech(1600);
    vad.process(speech.data(), speech.size());

    REQUIRE(vad.is_speech_active());

    // Feed silence - should detect end after timeout
    auto silence = generate_silence(1600);

    // May need multiple silence frames to trigger end
    VADResult result = VADResult::SpeechContinue;
    for (int i = 0; i < 10 && result != VADResult::SpeechEnd; ++i) {
        result = vad.process(silence.data(), silence.size());
    }

    REQUIRE(result == VADResult::SpeechEnd);
    REQUIRE_FALSE(vad.is_speech_active());
}

TEST_CASE("VAD buffers speech data", "[vad]") {
    VAD vad(VADSensitivity::Medium);

    // Start speech
    auto speech1 = generate_speech(1600);
    vad.process(speech1.data(), speech1.size());

    // Continue speech
    auto speech2 = generate_speech(1600);
    vad.process(speech2.data(), speech2.size());

    // Get buffered audio
    std::vector<int16_t> utterance = vad.get_utterance();

    // Should have buffered both chunks
    REQUIRE(utterance.size() >= 3200); // At least both chunks
}

TEST_CASE("VAD clears buffer after utterance retrieved", "[vad]") {
    VAD vad(VADSensitivity::Medium);

    // Process speech and end
    auto speech = generate_speech(1600);
    vad.process(speech.data(), speech.size());

    auto silence = generate_silence(1600);
    for (int i = 0; i < 10; ++i) {
        vad.process(silence.data(), silence.size());
    }

    // Get utterance
    auto utterance1 = vad.get_utterance();
    REQUIRE(utterance1.size() > 0);

    // Get again - should be empty or much smaller
    auto utterance2 = vad.get_utterance();
    REQUIRE(utterance2.size() < utterance1.size());
}

TEST_CASE("VAD resets state", "[vad]") {
    VAD vad(VADSensitivity::Medium);

    // Activate speech
    auto speech = generate_speech(1600);
    vad.process(speech.data(), speech.size());

    REQUIRE(vad.is_speech_active());

    // Reset
    vad.reset();

    REQUIRE_FALSE(vad.is_speech_active());

    // Utterance buffer should be cleared
    auto utterance = vad.get_utterance();
    REQUIRE(utterance.size() == 0);
}

TEST_CASE("VAD sensitivity affects detection", "[vad]") {
    // Generate weak speech signal
    auto weak_speech = generate_speech(1600, 1000); // Low amplitude

    SECTION("High sensitivity detects weak speech") {
        VAD vad(VADSensitivity::High);
        VADResult result = vad.process(weak_speech.data(), weak_speech.size());

        // High sensitivity should detect even weak speech
        REQUIRE((result == VADResult::SpeechStart || result == VADResult::SpeechContinue));
    }

    SECTION("Low sensitivity may miss weak speech") {
        VAD vad(VADSensitivity::Low);
        VADResult result = vad.process(weak_speech.data(), weak_speech.size());

        // Low sensitivity might not detect weak speech
        // (This test documents behavior - might be Silence or Speech depending on threshold)
        REQUIRE((result == VADResult::Silence || result == VADResult::SpeechStart));
    }
}

TEST_CASE("VAD handles empty input", "[vad]") {
    VAD vad;

    VADResult result = vad.process(nullptr, 0);

    REQUIRE(result == VADResult::Silence);
    REQUIRE_FALSE(vad.is_speech_active());
}

TEST_CASE("VAD handles multiple utterances", "[vad]") {
    VAD vad(VADSensitivity::Medium);

    // First utterance
    auto speech1 = generate_speech(1600);
    vad.process(speech1.data(), speech1.size());

    auto silence = generate_silence(1600);
    for (int i = 0; i < 10; ++i) {
        vad.process(silence.data(), silence.size());
    }

    auto utterance1 = vad.get_utterance();
    REQUIRE(utterance1.size() > 0);

    // Second utterance
    auto speech2 = generate_speech(1600);
    VADResult result = vad.process(speech2.data(), speech2.size());

    REQUIRE(result == VADResult::SpeechStart); // New utterance
    REQUIRE(vad.is_speech_active());
}

TEST_CASE("VAD does not buffer during silence", "[vad]") {
    VAD vad(VADSensitivity::Medium);

    // Process only silence
    auto silence = generate_silence(16000); // 1 second
    for (size_t i = 0; i < 10; ++i) {
        vad.process(silence.data() + i * 1600, 1600);
    }

    // Should not have buffered anything
    auto utterance = vad.get_utterance();
    REQUIRE(utterance.size() == 0);
}

TEST_CASE("VAD speech end timeout is configurable", "[vad]") {
    // This tests that VAD doesn't end speech too quickly
    VAD vad(VADSensitivity::Medium);

    // Start speech
    auto speech = generate_speech(1600);
    vad.process(speech.data(), speech.size());

    // Brief pause (one frame of silence)
    auto silence = generate_silence(1600);
    VADResult result = vad.process(silence.data(), silence.size());

    // Should still be in speech (not ended yet)
    // Allows for natural pauses in speech
    REQUIRE(result != VADResult::SpeechEnd);
    REQUIRE(vad.is_speech_active());
}
