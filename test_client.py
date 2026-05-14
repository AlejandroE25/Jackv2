#!/usr/bin/env python3
"""
Simple test client to verify JACK IPC server functionality.
Connects to the Unix socket, registers as a peer, and tests message exchange.
"""

import socket
import struct
import msgpack
import uuid
import time
import os
from pathlib import Path

def expand_home(path: str) -> str:
    """Expand ~ in path to home directory."""
    if path.startswith('~'):
        return os.path.expanduser(path)
    return path

def send_message(sock: socket.socket, msg: dict):
    """Send a MessagePack-encoded message with length prefix."""
    # Encode message
    packed = msgpack.packb(msg)

    # Send length prefix (4-byte big-endian)
    length = struct.pack('>I', len(packed))
    sock.sendall(length + packed)

    print(f"→ Sent: {msg['type']}")

def recv_message(sock: socket.socket) -> dict:
    """Receive a MessagePack-encoded message with length prefix."""
    # Read length prefix
    length_bytes = sock.recv(4)
    if not length_bytes:
        return None

    length = struct.unpack('>I', length_bytes)[0]

    # Read message payload
    data = b''
    while len(data) < length:
        chunk = sock.recv(length - len(data))
        if not chunk:
            break
        data += chunk

    msg = msgpack.unpackb(data, raw=False)
    print(f"← Received: {msg['type']}")
    return msg

def main():
    socket_path = expand_home('~/.jack/core.sock')

    print(f"Connecting to {socket_path}...")

    # Connect to server
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)

    try:
        sock.connect(socket_path)
        print("✓ Connected to server")

        # Register as peer
        register_msg = {
            'id': str(uuid.uuid4()),
            'type': 'peer_register',
            'ts': int(time.time() * 1000),
            'payload': {
                'name': 'test-client',
                'capabilities': ['test']
            }
        }

        send_message(sock, register_msg)

        # Wait for peer_ready response
        response = recv_message(sock)

        if response and response['type'] == 'peer_ready':
            peer_id = response['payload']['peer_id']
            print(f"✓ Registered with peer_id: {peer_id}")

            # Send a test message
            test_msg = {
                'id': str(uuid.uuid4()),
                'type': 'test_message',
                'ts': int(time.time() * 1000),
                'payload': {
                    'message': 'Hello from test client!'
                }
            }

            send_message(sock, test_msg)
            print("✓ Test message sent")

            # Keep connection alive for a bit
            print("Connection alive. Press Ctrl+C to disconnect.")
            time.sleep(2)

        else:
            print("✗ Failed to register")

    except FileNotFoundError:
        print(f"✗ Socket not found at {socket_path}")
        print("  Make sure jack-core is running first!")
    except ConnectionRefusedError:
        print(f"✗ Connection refused to {socket_path}")
        print("  Make sure jack-core is running first!")
    except KeyboardInterrupt:
        print("\nDisconnecting...")
    finally:
        sock.close()
        print("✓ Disconnected")

if __name__ == '__main__':
    main()
