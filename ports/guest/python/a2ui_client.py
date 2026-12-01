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
import shutil
import socket
import struct
import tempfile

FRAME_CAP = 64 * 1024
REPLY_CAP = 256 * 1024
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

    def __init__(self, sock: socket.socket):
        self._sock = sock

    @classmethod
    def unix(cls, socket_path: str, timeout: float = 5.0):
        """Connect over a Unix-domain stream socket."""
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.settimeout(timeout)
        sock.connect(socket_path)
        return cls(sock)

    @classmethod
    def tcp(cls, host: str, port: int, timeout: float = 5.0):
        """Connect over TCP (demo seam: 127.0.0.1 only, no auth)."""
        sock = socket.create_connection((host, port), timeout=timeout)
        sock.settimeout(timeout)
        return cls(sock)

    def transact_raw(self, request: dict) -> bytes:
        """Send one framed request, return the raw reply bytes (needed to
        forward the projection substring verbatim for admission)."""
        self._sock.sendall(encode_frame(json.dumps(request).encode()))
        length = decode_length(_read_exact(self._sock, 4))
        if length > REPLY_CAP:
            raise ConnectionError(f"reply prefix {length} exceeds {REPLY_CAP}")
        out = b""
        while len(out) < length:
            chunk = self._sock.recv(length - len(out))
            if not chunk:
                raise ConnectionError("EOF mid-frame")
            out += chunk
        return out

    def transact(self, request: dict) -> dict:
        """Send one framed request, return the reply object."""
        return json.loads(self.transact_raw(request))

    def drive(self, request: dict) -> dict:
        """Send one drive request, return the reply object."""
        return self.transact(request)

    def admit(self, token: dict, projection_bytes: str) -> dict:
        """Ask the daemon to admit a (token, verbatim-bytes) pair."""
        return self.transact({"op": "admit", "token": token,
                              "projection": projection_bytes})

    def invoke(self, action: str, display: str = "driver") -> dict:
        """Ask the daemon what an action would decide, without a surface."""
        return self.transact({"op": "invoke", "action": action,
                              "display": display})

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
    # Fresh mkdtemp 0700 dir per call (not a predictable pid path + unlink):
    # no symlink race, nothing to guess.
    own_dir = tempfile.mkdtemp(prefix="a2ui-py-")
    try:
        sock.bind(os.path.join(own_dir, "sock"))
        sock.sendto(payload, socket_path)
        ack, _ = sock.recvfrom(512)
        return ack.decode()
    finally:
        sock.close()
        shutil.rmtree(own_dir, ignore_errors=True)


def extract_verbatim_projection(reply: bytes) -> str:
    """Extract the projection SUBSTRING from raw reply bytes verbatim (never
    re-encode: any re-serialization fails admission as tampered)."""
    text = reply.decode()
    start = text.index('"projection":') + len('"projection":')
    while text[start] == " ":
        start += 1
    if text[start] not in "{[":
        raise ValueError("no projection value in reply")
    depth, in_string, escaped, i = 0, False, False, start
    while i < len(text):
        char = text[i]
        if in_string:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                in_string = False
        elif char == '"':
            in_string = True
        elif char in "{[":
            depth += 1
        elif char in "}]":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
        i += 1
    raise ValueError("unterminated projection value in reply")
