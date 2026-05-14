#!/usr/bin/env python3
"""Parakeet STT Peer for JACK v3.

Connects to JACK core, receives audio, and returns transcriptions.
"""

import sys
import os
import logging
import argparse
from ipc_client import IPCClient
from stt_engine import STTEngine

# Setup logging
logging.basicConfig(
    level=logging.INFO,
    format='[%(asctime)s] [%(levelname)s] [%(name)s] %(message)s',
    datefmt='%Y-%m-%d %H:%M:%S'
)

logger = logging.getLogger(__name__)


class ParakeetPeer:
    """Parakeet STT peer implementation."""

    def __init__(self, socket_path: str, model_name: str):
        self.client = IPCClient(socket_path)
        self.engine = STTEngine(model_name)

    def handle_audio_raw(self, message: dict):
        """Handle incoming audio_raw message.

        Message payload contains:
        - audio: bytes (int16 PCM samples)
        - sample_rate: int
        """
        try:
            logger.info(f"Received audio_raw message: {message.get('id')}")

            payload = message.get('payload', {})
            audio_bytes = payload.get('audio')
            sample_rate = payload.get('sample_rate', 16000)

            if not audio_bytes:
                logger.error("No audio data in message")
                return

            # Transcribe audio
            text = self.engine.transcribe_bytes(audio_bytes, sample_rate)

            # Send stt_result back
            self.client.send_message("stt_result", {
                "text": text,
                "confidence": 0.95  # Placeholder confidence score
            })

            logger.info(f"Sent transcription: {text}")

        except Exception as e:
            logger.error(f"Error handling audio_raw: {e}", exc_info=True)

    def run(self):
        """Main execution: connect, register, process messages."""
        logger.info("Parakeet STT Peer starting...")

        # Load STT model
        if not self.engine.load_model():
            logger.error("Failed to load STT model, exiting")
            return 1

        # Connect to JACK core
        if not self.client.connect():
            logger.error("Failed to connect to JACK core, exiting")
            return 1

        # Register as parakeet peer
        if not self.client.register("parakeet", ["audio_raw"]):
            logger.error("Failed to register with JACK core, exiting")
            return 1

        # Setup message handler
        self.client.on_message("audio_raw", self.handle_audio_raw)

        # Run message loop (blocks until disconnect)
        logger.info("Ready to process audio")
        self.client.run()

        logger.info("Parakeet peer shut down")
        return 0


def main():
    parser = argparse.ArgumentParser(description='Parakeet STT Peer for JACK')
    parser.add_argument('--socket', default='/tmp/jack.sock',
                        help='Path to JACK core Unix socket')
    parser.add_argument('--model', default='nvidia/parakeet-tdt-1.1b',
                        help='Parakeet model name')
    parser.add_argument('--debug', action='store_true',
                        help='Enable debug logging')

    args = parser.parse_args()

    if args.debug:
        logging.getLogger().setLevel(logging.DEBUG)

    peer = ParakeetPeer(args.socket, args.model)
    sys.exit(peer.run())


if __name__ == '__main__':
    main()
