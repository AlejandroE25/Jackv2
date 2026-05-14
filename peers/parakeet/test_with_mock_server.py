#!/usr/bin/env python3
"""Test Parakeet peer with a mock JACK core server."""

import socket
import struct
import msgpack
import threading
import time
import os
import logging
import subprocess

logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)

SOCKET_PATH = "/tmp/jack_mock_server.sock"


class MockJackServer:
    """Mock JACK core server for testing."""

    def __init__(self, socket_path):
        self.socket_path = socket_path
        self.sock = None
        self.running = False
        self.client_conn = None

    def start(self):
        """Start the mock server."""
        # Remove old socket
        if os.path.exists(self.socket_path):
            os.remove(self.socket_path)

        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.bind(self.socket_path)
        self.sock.listen(1)
        self.running = True

        logger.info(f"Mock server listening on {self.socket_path}")

    def accept_client(self):
        """Accept one client connection."""
        self.client_conn, _ = self.sock.accept()
        logger.info("Client connected")

    def receive_message(self):
        """Receive one message from client."""
        # Read length
        length_bytes = self.client_conn.recv(4)
        if not length_bytes:
            return None

        length = struct.unpack('>I', length_bytes)[0]

        # Read message
        message_bytes = b''
        while len(message_bytes) < length:
            chunk = self.client_conn.recv(length - len(message_bytes))
            if not chunk:
                return None
            message_bytes += chunk

        message = msgpack.unpackb(message_bytes, raw=False)
        logger.info(f"Received: {message['type']}")
        return message

    def send_message(self, msg_type, payload):
        """Send a message to client."""
        import uuid
        message = {
            'id': str(uuid.uuid4()),
            'type': msg_type,
            'ts': int(time.time() * 1000),
            'payload': payload
        }

        packed = msgpack.packb(message, use_bin_type=True)
        length = struct.pack('>I', len(packed))

        self.client_conn.sendall(length + packed)
        logger.info(f"Sent: {msg_type}")

    def stop(self):
        """Stop the server."""
        self.running = False
        if self.client_conn:
            self.client_conn.close()
        if self.sock:
            self.sock.close()
        if os.path.exists(self.socket_path):
            os.remove(self.socket_path)


def test_peer_protocol():
    """Test complete peer registration and message flow."""

    server = MockJackServer(SOCKET_PATH)
    server.start()

    # Start peer in background
    logger.info("Starting Parakeet peer...")
    peer_proc = subprocess.Popen(
        ["python3", "main.py", "--socket", SOCKET_PATH, "--debug"],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True
    )

    try:
        # Accept connection
        server.accept_client()

        # Expect peer_register
        msg = server.receive_message()
        assert msg['type'] == 'peer_register'
        assert msg['payload']['name'] == 'parakeet'
        assert 'audio_raw' in msg['payload']['capabilities']
        logger.info("✓ Peer registered correctly")

        # Send peer_ready
        server.send_message('peer_ready', {'peer_id': 'test-peer-id-123'})

        # Give peer time to process
        time.sleep(0.5)

        # Send audio_raw message
        import numpy as np
        audio = np.random.randint(-5000, 5000, size=16000, dtype=np.int16)  # 1 sec of random audio
        audio_bytes = audio.tobytes()

        server.send_message('audio_raw', {
            'audio': audio_bytes,
            'sample_rate': 16000
        })

        # Expect stt_result back
        result = server.receive_message()
        assert result['type'] == 'stt_result'
        assert 'text' in result['payload']
        assert result['payload']['confidence'] == 0.95

        logger.info(f"✓ Got transcription: {result['payload']['text']}")

        logger.info("\n✓✓✓ All tests passed! Parakeet peer works correctly.")

    finally:
        # Cleanup
        peer_proc.terminate()
        peer_proc.wait(timeout=5)
        server.stop()

        # Show peer output
        output = peer_proc.stdout.read()
        logger.info(f"\nPeer output:\n{output}")


if __name__ == "__main__":
    test_peer_protocol()
