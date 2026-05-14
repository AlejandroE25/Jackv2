# CLAUDE.md — JACK v3

## What This Is

JACK v3 is a voice-first conversational kernel. A **C++ core** owns the real-time audio pipeline — capture, VAD, TTS playback, and IPC routing. Everything else (AI/API calls, plugins, web clients) runs as a **peer process** connected to the core over a Unix domain socket using MessagePack-encoded messages. Peers can be written in any language; they connect, register, and exchange typed messages.

The primary goal is maximum system integration: no subprocess spawning for hot paths, direct hardware audio I/O, and a stable kernel that survives individual peer crashes.

---

## Architecture

```
┌────────────────────────────────────────────────────────┐
│                    jack-core  (C++)                    │
│                                                        │
│  PortAudio ──► VAD ──► [emit audio_raw]                │
│                                                        │
│  [recv stt_result] ──► [emit intent_request]           │
│                                                        │
│  [recv intent_result] ──► Piper TTS ──► PortAudio out │
│                                                        │
│            Unix socket: ~/.jack/core.sock              │
└──────────┬─────────────────┬──────────────────────────┘
           │                 │
    peers/parakeet/    peers/claude-api/
    (Python NeMo)      (Bun/TypeScript)
    STT peer           Orchestrator + Plugins
```

---

## Component Roles

**jack-core (C++)** — The kernel. Owns audio I/O via PortAudio (16kHz mono capture), WebRTC VAD for utterance detection, Piper TTS via subprocess (direct lib link in a future phase), Unix socket IPC server, and process manager that spawns/monitors/restarts peer processes on crash. It routes messages between peers but contains no AI logic.

**peers/parakeet (Python/NeMo)** — STT peer. Connects to the core socket, registers as `parakeet`, receives `audio_raw` messages containing 16kHz mono 16-bit PCM audio, runs NVIDIA Parakeet inference, and returns `stt_result`. Uses `device='mps'` on Apple Silicon, `device='cuda'` on Linux with NVIDIA GPU, falls back to `device='cpu'`.

**peers/claude-api (Bun/TypeScript)** — Orchestrator peer. Connects to the core socket, registers as `claude-api`, receives `intent_request` messages (transcribed text + client ID), parses intent via Claude Haiku, executes plugins, synthesizes a response, and returns `intent_result`. Owns all Anthropic API calls and plugin execution. Has no audio code.

---

## IPC Protocol

**Socket path:** `~/.jack/core.sock` (overridable in config.json)

**Encoding:** MessagePack over Unix domain socket, length-prefixed (4-byte big-endian uint32 frame length followed by payload bytes)

**Message envelope:**
```json
{
  "id": "<uuid-v4>",
  "type": "<message_type>",
  "ts": 1749600000000,
  "payload": {}
}
```

**Message types:**

| Type | Direction | Key payload fields |
|---|---|---|
| `peer_register` | Peer → Core | `name: string`, `capabilities: string[]` |
| `peer_ready` | Core → Peer | `peer_id: string` |
| `audio_raw` | Core → Parakeet | `data: bytes` (16kHz mono 16-bit PCM), `request_id: string` |
| `stt_result` | Parakeet → Core | `text: string`, `confidence: float`, `request_id: string` |
| `intent_request` | Core → Claude-API | `text: string`, `client_id: string`, `request_id: string` |
| `intent_result` | Claude-API → Core | `tts_text: string`, `modality: string`, `request_id: string` |
| `audio_play` | Core → (future web bridge) | `data: bytes` |
| `error` | Any → Any | `code: string`, `message: string`, `request_id: string` |

---

## Runtime Configuration

Config is loaded from `~/.jack/config.json` on startup. If absent, the core copies `config/default.json` from the repo root.

```json
{
  "socket_path": "~/.jack/core.sock",
  "piper_binary": "/usr/local/bin/piper",
  "piper_model": "~/.jack/models/en_US-ryan-high.onnx",
  "peers": {
    "parakeet": {
      "cmd": ["python3", "peers/parakeet/main.py"],
      "model": "nvidia/parakeet-tdt-1.1b"
    },
    "claude-api": {
      "cmd": ["bun", "run", "peers/claude-api/src/index.ts"]
    }
  },
  "audio": {
    "sample_rate": 16000,
    "vad_aggressiveness": 2
  }
}
```

`vad_aggressiveness` is 0–3 (WebRTC VAD setting; 2 is a balanced default).

---

## Directory Structure

```
JACK/
├── CLAUDE.md
├── README.md
├── vcpkg.json                       ← C++ deps (portaudio, msgpack, spdlog, catch2, webrtc-audio-processing)
├── CMakeLists.txt                   ← root, includes core/
├── config/
│   └── default.json
│
├── core/                            ← C++ kernel
│   ├── CMakeLists.txt
│   ├── src/
│   │   ├── main.cpp
│   │   ├── audio/
│   │   │   ├── capture.hpp/.cpp     ← PortAudio device capture
│   │   │   ├── player.hpp/.cpp      ← PortAudio playback
│   │   │   └── vad.hpp/.cpp         ← WebRTC VAD utterance detection
│   │   ├── speech/
│   │   │   └── tts.hpp/.cpp         ← Piper subprocess call
│   │   ├── ipc/
│   │   │   ├── server.hpp/.cpp      ← Unix socket server
│   │   │   ├── router.hpp/.cpp      ← message routing by type
│   │   │   └── process.hpp/.cpp     ← spawn/monitor peer processes
│   │   └── protocol/
│   │       └── codec.hpp/.cpp       ← MessagePack encode/decode
│   └── tests/
│       ├── CMakeLists.txt
│       ├── test_codec.cpp           ← Catch2: encode/decode round-trip
│       └── test_vad.cpp             ← Catch2: VAD state machine
│
├── peers/
│   ├── parakeet/
│   │   ├── main.py
│   │   ├── stt_engine.py
│   │   └── requirements.txt
│   └── claude-api/
│       ├── package.json
│       ├── tsconfig.json
│       ├── src/
│       │   ├── index.ts             ← IPC peer entry point
│       │   ├── orchestrator.ts
│       │   ├── intentParser.ts
│       │   └── plugins/
│       │       ├── chat.ts
│       │       ├── memory.ts
│       │       ├── time.ts
│       │       └── ...
│       └── tests/
│           └── orchestrator.test.ts
```

---

## Dev Setup

### macOS (Apple Silicon — development)

```bash
# System deps
brew install cmake ninja portaudio

# vcpkg
git clone https://github.com/microsoft/vcpkg ~/vcpkg
~/vcpkg/bootstrap-vcpkg.sh

# Build C++ core
cmake -B core/build -S core \
  -DCMAKE_TOOLCHAIN_FILE=~/vcpkg/scripts/buildsystems/vcpkg.cmake \
  -GNinja
cmake --build core/build

# Run C++ tests
./core/build/tests/jack-tests

# Python peer
cd peers/parakeet
python3 -m venv .venv && source .venv/bin/activate
pip install -r requirements.txt

# TypeScript peer
cd peers/claude-api
bun install
```

### Linux (production server)

```bash
# System deps
sudo apt install cmake ninja-build portaudio19-dev

# vcpkg (same as above)

# Build
cmake -B core/build -S core \
  -DCMAKE_TOOLCHAIN_FILE=~/vcpkg/scripts/buildsystems/vcpkg.cmake \
  -GNinja
cmake --build core/build
```

---

## Run Commands

```bash
# Start everything (core spawns peers automatically)
./core/build/jack-core

# Run C++ tests
./core/build/tests/jack-tests

# Run TypeScript peer tests
bun test peers/claude-api/

# Type-check TypeScript peer
cd peers/claude-api && bun run tsc --noEmit
```

---

## Key Design Decisions

**Why C++ core?** Direct hardware audio I/O (no intermediate process), in-process Piper TTS (no subprocess spawn latency), and stable kernel that survives peer crashes. The real-time audio path never touches Python or JavaScript.

**Why Parakeet over Whisper?** Parakeet-TDT-1.1b achieves lower WER than Whisper large-v3 on English benchmarks while running faster on both CPU and GPU. It streams naturally via NeMo's CTC/TDT decoders.

**Why peer processes over a plugin system?** Each peer is independently deployable, restartable without downtime, writable in any language, and testable in isolation. The core IPC contract (message types + socket) is the only stable API surface.

**Why MessagePack?** ~40% smaller than JSON, binary-safe for audio frame payloads, already used in JACK v2. The length-prefixed framing over Unix sockets is simpler than HTTP/gRPC for local IPC.

---

## Adding a New Peer

1. Open a Unix socket connection to `~/.jack/core.sock`
2. Send a `peer_register` message:
   ```json
   { "id": "<uuid>", "type": "peer_register", "ts": <ms>, "payload": { "name": "my-peer", "capabilities": ["my_message_type"] } }
   ```
3. Wait for `peer_ready` from core
4. Handle incoming messages by `type`, respond with correlated `id`

All messages are length-prefixed: write 4-byte big-endian uint32 (byte length of msgpack payload), then the payload.

---

## Adding a Plugin (claude-api peer)

1. Create `peers/claude-api/src/plugins/my-plugin.ts`
2. Export a `Plugin` object:
   ```typescript
   export const myPlugin: Plugin = {
     name: 'my-plugin',
     actions: ['my_action'],
     async execute(action, params) {
       return { success: true, data: { result: '...' } };
     }
   };
   ```
3. Import and register in `peers/claude-api/src/orchestrator.ts`
4. Add the action name to Claude Haiku's intent-parsing prompt in `intentParser.ts`

---

## Environment Variables

| Variable | Purpose |
|---|---|
| `ANTHROPIC_API_KEY` | Required by claude-api peer |
| `JACK_CONFIG` | Override config.json path (default: `~/.jack/config.json`) |
| `JACK_SOCKET` | Override socket path (overrides config) |
| `JACK_LOG_LEVEL` | `debug`, `info`, `warn`, `error` (default: `info`) |
