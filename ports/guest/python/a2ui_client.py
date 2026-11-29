# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Reference guest SDK (Python): drive client + signal poster over UDS.

Second-language implementation of docs/WIRE-SCHEMA.md v1.0: proves the wire
contract is language-independent (the C++ in ports/ is the embedded shape;
this is the scripting/integration shape AAOS and AGL hosts wrap). Pure
stdlib: socket, struct, json. Used by tests/test_guest_interop.py, which
drives a live a2uid-linux over loopback.
"""
import json
import os
import socket
import struct

FRAME_CAP = 64 * 1024
SIGNAL_CAP = 4 * 1024


def encode_frame(payload: bytes) -> bytes:
    """Length-prefix (u32be) framing. Raises ValueError over the cap."""
    if len(payload) > FRAME_CAP:
        raise ValueError(f"payload {len(payload)} exceeds {FRAME_CAP}")
    return struct.pack(">I", len(payload)) + payload


def decode_length(prefix: bytes) -> int:
    """Decode a 4-byte big-endian length prefix."""
    if len(prefix) != 4:
        raise ValueError("prefix must be 4 bytes")
    (length,) = struct.unpack(">I", prefix)
    return length


def _read_exact(sock: socket.socket, count: int) -> bytes:
    out = b""
    while len(out) < count:
        chunk = sock.recv(count - len(out))
        if not chunk:
            raise ConnectionError("EOF mid-frame")
        out += chunk
    return out


class DriveClient:
    """One drive connection: sequential framed transactions."""

    def __init__(self, socket_path: str, timeout: float = 5.0):
        self._sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self._sock.settimeout(timeout)
        self._sock.connect(socket_path)

    def drive(self, request: dict) -> dict:
        """Send one drive request, return the reply object."""
        self._sock.sendall(encode_frame(json.dumps(request).encode()))
        length = decode_length(_read_exact(self._sock, 4))
        return json.loads(_read_exact(self._sock, length))

    def close(self):
        self._sock.close()

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()


def post_signal(socket_path: str, update: dict, timeout: float = 5.0) -> str:
    """Post one signal update datagram; returns the ack text."""
    payload = json.dumps(update).encode()
    if len(payload) > SIGNAL_CAP:
        raise ValueError(f"update {len(payload)} exceeds {SIGNAL_CAP}")
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    sock.settimeout(timeout)
    try:
        # AF_UNIX datagram clients must bind a pathname to receive the ack.
        own = f"/tmp/a2ui-py-{os.getpid()}-{id(sock) % 100000}.sock"
        try:
            os.unlink(own)
        except FileNotFoundError:
            pass
        sock.bind(own)
        sock.sendto(payload, socket_path)
        ack, _ = sock.recvfrom(512)
        return ack.decode()
    finally:
        sock.close()
        try:
            os.unlink(own)
        except FileNotFoundError:
            pass
