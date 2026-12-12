"""Transport and admission boundary cases outside the frozen policy suite."""

import json
import socket

from a2ui_client import _read_exact

REQUEST_CAP = 64 * 1024
REPLY_CAP = 256 * 1024


def bound_titles(count, title_bytes):
    return {
        "root": "root",
        "dataModel": {"title": "x" * title_bytes},
        "components": [
            {"id": "root", "component": "Row", "children": [f"t{i}" for i in range(count)]},
            *({"id": f"t{i}", "component": "Text", "title": {"path": "/title"}}
              for i in range(count)),
        ],
    }


def request_frame(daemon, size):
    body = b'{"op":"invoke","action":"open","display":"review-frame"}'
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as conn:
        conn.settimeout(3)
        conn.connect(str(daemon.drive_path))
        frame = size.to_bytes(4, "big")
        if size <= REQUEST_CAP:
            frame += body.ljust(size)
        conn.sendall(frame)
        length = int.from_bytes(_read_exact(conn, 4), "big")
        if not 0 < length <= REPLY_CAP:
            raise RuntimeError(f"Invalid frame length {length}")
        reply = json.loads(_read_exact(conn, length))
        if size > REQUEST_CAP:
            return {"error": reply.get("error", {}).get("message"), "closed": conn.recv(1) == b""}
        return {key: reply.get(key) for key in ("class", "decision")}


def reply_frame(daemon, request, count, title_bytes):
    raw, reply = daemon.request(request)
    if "error" in reply:
        actual = {"error": reply["error"]["message"]}
    else:
        children = reply["projection"]["children"]
        actual = {"children": len(children),
                  "completeTitles": all(node["title"] == "x" * title_bytes for node in children),
                  "nearCap": REPLY_CAP - 8192 < len(raw) <= REPLY_CAP}
    expected = ({"error": "reply exceeds 256KiB"} if count * title_bytes >= REPLY_CAP
                else {"children": count, "completeTitles": True, "nearCap": True})
    return actual, expected


def projection_admit(daemon, token, projection, variant):
    envelope = {"op": "admit", "token": token}
    if variant != "missing":
        envelope["projection"] = {
            "verbatim": projection, "null-field": None, "object-field": {},
        }[variant]
    _, reply = daemon.request(envelope)
    if "error" in reply:
        return {"error": reply["error"]["category"]}
    return {"admit": reply["admit"]}
