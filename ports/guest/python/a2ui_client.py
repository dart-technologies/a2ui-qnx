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
import re
import shutil
import socket
import struct
import tempfile
from json.decoder import scanstring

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
        return self._exchange(request)[0]

    def _exchange(self, request: dict) -> tuple[bytes, dict]:
        frame = encode_frame(json.dumps(request).encode())
        try:
            self._sock.sendall(frame)
            length = decode_length(_read_exact(self._sock, 4))
            if length > REPLY_CAP:
                raise ConnectionError(f"reply prefix {length} exceeds {REPLY_CAP}")
            raw = _read_exact(self._sock, length)
            parsed = json.loads(raw.decode("utf-8"), parse_constant=_invalid_constant)
            if not isinstance(parsed, dict):
                raise ValueError("reply is not a JSON object")
            return raw, parsed
        except (OSError, ValueError, RecursionError):
            self.close()
            raise

    def transact(self, request: dict) -> dict:
        """Send one framed request, return the reply object."""
        return self._exchange(request)[1]

    def drive(self, request: dict) -> dict:
        """Send one drive request, return the reply object."""
        return self.transact(request)

    def admit(self, token: dict, projection_bytes: str,
              display: str = None) -> dict:
        """Ask the daemon to admit a (v2 token, verbatim-bytes) pair."""
        req = {"op": "admit", "token": token, "projection": projection_bytes}
        if display is not None:
            req["display"] = display
        return self.transact(req)

    def invoke(self, action: str, display: str = "driver") -> dict:
        """Ask the daemon what an action would decide, without a surface."""
        return self.transact({"op": "invoke", "action": action,
                              "display": display})

    def execute(self, action: str, action_token: dict,
                display: str = "driver") -> dict:
        """Consume a single-use v2 actionToken for consequential action execution."""
        return self.transact({"op": "execute", "display": display,
                              "action": action, "actionToken": action_token})

    def close(self):
        self._sock.close()

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()


def post_signal(socket_path: str, update: dict, timeout: float = 5.0) -> str:
    """Send one owner-only signal datagram and return its reply text."""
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
        ack, _ = sock.recvfrom(REPLY_CAP)
        return ack.decode()
    finally:
        sock.close()
        shutil.rmtree(own_dir, ignore_errors=True)


def extract_verbatim_projection(reply: bytes) -> str:
    """Return the unique top-level projection object or array verbatim.

    Raise ValueError if the reply is malformed or the projection is missing,
    ambiguous, or not an object or array.
    """
    if len(reply) > REPLY_CAP:
        raise ValueError("projection reply exceeds reply cap")
    return _ProjectionReader(reply.decode("utf-8")).read()


def _invalid_constant(value: str):
    raise ValueError(f"invalid JSON constant: {value}")


class _ProjectionReader:
    _SPACE = re.compile(r"[ \t\r\n]*")
    _SCALAR = re.compile(r"true|false|null|-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?")

    def __init__(self, text: str):
        self.text = text
        self.pos = 0

    def read(self) -> str:
        self._require("{")
        projection = None
        if not self._take("}"):
            while True:
                name = self._read_name()
                value = self._peek()
                start = self.pos
                self._skip_value()
                if name == "projection":
                    if projection is not None:
                        raise ValueError("duplicate projection in reply")
                    if value not in ("{", "["):
                        raise ValueError("projection is not an object or array")
                    projection = self.text[start:self.pos]
                if not self._take(","):
                    break
            self._require("}")
        if self._peek():
            raise ValueError("trailing data after reply object")
        if projection is None:
            raise ValueError("no projection value in reply")
        return projection

    def _skip_value(self):
        containers = []
        while True:
            token = self._peek()
            if token in ("{", "["):
                self.pos += 1
                end = "}" if token == "{" else "]"
                if not self._take(end):
                    containers.append(end)
                    if end == "}":
                        self._read_name()
                    continue
            elif token == '"':
                self._read_string()
            else:
                scalar = self._SCALAR.match(self.text, self.pos)
                if not scalar:
                    raise ValueError("expected JSON value")
                self.pos = scalar.end()

            while containers and self._take(containers[-1]):
                containers.pop()
            if not containers:
                return
            self._require(",")
            if containers[-1] == "}":
                self._read_name()

    def _read_name(self) -> str:
        name = self._read_string()
        self._require(":")
        return name

    def _read_string(self) -> str:
        self._require('"')
        value, self.pos = scanstring(self.text, self.pos)
        return value

    def _peek(self) -> str:
        self.pos = self._SPACE.match(self.text, self.pos).end()
        return self.text[self.pos:self.pos + 1]

    def _take(self, token: str) -> bool:
        if self._peek() != token:
            return False
        self.pos += 1
        return True

    def _require(self, token: str):
        if not self._take(token):
            raise ValueError(f"expected {token!r} in JSON reply")
