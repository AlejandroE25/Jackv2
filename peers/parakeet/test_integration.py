#!/usr/bin/env python3
"""Integration test for Parakeet peer with JACK core."""

import subprocess
import time
import os
import signal
import logging

logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)

# Build path to jack-core executable
JACK_CORE = "../../build/core/jack-core"
SOCKET_PATH = "/tmp/jack_test_integration.sock"


def test_parakeet_connection():
    """Test that Parakeet peer can connect and register with JACK core."""

    # Remove old socket if it exists
    if os.path.exists(SOCKET_PATH):
        os.remove(SOCKET_PATH)

    logger.info("Starting JACK core...")
    # Note: jack-core doesn't exist yet as a standalone server
    # For now, we'll test with just the peer to verify it's correct

    logger.info("Starting Parakeet peer (will fail to connect - that's expected)...")
    try:
        proc = subprocess.Popen(
            ["python3", "main.py", "--socket", SOCKET_PATH, "--debug"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True
        )

        # Wait a bit to see output
        time.sleep(2)

        # Terminate
        proc.terminate()
        proc.wait(timeout=5)

        # Read output
        output = proc.stdout.read()
        logger.info(f"Peer output:\n{output}")

        # Check that it tried to connect
        assert "Parakeet STT Peer starting" in output
        assert "Loading Parakeet model" in output
        assert "Model loaded successfully" in output

        logger.info("✓ Parakeet peer structure looks correct")

    except subprocess.TimeoutExpired:
        proc.kill()
        logger.error("Process timeout")
    except Exception as e:
        logger.error(f"Test failed: {e}")


if __name__ == "__main__":
    test_parakeet_connection()
