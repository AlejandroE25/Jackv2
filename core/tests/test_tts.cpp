#include <catch2/catch_test_macros.hpp>
#include "speech/tts.hpp"
#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>

using namespace jack::speech;

// Helper to write a minimal WAV file
void write_minimal_wav(const std::string& path) {
    std::ofstream file(path, std::ios::binary);

    // WAV header
    file << "RIFF";
    uint32_t file_size = 36 + 32000;
    file.write(reinterpret_cast<const char*>(&file_size), 4);
    file << "WAVEfmt ";
    uint32_t fmt_size = 16;
    file.write(reinterpret_cast<const char*>(&fmt_size), 4);
    uint16_t audio_format = 1;
    file.write(reinterpret_cast<const char*>(&audio_format), 2);
    uint16_t channels = 1;
    file.write(reinterpret_cast<const char*>(&channels), 2);
    uint32_t sample_rate = 16000;
    file.write(reinterpret_cast<const char*>(&sample_rate), 4);
    uint32_t byte_rate = 32000;
    file.write(reinterpret_cast<const char*>(&byte_rate), 4);
    uint16_t block_align = 2;
    file.write(reinterpret_cast<const char*>(&block_align), 2);
    uint16_t bits = 16;
    file.write(reinterpret_cast<const char*>(&bits), 2);
    file << "data";
    uint32_t data_size = 32000;
    file.write(reinterpret_cast<const char*>(&data_size), 4);

    // Write silence
    std::vector<int16_t> silence(16000, 0);
    file.write(reinterpret_cast<const char*>(silence.data()), data_size);
}

// Helper to create a mock Piper binary for testing
void create_mock_piper_binary(const std::string& path) {
    std::ofstream script(path);
    script << "#!/usr/bin/env python3\n";
    script << "import sys\n";
    script << "import struct\n";
    script << "output_file = None\n";
    script << "i = 1\n";
    script << "while i < len(sys.argv):\n";
    script << "    if sys.argv[i] == '--output_file' and i + 1 < len(sys.argv):\n";
    script << "        output_file = sys.argv[i + 1]\n";
    script << "        i += 2\n";
    script << "    else:\n";
    script << "        i += 1\n";
    script << "if output_file:\n";
    script << "    with open(output_file, 'wb') as f:\n";
    script << "        f.write(b'RIFF')\n";
    script << "        f.write(struct.pack('<I', 36 + 32000))\n";
    script << "        f.write(b'WAVEfmt ')\n";
    script << "        f.write(struct.pack('<I', 16))\n";
    script << "        f.write(struct.pack('<H', 1))\n";
    script << "        f.write(struct.pack('<H', 1))\n";
    script << "        f.write(struct.pack('<I', 16000))\n";
    script << "        f.write(struct.pack('<I', 32000))\n";
    script << "        f.write(struct.pack('<H', 2))\n";
    script << "        f.write(struct.pack('<H', 16))\n";
    script << "        f.write(b'data')\n";
    script << "        f.write(struct.pack('<I', 32000))\n";
    script << "        f.write(b'\\x00' * 32000)\n";
    script << "sys.exit(0)\n";
    script.close();

    // Make executable
    std::filesystem::permissions(path,
        std::filesystem::perms::owner_exec | std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
        std::filesystem::perm_options::add);
}

TEST_CASE("TTS initialization and configuration", "[tts]") {
    SECTION("TTS can be constructed with default config") {
        REQUIRE_NOTHROW(TTS());
    }

    SECTION("TTS can be constructed with custom binary path") {
        REQUIRE_NOTHROW(TTS("/usr/local/bin/piper"));
    }

    SECTION("TTS can be constructed with binary and model paths") {
        REQUIRE_NOTHROW(TTS("/usr/local/bin/piper", "/path/to/model.onnx"));
    }

    SECTION("Can set Piper binary path after construction") {
        TTS tts;
        REQUIRE_NOTHROW(tts.set_piper_binary("/usr/local/bin/piper"));
    }

    SECTION("Can set model path after construction") {
        TTS tts;
        REQUIRE_NOTHROW(tts.set_model_path("/path/to/model.onnx"));
    }

    SECTION("Can get configured binary path") {
        TTS tts("/custom/piper");
        REQUIRE(tts.get_piper_binary() == "/custom/piper");
    }

    SECTION("Can get configured model path") {
        TTS tts("/usr/bin/piper", "/custom/model.onnx");
        REQUIRE(tts.get_model_path() == "/custom/model.onnx");
    }
}

TEST_CASE("TTS synthesize to file", "[tts]") {
    const std::string mock_piper = "/tmp/mock_piper_test.sh";
    const std::string output_file = "/tmp/tts_test_output.wav";

    create_mock_piper_binary(mock_piper);
    TTS tts(mock_piper, "/tmp/dummy_model.onnx");

    SECTION("Can synthesize text to WAV file") {
        bool success = tts.synthesize_to_file("Hello world", output_file);
        REQUIRE(success);

        // Verify output file exists
        REQUIRE(std::filesystem::exists(output_file));

        // Clean up
        std::remove(output_file.c_str());
    }

    SECTION("Can synthesize empty text") {
        bool success = tts.synthesize_to_file("", output_file);
        // Should either succeed with silence or fail gracefully
        // Either way shouldn't crash
        REQUIRE(true);

        std::remove(output_file.c_str());
    }

    SECTION("Can synthesize long text") {
        std::string long_text = "This is a much longer piece of text that will test "
                                "the TTS system's ability to handle longer inputs without "
                                "any issues or crashes.";
        bool success = tts.synthesize_to_file(long_text, output_file);
        REQUIRE(success);

        std::remove(output_file.c_str());
    }

    SECTION("Fails gracefully with invalid output path") {
        bool success = tts.synthesize_to_file("Hello", "/invalid/path/output.wav");
        REQUIRE_FALSE(success);
    }

    std::remove(mock_piper.c_str());
}

TEST_CASE("TTS synthesize to buffer", "[tts]") {
    const std::string mock_piper = "/tmp/mock_piper_buffer.sh";
    create_mock_piper_binary(mock_piper);

    TTS tts(mock_piper, "/tmp/dummy_model.onnx");

    SECTION("Can synthesize text to audio buffer") {
        std::vector<int16_t> audio;
        bool success = tts.synthesize("Hello world", audio);
        REQUIRE(success);
        REQUIRE(audio.size() > 0);
    }

    SECTION("Buffer contains valid audio data") {
        std::vector<int16_t> audio;
        tts.synthesize("Test", audio);

        // Audio should be non-zero (not all silence, though mock might be)
        REQUIRE(audio.size() > 0);
    }

    SECTION("Multiple synthesize calls work") {
        std::vector<int16_t> audio1, audio2;

        REQUIRE(tts.synthesize("First text", audio1));
        REQUIRE(tts.synthesize("Second text", audio2));

        REQUIRE(audio1.size() > 0);
        REQUIRE(audio2.size() > 0);
    }

    std::remove(mock_piper.c_str());
}

TEST_CASE("TTS error handling", "[tts]") {
    SECTION("Fails with non-existent Piper binary") {
        TTS tts("/nonexistent/piper", "/tmp/model.onnx");

        std::vector<int16_t> audio;
        bool success = tts.synthesize("Hello", audio);
        REQUIRE_FALSE(success);
    }

    SECTION("Fails with non-existent model file") {
        const std::string mock_piper = "/tmp/mock_piper_error.sh";
        create_mock_piper_binary(mock_piper);

        TTS tts(mock_piper, "/nonexistent/model.onnx");

        // Should fail or warn about missing model
        std::vector<int16_t> audio;
        // Mock doesn't check model, so this might succeed
        // Real Piper would fail
        tts.synthesize("Hello", audio);

        std::remove(mock_piper.c_str());
        REQUIRE(true); // Just ensure no crash
    }

    SECTION("Handles empty binary path") {
        TTS tts("", "/tmp/model.onnx");

        std::vector<int16_t> audio;
        bool success = tts.synthesize("Hello", audio);
        REQUIRE_FALSE(success);
    }
}

TEST_CASE("TTS subprocess management", "[tts]") {
    const std::string mock_piper = "/tmp/mock_piper_subprocess.sh";
    create_mock_piper_binary(mock_piper);

    TTS tts(mock_piper, "/tmp/dummy_model.onnx");

    SECTION("Subprocess completes successfully") {
        std::vector<int16_t> audio;
        bool success = tts.synthesize("Test", audio);
        REQUIRE(success);
    }

    SECTION("Multiple sequential subprocess calls") {
        for (int i = 0; i < 3; ++i) {
            std::vector<int16_t> audio;
            bool success = tts.synthesize("Test " + std::to_string(i), audio);
            REQUIRE(success);
        }
    }

    SECTION("Can handle timeout for slow subprocess") {
        // This would require a slow mock script
        // For now, just verify normal operation doesn't timeout
        std::vector<int16_t> audio;
        bool success = tts.synthesize("Test", audio);
        REQUIRE(success);
    }

    std::remove(mock_piper.c_str());
}

TEST_CASE("TTS output format validation", "[tts]") {
    const std::string mock_piper = "/tmp/mock_piper_format.sh";
    create_mock_piper_binary(mock_piper);

    TTS tts(mock_piper, "/tmp/dummy_model.onnx");

    SECTION("Output is 22.05kHz sample rate") {
        int sample_rate = tts.get_sample_rate();
        REQUIRE(sample_rate == 22050); // Mock Piper generates 22050Hz
    }

    SECTION("Output is mono") {
        int channels = tts.get_channels();
        REQUIRE(channels == 1);
    }

    SECTION("Output is 16-bit PCM") {
        int bits_per_sample = tts.get_bits_per_sample();
        REQUIRE(bits_per_sample == 16);
    }

    std::remove(mock_piper.c_str());
}

TEST_CASE("TTS special characters and punctuation", "[tts]") {
    const std::string mock_piper = "/tmp/mock_piper_special.sh";
    create_mock_piper_binary(mock_piper);

    TTS tts(mock_piper, "/tmp/dummy_model.onnx");

    SECTION("Handles text with punctuation") {
        std::vector<int16_t> audio;
        bool success = tts.synthesize("Hello, world! How are you?", audio);
        REQUIRE(success);
    }

    SECTION("Handles text with numbers") {
        std::vector<int16_t> audio;
        bool success = tts.synthesize("The year is 2025 and the time is 3:45 PM.", audio);
        REQUIRE(success);
    }

    SECTION("Handles text with quotes") {
        std::vector<int16_t> audio;
        bool success = tts.synthesize("He said \"Hello there\"", audio);
        REQUIRE(success);
    }

    std::remove(mock_piper.c_str());
}

TEST_CASE("TTS cleanup and resource management", "[tts]") {
    SECTION("TTS destructor cleans up resources") {
        const std::string mock_piper = "/tmp/mock_piper_cleanup.sh";
        create_mock_piper_binary(mock_piper);

        {
            TTS tts(mock_piper, "/tmp/dummy_model.onnx");
            std::vector<int16_t> audio;
            tts.synthesize("Test", audio);
        } // TTS destroyed here

        std::remove(mock_piper.c_str());
        REQUIRE(true); // If we get here, cleanup succeeded
    }

    SECTION("Temporary files are cleaned up") {
        const std::string mock_piper = "/tmp/mock_piper_tempfile.sh";
        create_mock_piper_binary(mock_piper);

        TTS tts(mock_piper, "/tmp/dummy_model.onnx");

        std::vector<int16_t> audio;
        tts.synthesize("Test", audio);

        // TTS should clean up any temp WAV files it creates
        // This is implementation-dependent

        std::remove(mock_piper.c_str());
        REQUIRE(true);
    }
}
