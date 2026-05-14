# Parakeet STT Peer

Speech-to-Text peer using NVIDIA Parakeet model.

## Setup

```bash
python3 -m venv venv
source venv/bin/activate
pip install -r requirements.txt
```

## Run

```bash
python main.py
```

## Architecture

- `main.py` - Entry point, connects to JACK core
- `ipc_client.py` - IPC protocol client (Unix socket + MessagePack)
- `stt_engine.py` - Parakeet STT model wrapper
