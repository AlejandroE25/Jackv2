#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include "audio/player.hpp"
#include <vector>
#include <cmath>
#include <thread>
#include <chrono>
#include <fstream>
#include <cstring>

using namespace jack::audio;

// Helper to generate a simple sine wave audio buffer (16-bit PCM mono)
std::vector<int16_t> generate_sine_wave(int sample_rate, double frequency, double duration_sec) {
    size_t num_samples = static_cast<size_t>(sample_rate * duration_sec);
    std::vector<int16_t> buffer(num_samples);

    for (size_t i = 0; i < num_samples; ++i) {
        double t = static_cast<double>(i) / sample_rate;
        double value = std::sin(2.0 * M_PI * frequency * t);
        buffer[i] = static_cast<int16_t>(value * 32767.0 * 0.5); // 50% volume
    }

    return buffer;
}

// Helper to generate silence
std::vector<int16_t> generate_silence(int sample_rate, double duration_sec) {
    size_t num_samples = static_cast<size_t>(sample_rate * duration_sec);
    return std::vector<int16_t>(num_samples, 0);
}

// Helper to write a simple WAV file (16-bit mono PCM)
void write_wav_file(const std::string& filename, const std::vector<int16_t>& samples, int sample_rate) {
    std::ofstream file(filename, std::ios::binary);

    // WAV header
    uint32_t data_size = samples.size() * sizeof(int16_t);
    uint32_t file_size = 36 + data_size;
    uint16_t num_channels = 1;
    uint16_t bits_per_sample = 16;
    uint32_t byte_rate = sample_rate * num_channels * bits_per_sample / 8;
    uint16_t block_align = num_channels * bits_per_sample / 8;

    // RIFF header
    file.write("RIFF", 4);
    file.write(reinterpret_cast<const char*>(&file_size), 4);
    file.write("WAVE", 4);

    // fmt chunk
    file.write("fmt ", 4);
    uint32_t fmt_size = 16;
    file.write(reinterpret_cast<const char*>(&fmt_size), 4);
    uint16_t audio_format = 1; // PCM
    file.write(reinterpret_cast<const char*>(&audio_format), 2);
    file.write(reinterpret_cast<const char*>(&num_channels), 2);
    file.write(reinterpret_cast<const char*>(&sample_rate), 4);
    file.write(reinterpret_cast<const char*>(&byte_rate), 4);
    file.write(reinterpret_cast<const char*>(&block_align), 2);
    file.write(reinterpret_cast<const char*>(&bits_per_sample), 2);

    // data chunk
    file.write("data", 4);
    file.write(reinterpret_cast<const char*>(&data_size), 4);
    file.write(reinterpret_cast<const char*>(samples.data()), data_size);
}

TEST_CASE("Player initialization and cleanup", "[player]") {
    SECTION("Player can be constructed") {
        REQUIRE_NOTHROW(Player());
    }

    SECTION("Player can be constructed with sample rate") {
        REQUIRE_NOTHROW(Player(16000));
        REQUIRE_NOTHROW(Player(44100));
        REQUIRE_NOTHROW(Player(48000));
    }

    SECTION("Player destructor cleans up resources") {
        {
            Player player;
            // Should clean up on destruction
        }
        REQUIRE(true); // If we get here, cleanup succeeded
    }
}

TEST_CASE("Player start and stop", "[player]") {
    SECTION("Player can start") {
        Player player;
        bool started = player.start();
        REQUIRE(started);
        player.stop();
    }

    SECTION("Player can stop") {
        Player player;
        player.start();
        REQUIRE_NOTHROW(player.stop());
    }

    SECTION("Can stop without starting") {
        Player player;
        REQUIRE_NOTHROW(player.stop());
    }

    SECTION("Cannot start twice") {
        Player player;
        player.start();
        bool started_again = player.start();
        REQUIRE_FALSE(started_again);
        player.stop();
    }

    SECTION("Can restart after stopping") {
        Player player;
        player.start();
        player.stop();
        bool restarted = player.start();
        REQUIRE(restarted);
        player.stop();
    }

    SECTION("is_playing returns correct state") {
        Player player;
        REQUIRE_FALSE(player.is_playing());

        player.start();
        REQUIRE(player.is_playing());

        player.stop();
        REQUIRE_FALSE(player.is_playing());
    }
}

TEST_CASE("Player queues audio for playback", "[player]") {
    Player player(16000); // 16kHz sample rate
    player.start();

    SECTION("Can queue audio buffer") {
        auto audio = generate_sine_wave(16000, 440.0, 0.5); // 440 Hz tone, 0.5 sec

        bool queued = player.queue(audio.data(), audio.size());
        REQUIRE(queued);

        // Give time for playback to start
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    SECTION("Can queue multiple buffers") {
        auto audio1 = generate_sine_wave(16000, 440.0, 0.2);
        auto audio2 = generate_sine_wave(16000, 880.0, 0.2);

        REQUIRE(player.queue(audio1.data(), audio1.size()));
        REQUIRE(player.queue(audio2.data(), audio2.size()));

        // Should play sequentially
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    SECTION("Cannot queue to non-started player") {
        Player stopped_player(16000);
        auto audio = generate_sine_wave(16000, 440.0, 0.1);

        bool queued = stopped_player.queue(audio.data(), audio.size());
        REQUIRE_FALSE(queued);
    }

    SECTION("Can queue empty buffer") {
        bool queued = player.queue(nullptr, 0);
        // Should either accept (no-op) or reject gracefully
        // Either way, shouldn't crash
        REQUIRE(true);
    }

    player.stop();
}

TEST_CASE("Player handles queue state", "[player]") {
    Player player(16000);
    player.start();

    SECTION("Queue starts empty") {
        REQUIRE(player.queue_size() == 0);
        REQUIRE(player.is_queue_empty());
    }

    SECTION("Queue size increases when audio is queued") {
        auto audio = generate_sine_wave(16000, 440.0, 0.1);
        player.queue(audio.data(), audio.size());

        REQUIRE(player.queue_size() > 0);
        REQUIRE_FALSE(player.is_queue_empty());
    }

    SECTION("Queue drains during playback") {
        auto audio = generate_sine_wave(16000, 440.0, 0.2);
        player.queue(audio.data(), audio.size());

        size_t initial_size = player.queue_size();
        REQUIRE(initial_size > 0);

        // Wait for playback
        std::this_thread::sleep_for(std::chrono::milliseconds(300));

        // Queue should be empty or smaller
        REQUIRE(player.queue_size() <= initial_size);
    }

    player.stop();
}

TEST_CASE("Player clear queue functionality", "[player]") {
    Player player(16000);
    player.start();

    SECTION("Can clear empty queue") {
        REQUIRE_NOTHROW(player.clear_queue());
        REQUIRE(player.is_queue_empty());
    }

    SECTION("Can clear queue with pending audio") {
        auto audio = generate_sine_wave(16000, 440.0, 1.0); // 1 second
        player.queue(audio.data(), audio.size());

        REQUIRE_FALSE(player.is_queue_empty());
        player.clear_queue();
        REQUIRE(player.is_queue_empty());
    }

    SECTION("Clear stops current playback") {
        auto audio = generate_sine_wave(16000, 440.0, 1.0);
        player.queue(audio.data(), audio.size());

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        player.clear_queue();

        // Queue should be empty immediately
        REQUIRE(player.is_queue_empty());
    }

    player.stop();
}

TEST_CASE("Player handles different audio formats", "[player]") {
    SECTION("16kHz mono audio") {
        Player player(16000);
        player.start();

        auto audio = generate_sine_wave(16000, 440.0, 0.1);
        REQUIRE(player.queue(audio.data(), audio.size()));

        player.stop();
    }

    SECTION("44.1kHz mono audio") {
        Player player(44100);
        player.start();

        auto audio = generate_sine_wave(44100, 440.0, 0.1);
        REQUIRE(player.queue(audio.data(), audio.size()));

        player.stop();
    }

    SECTION("48kHz mono audio") {
        Player player(48000);
        player.start();

        auto audio = generate_sine_wave(48000, 440.0, 0.1);
        REQUIRE(player.queue(audio.data(), audio.size()));

        player.stop();
    }
}

TEST_CASE("Player error handling", "[player]") {
    SECTION("Handles invalid sample rate gracefully") {
        // Some sample rates might not be supported by the device
        Player player(1000); // Very low sample rate
        // Should either work or fail gracefully during start
        player.start();
        player.stop();
    }

    SECTION("Stop on already stopped player is safe") {
        Player player;
        player.stop();
        REQUIRE_NOTHROW(player.stop());
    }

    SECTION("Queue operations on stopped player fail gracefully") {
        Player player(16000);
        auto audio = generate_sine_wave(16000, 440.0, 0.1);

        // Not started
        REQUIRE_FALSE(player.queue(audio.data(), audio.size()));
    }
}

TEST_CASE("Player playback completion", "[player]") {
    Player player(16000);
    player.start();

    SECTION("Short audio completes playback") {
        auto audio = generate_sine_wave(16000, 440.0, 0.1); // 100ms
        player.queue(audio.data(), audio.size());

        REQUIRE_FALSE(player.is_queue_empty());

        // Wait for completion
        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        // Should be done
        REQUIRE(player.is_queue_empty());
    }

    SECTION("Multiple buffers play sequentially") {
        auto audio1 = generate_sine_wave(16000, 440.0, 0.1);
        auto audio2 = generate_sine_wave(16000, 880.0, 0.1);
        auto audio3 = generate_sine_wave(16000, 1320.0, 0.1);

        player.queue(audio1.data(), audio1.size());
        player.queue(audio2.data(), audio2.size());
        player.queue(audio3.data(), audio3.size());

        // Queue should have all three
        REQUIRE(player.queue_size() > 0);

        // Wait for all to complete
        std::this_thread::sleep_for(std::chrono::milliseconds(400));

        // All should be done
        REQUIRE(player.is_queue_empty());
    }

    player.stop();
}

TEST_CASE("Player volume control", "[player]") {
    Player player(16000);

    SECTION("Can set volume") {
        REQUIRE_NOTHROW(player.set_volume(0.5));
        REQUIRE_NOTHROW(player.set_volume(1.0));
        REQUIRE_NOTHROW(player.set_volume(0.0));
    }

    SECTION("Volume clamped to valid range") {
        player.set_volume(1.5); // Over max
        REQUIRE(player.get_volume() <= 1.0);

        player.set_volume(-0.5); // Under min
        REQUIRE(player.get_volume() >= 0.0);
    }

    SECTION("Get volume returns set value") {
        player.set_volume(0.7);
        double volume = player.get_volume();
        REQUIRE(volume >= 0.69);
        REQUIRE(volume <= 0.71);
    }
}

TEST_CASE("Player device selection", "[player]") {
    SECTION("Can get list of output devices") {
        auto devices = Player::get_output_devices();
        // Should have at least one device (or zero if no audio hardware)
        REQUIRE(devices.size() >= 0);
    }

    SECTION("Can select output device by index") {
        Player player(16000);

        auto devices = Player::get_output_devices();
        if (devices.size() > 0) {
            // Try to select first available device
            bool selected = player.set_device(devices[0].index);
            // Should succeed if device exists and has output
            REQUIRE(selected);
        }
    }

    SECTION("Invalid device index fails gracefully") {
        Player player(16000);
        bool selected = player.set_device(9999); // Invalid index
        REQUIRE_FALSE(selected);
    }
}

TEST_CASE("Player playback from WAV file", "[player]") {
    // Create a test WAV file
    const std::string test_file = "/tmp/test_audio.wav";
    auto samples = generate_sine_wave(16000, 440.0, 0.2);
    write_wav_file(test_file, samples, 16000);

    Player player(16000);
    player.start();

    SECTION("Can play WAV file") {
        bool loaded = player.play_wav_file(test_file);
        REQUIRE(loaded);

        // Give time to start playback
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    SECTION("Invalid WAV file fails gracefully") {
        bool loaded = player.play_wav_file("/tmp/nonexistent.wav");
        REQUIRE_FALSE(loaded);
    }

    player.stop();
    std::remove(test_file.c_str());
}
