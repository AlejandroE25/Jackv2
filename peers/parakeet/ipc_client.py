"""IPC client for connecting to JACK core via Unix socket with MessagePack protocol."""

import socket
import struct
import msgpack
import uuid
import time
import logging
from typing import Optional, Dict, Any, Callable

logger = logging.getLogger(__name__)


class IPCClient:
    """Client for JACK IPC protocol (Unix socket + MessagePack + length prefix)."""

    def __init__(self, socket_path: str = "/tmp/jack.sock"):
        self.socket_path = socket_path
        self.sock: Optional[socket.socket] = None
        self.buffer = bytearray()
        self.message_handlers: Dict[str, Callable] = {}
        self.peer_id: Optional[str] = None
        self.registered = False

    def connect(self) -> bool:
        """Connect to JACK core Unix socket."""
        try:
            self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self.sock.connect(self.socket_path)
            logger.info(f"Connected to JACK core at {self.socket_path}")
            return True
        except Exception as e:
            logger.error(f"Failed to connect to {self.socket_path}: {e}")
            return False

    def disconnect(self):
        """Close connection."""
        if self.sock:
            self.sock.close()
            self.sock = None
            logger.info("Disconnected from JACK core")

    def send_message(self, msg_type: str, payload: Dict[str, Any]) -> str:
        """Send a message to JACK core.

        Args:
            msg_type: Message type (e.g., "peer_register", "stt_result")
            payload: Message payload dictionary

        Returns:
            Message ID (UUID)
        """
        msg_id = str(uuid.uuid4())
        ts = int(time.time() * 1000)  # milliseconds

        message = {
            'id': msg_id,
            'type': msg_type,
            'ts': ts,
            'payload': payload
        }

        # Encode with MessagePack
        packed = msgpack.packb(message, use_bin_type=True)

        # Send with 4-byte big-endian length prefix
        length = struct.pack('>I', len(packed))

        try:
            self.sock.sendall(length + packed)
            logger.debug(f"Sent message: type={msg_type}, id={msg_id}")
            return msg_id
        except Exception as e:
            logger.error(f"Failed to send message: {e}")
            raise

    def receive_message(self) -> Optional[Dict[str, Any]]:
        """Receive one message from socket (blocking).

        Returns:
            Decoded message dictionary or None if disconnected
        """
        try:
            # Read 4-byte length prefix
            while len(self.buffer) < 4:
                chunk = self.sock.recv(4096)
                if not chunk:
                    logger.info("Connection closed by server")
                    return None
                self.buffer.extend(chunk)

            # Parse length
            length = struct.unpack('>I', self.buffer[:4])[0]

            # Read message body
            while len(self.buffer) < 4 + length:
                chunk = self.sock.recv(4096)
                if not chunk:
                    logger.info("Connection closed by server")
                    return None
                self.buffer.extend(chunk)

            # Extract and decode message
            message_bytes = bytes(self.buffer[4:4+length])
            self.buffer = self.buffer[4+length:]  # Remove processed message

            message = msgpack.unpackb(message_bytes, raw=False)
            logger.debug(f"Received message: type={message.get('type')}, id={message.get('id')}")
            return message

        except Exception as e:
            logger.error(f"Failed to receive message: {e}")
            return None

    def register(self, name: str, capabilities: list[str]) -> bool:
        """Register as a peer with JACK core.

        Args:
            name: Peer name (e.g., "parakeet")
            capabilities: List of message types this peer can handle

        Returns:
            True if registration successful
        """
        logger.info(f"Registering peer: {name} with capabilities: {capabilities}")

        # Send peer_register message
        self.send_message("peer_register", {
            "name": name,
            "capabilities": capabilities
        })

        # Wait for peer_ready response
        response = self.receive_message()

        if response and response.get('type') == 'peer_ready':
            self.peer_id = response.get('payload', {}).get('peer_id')
            self.registered = True
            logger.info(f"Registered successfully with peer_id: {self.peer_id}")
            return True
        else:
            logger.error(f"Registration failed: unexpected response {response}")
            return False

    def on_message(self, msg_type: str, handler: Callable[[Dict[str, Any]], None]):
        """Register a message handler.

        Args:
            msg_type: Message type to handle
            handler: Callback function that takes message dict
        """
        self.message_handlers[msg_type] = handler

    def run(self):
        """Main message loop - receive and dispatch messages."""
        logger.info("Starting message loop")

        try:
            while True:
                message = self.receive_message()

                if message is None:
                    logger.info("Message loop ended (connection closed)")
                    break

                msg_type = message.get('type')

                # Dispatch to handler
                if msg_type in self.message_handlers:
                    try:
                        self.message_handlers[msg_type](message)
                    except Exception as e:
                        logger.error(f"Error handling message {msg_type}: {e}", exc_info=True)
                else:
                    logger.warning(f"No handler for message type: {msg_type}")

        except KeyboardInterrupt:
            logger.info("Interrupted by user")
        except Exception as e:
            logger.error(f"Error in message loop: {e}", exc_info=True)
        finally:
            self.disconnect()
