# JACK v3 - Voice-First Conversational Kernel

A C++ core for real-time audio capture, VAD, and IPC routing to peer processes for STT, AI orchestration, and TTS.

## Current Status

### ✅ Completed
- Project structure and build system (CMake + vcpkg)
- MessagePack codec with length-prefixed framing
- Comprehensive codec tests (all passing)
- Stub files for all planned components

### 🚧 In Progress
- Unix socket IPC server
- Message routing system
- Audio capture and VAD
- Peer process management

## Build Instructions

### Prerequisites
All dependencies are already installed:
- ✅ CMake, Ninja, PortAudio (via Homebrew)
- ✅ vcpkg (`~/vcpkg`)
- ✅ All vcpkg packages (msgpack, spdlog, catch2, portaudio)

### Building

```bash
# Configure (already done)
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=~/vcpkg/scripts/buildsystems/vcpkg.cmake -GNinja

# Build
cmake --build build

# Run tests
./build/core/tests/jack-tests

# Run main executable
./build/core/jack-core
```

## CLion Configuration

### Quick Setup

1. In CLion, go to **Settings → Build, Execution, Deployment → CMake**
2. The configuration should already be there with:
   - **CMake options:** `-DCMAKE_TOOLCHAIN_FILE=/Users/CDN4LIFE/vcpkg/scripts/buildsystems/vcpkg.cmake`
   - **Build directory:** `build`
   - **Generator:** Ninja

3. Click **Reload CMake Project** (or Tools → CMake → Reload CMake Project)
4. CLion should successfully configure the project

If you see any errors, click the **Reload CMake Project** button in the CMake tool window.

### Method 2: Manual Configuration

If CLion doesn't auto-detect:

1. **Settings → Build, Execution, Deployment → CMake**
2. Click **+** to add a new profile (or edit existing "Debug")
3. Set:
   - **Name:** Debug
   - **Build type:** Debug
   - **Toolchain:** Default
   - **Generator:** Ninja
   - **CMake options:**
     ```
     -DCMAKE_TOOLCHAIN_FILE=/Users/CDN4LIFE/vcpkg/scripts/buildsystems/vcpkg.cmake
     ```
   - **Build directory:** `build`

4. Click **Apply** → **OK**

### Run Configurations

Once CMake loads, you'll see these targets:
- **jack-core** - Main executable (core/src/main.cpp:3)
- **jack-tests** - Test executable (Catch2)

To run tests in CLion:
1. Open `core/tests/test_codec.cpp`
2. Click the green arrow next to any test case
3. Or right-click → **Run 'jack-tests'**

## Architecture

See `CLAUDE-v3.md` for detailed architecture documentation.

### Current Implementation

```
core/
├── src/
│   ├── protocol/
│   │   ├── codec.hpp/.cpp        ✅ MessagePack encode/decode
│   ├── ipc/
│   │   ├── server.hpp/.cpp       🚧 Unix socket server (stub)
│   │   ├── router.hpp/.cpp       🚧 Message routing (stub)
│   │   └── process.hpp/.cpp      🚧 Peer process manager (stub)
│   ├── audio/
│   │   ├── capture.hpp/.cpp      🚧 PortAudio capture (stub)
│   │   ├── player.hpp/.cpp       🚧 PortAudio playback (stub)
│   │   └── vad.hpp/.cpp          🚧 VAD (stub)
│   ├── speech/
│   │   └── tts.hpp/.cpp          🚧 Piper TTS (stub)
│   └── main.cpp                  🚧 Event loop (minimal)
└── tests/
    ├── test_codec.cpp            ✅ All passing (32 assertions)
    └── test_vad.cpp              🚧 Placeholder
```

## Next Steps

1. **Implement IPC Server** - Unix domain socket listener
2. **Implement Message Router** - Route messages by type to registered peers
3. **Implement Audio Capture** - PortAudio input stream with callback
4. **Implement VAD** - Voice activity detection (need to select library)
5. **Implement Process Manager** - Spawn and monitor peer processes
6. **Wire up main.cpp** - Event loop connecting all components

## Testing

Run all tests:
```bash
./build/core/tests/jack-tests
```

Run with verbose output:
```bash
./build/core/tests/jack-tests -v high
```

Run specific test:
```bash
./build/core/tests/jack-tests "[codec]"
```

## Notes

- WebRTC VAD temporarily removed due to heavy dependencies
- Will add a lighter VAD solution (e.g., webrtc-audio-processing-1 or custom)
- All codec tests passing (32/32 assertions)
- Build system fully functional with vcpkg integration
