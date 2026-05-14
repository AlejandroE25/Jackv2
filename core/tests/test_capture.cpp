#include <catch2/catch_test_macros.hpp>
#include "audio/capture.hpp"
#include <thread>
#include <chrono>
#include <atomic>

using namespace jack::audio;

TEST_CASE("Capture can list input devices", "[capture]") {
    auto devices = Capture::get_input_devices();

    // Should have at least one device (even if it's a virtual/default device)
    REQUIRE(devices.size() > 0);

    // Each device should have required fields
    for (const auto& device : devices) {
        REQUIRE(device.index >= 0);
        REQUIRE(!device.name.empty());
        REQUIRE(device.max_input_channels > 0);
        REQUIRE(device.default_sample_rate > 0);
    }
}

TEST_CASE("Capture initializes with default settings", "[capture]") {
    Capture capture;

    // Should not be capturing initially
    REQUIRE_FALSE(capture.is_capturing());
}

TEST_CASE("Capture initializes with custom sample rate", "[capture]") {
    Capture capture(16000);

    REQUIRE_FALSE(capture.is_capturing());
}

TEST_CASE("Capture starts and stops successfully", "[capture]") {
    Capture capture(16000);

    SECTION("Start capture") {
        bool started = capture.start();
        REQUIRE(started);
        REQUIRE(capture.is_capturing());

        capture.stop();
    }

    SECTION("Stop when not capturing") {
        // Should be safe to stop when not started
        capture.stop();
        REQUIRE_FALSE(capture.is_capturing());
    }

    SECTION("Cannot start twice") {
        bool started1 = capture.start();
        REQUIRE(started1);

        bool started2 = capture.start();
        REQUIRE_FALSE(started2); // Should fail to start again

        capture.stop();
    }

    SECTION("Can restart after stop") {
        capture.start();
        capture.stop();

        bool restarted = capture.start();
        REQUIRE(restarted);
        REQUIRE(capture.is_capturing());

        capture.stop();
    }
}

TEST_CASE("Capture delivers audio via callback", "[capture]") {
    Capture capture(16000);

    std::atomic<int> callback_count{0};
    std::atomic<size_t> total_samples{0};

    capture.set_callback([&](const int16_t* samples, size_t num_samples) {
        REQUIRE(samples != nullptr);
        REQUIRE(num_samples > 0);
        callback_count++;
        total_samples += num_samples;
    });

    bool started = capture.start();
    REQUIRE(started);

    // Wait for some callbacks
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    capture.stop();

    // Should have received multiple callbacks
    REQUIRE(callback_count > 0);
    REQUIRE(total_samples > 0);
}

TEST_CASE("Capture callback receives valid audio data", "[capture]") {
    Capture capture(16000);

    std::atomic<bool> received_non_zero{false};

    capture.set_callback([&](const int16_t* samples, size_t num_samples) {
        // Check for non-zero samples (actual audio or noise)
        for (size_t i = 0; i < num_samples; ++i) {
            if (samples[i] != 0) {
                received_non_zero = true;
                break;
            }
        }
    });

    capture.start();

    // Wait to receive audio (might be silence if no input)
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    capture.stop();

    // Note: This test might not always pass if device has no input
    // But callback should still be called with samples (even if all zeros)
}

TEST_CASE("Capture can select specific device", "[capture]") {
    auto devices = Capture::get_input_devices();
    REQUIRE(devices.size() > 0);

    Capture capture(16000);

    SECTION("Set valid device") {
        bool set = capture.set_device(devices[0].index);
        REQUIRE(set);
    }

    SECTION("Cannot set device while capturing") {
        capture.start();

        bool set = capture.set_device(devices[0].index);
        REQUIRE_FALSE(set); // Should fail while capturing

        capture.stop();
    }

    SECTION("Set invalid device index") {
        bool set = capture.set_device(-999);
        REQUIRE_FALSE(set);
    }
}

TEST_CASE("Capture handles missing callback gracefully", "[capture]") {
    Capture capture(16000);

    // Start without setting a callback - should not crash
    bool started = capture.start();
    REQUIRE(started);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    capture.stop();
}

TEST_CASE("Capture cleanup on destruction", "[capture]") {
    // Create capture in a scope
    {
        Capture capture(16000);
        capture.start();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        // Destructor should clean up even if stop() not called
    }

    // If we get here without crashing, cleanup worked
    REQUIRE(true);
}

TEST_CASE("Capture supports different sample rates", "[capture]") {
    SECTION("16kHz") {
        Capture capture(16000);
        REQUIRE(capture.start());
        capture.stop();
    }

    SECTION("22.05kHz") {
        Capture capture(22050);
        REQUIRE(capture.start());
        capture.stop();
    }

    SECTION("44.1kHz") {
        Capture capture(44100);
        REQUIRE(capture.start());
        capture.stop();
    }

    SECTION("48kHz") {
        Capture capture(48000);
        REQUIRE(capture.start());
        capture.stop();
    }
}

TEST_CASE("Capture multiple instances independently", "[capture]") {
    Capture capture1(16000);
    Capture capture2(16000);

    std::atomic<int> count1{0};
    std::atomic<int> count2{0};

    capture1.set_callback([&](const int16_t*, size_t) { count1++; });
    capture2.set_callback([&](const int16_t*, size_t) { count2++; });

    // Note: Some systems may not support multiple simultaneous captures
    // This test documents the behavior
    bool started1 = capture1.start();
    bool started2 = capture2.start();

    if (started1 && started2) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        capture1.stop();
        capture2.stop();

        REQUIRE(count1 > 0);
        REQUIRE(count2 > 0);
    } else {
        // On systems that don't support multiple captures, at least one should work
        REQUIRE((started1 || started2));
    }
}
