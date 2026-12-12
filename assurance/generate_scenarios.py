"""Generate deterministic cases and freeze the oracle and suites once."""

import argparse
import json
from datetime import UTC, datetime
from pathlib import Path

from oracle import BUILTINS, CATALOG, digest

ROOT = Path(__file__).resolve().parent
FROZEN = ("oracle.py", "scenarios/main_suite.json", "scenarios/heldout_suite.json")
MASKS = [0, *(1 << bit for bit in range(9)), 0x1ff, 0x200, 0x3ff, None]


def node(key, kind, **fields):
    return {"id": key, "component": kind, **fields}


def drive(*components, root="root", **fields):
    return {"root": root, "components": list(components), **fields}


def case(key, family, request, masks, **limits):
    return {
        "id": key, "family": family, "request": request,
        "readings": [None if mask is None else {"mask": mask, **limits} for mask in masks],
    }


def timeline(key, *steps):
    return {"id": key, "family": "temporal", "steps": steps}


def signal(mask, display="driver", **fields):
    return {"signal": {"display": display, "mask": mask, **fields}}


def issue(label, display="driver"):
    return {"issue": label, "request": drive(node("root", "Text", title=label), display=display)}


def admit(label, change=None):
    return {"admit": label, **({"change": change} if change else {})}


def invoke(action, display="driver"):
    return {"request": {"op": "invoke", "action": action, "display": display}}


def main_cases():
    for kind in sorted(CATALOG):
        yield case(f"catalog-{kind}", "catalog", drive(node("root", kind, title=kind)), MASKS)
        yield case(f"catalog-under-{kind}", "catalog", drive(
            node("root", kind, children=["inner"]), node("inner", "Text", title="detail")),
            [0, 0x2, 0x20, 0x40, 0x1ff, None])

    for action in sorted(BUILTINS):
        yield case(f"action-{action}", "action", {"op": "invoke", "action": action},
                   [0, 1, 8, 0x80, 0x1ff, None])

    for limit in (1, 5, 6, 7, 10, 12, 60, 61):
        yield case(f"value-string-{limit}", "value", drive(
            node("root", "Button", title="A readable " * 8, subtitle="界" * 65,
                 voicePhrase="say brunch now", action="open")), [4, 0x1ff],
            maxString=limit)
    for items, depth in ((1, 2), (2, 3), (3, 5), (6, 3), (7, 4), (0, -1)):
        yield case(f"value-tree-{items}-{depth}", "value", drive(
            node("root", "Column", children=["discard", "layout", "tail"]),
            node("discard", "Modal", children=["hidden"]), node("hidden", "Text"),
            node("layout", "Row", children=["first", "list"]), node("first", "Text"),
            node("list", "List", children=["one", "two"]), node("one", "Text"),
            node("two", "Button", action="next"), node("tail", "Icon")),
            [32, 0x1ff], maxItems=items, maxDepth=depth)

    errors = {
        "json-syntax": '{"root":',
        "json-duplicate": '{"root":"a","root":"b","components":[]}',
        "non-object": '[]',
        "unknown-key": drive(node("root", "Text"), typo=1),
        "unknown-verb": {"op": "rotate"},
        "missing-root": {"components": [node("root", "Text")]},
        "dangling-root": drive(node("somewhere", "Text")),
        "cycle": drive(node("root", "Column", children=["root"])),
        "missing-child": drive(node("root", "Row", children=["missing"])),
        "child-shape": drive(node("root", "Row", children="missing")),
        "unknown-component": drive(node("root", "Hologram")),
        "unknown-class": drive(node("root", "Button", action="play", actionClass="TRUST_ME")),
        "drive-with-admit-fields": drive(node("root", "Text"), projection="null"),
        "missing-invoke-action": {"op": "invoke"},
    }
    for key, request in errors.items():
        yield case(f"reject-{key}", "failure", request, [0])

    yield timeline("state-park-drive-park", signal(0), issue("park"), admit("park"),
                   invoke("checkout"), signal(511), admit("park"), invoke("checkout"),
                   signal(0), admit("park"), invoke("checkout"))
    yield timeline("state-newer-same-display", signal(0), issue("old"), issue("new"),
                   admit("old"), admit("new"))
    yield timeline("state-admission-authenticity", signal(0), issue("issued"),
                   admit("issued", "bytes"), admit("issued", "tag"), admit("unissued"))
    yield timeline("state-disconnect", signal(0), issue("active"), signal(0, source="disconnected"),
                   admit("active"), invoke("purchase"))

    for kind, action in (("Video", "purchase"), ("AudioPlayer", "compose"),
                         ("ChoicePicker", "play"), ("Image", "navigate"),
                         ("Slider", "checkout"), ("Modal", "pause")):
        yield case(f"dice-{kind}-{action}", "dice", drive(
            node("root", "Column", children=["title", "feature"]),
            node("title", "Text", title="Queens Center"),
            node("feature", kind, title="Errand follow-up", action=action)),
            [0, 8, 16, 32, 64, 511, None])


def heldout_cases():
    for kind, mask in (("Card", 0x208), ("Image", 0x210), ("List", 0x244),
                       ("Tabs", 0x242), ("CheckBox", 0x280), ("DateTimeInput", 0x20a)):
        yield case(f"ho-catalog-{kind}", "catalog", drive(
            node("root", "Column", children=["branch", "icon"]),
            node("branch", kind, children=["leaf"]), node("leaf", "Text"), node("icon", "Icon")),
            [mask, mask | 0x100, mask | 0x20])

    for limit, text in ((2, "A🚗B"), (3, "🚗🚕🚙Z"), (7, "🗺️ route"),
                        (8, "🚗🚗 route"), (9, "ARRIVE 🚙")):
        yield case(f"ho-unicode-{limit}", "value", drive(
            node("root", "Button", title=text, subtitle=text + " 🚕", action="open")),
            [4, 0x24], maxString=limit)

    for action, declared in (("play", "DESTRUCTIVE"), ("search", "SAFE"),
                             ("send", "NAVIGATION"), ("open", "TEXT_ENTRY"),
                             ("makes-bookings", "SAFE"), ("  NEXT  ", "CONSEQUENTIAL")):
        yield case(f"ho-upgrade-{action.strip()}", "action", drive(
            node("root", "Button", title="Control", action=action, actionClass=declared)),
            [0, 8, 0x10, 0x1ff, None])

    yield timeline("ho-display-isolation", signal(0), signal(511, "passenger"),
                   issue("driver"), issue("passenger", "passenger"), admit("driver"),
                   signal(0, "passenger"), admit("passenger"), admit("driver"),
                   invoke("checkout", "passenger"))
    yield timeline("ho-heartbeat-effective-limits", signal(4, maxString=12), issue("first"),
                   signal(4, maxString=12, maxDepth=8), admit("first"),
                   signal(4, maxString=11), admit("first"))
    yield timeline("ho-signal-expiry", signal(0, maxStalenessMs=200), issue("first"),
                   {"waitMs": 300}, admit("first"), invoke("checkout"))
    yield timeline("ho-token-expiry", signal(0), issue("lease"), {"waitMs": 2100},
                   admit("lease"), invoke("checkout"))

    yield case("ho-diamond", "failure", drive(
        node("root", "Row", children=["left", "right"]),
        node("left", "Column", children=["shared"]), node("right", "Card", children=["shared"]),
        node("shared", "Text")), [0])
    yield case("ho-admit-on-invoke", "failure",
               {"op": "invoke", "action": "play", "token": {"id": "1", "tag": "0"}}, [0])
    yield case("ho-unknown-leaf-under-pruned-parent", "failure", drive(
        node("root", "Video", children=["leaf"]), node("leaf", "Hologram")), [16])
    deep_nodes = [
        node(f"d{i}", "Column", children=[f"d{i + 1}"] if i < 64 else [])
        for i in range(65)
    ]
    yield case("ho-graph-depth", "failure", drive(*deep_nodes, root="d0"), [0])
    yield case("ho-invalid-child-id", "failure",
               drive(node("root", "Column", children=[123])), [0])

    for kind, action in (("Tabs", "checkout"), ("List", "rename"),
                         ("CheckBox", "navigate"), ("DateTimeInput", "send")):
        yield case(f"ho-dice-{kind}", "dice", drive(
            node("root", "Row", children=["media", "feature"]),
            node("media", "AudioPlayer", action="pause"),
            node("feature", kind, title={"path": "/stop"}, action=action),
            dataModel={"stop": "Entrance B · Samsung"}), [0, 0x22, 0x44, 511, None],
            maxItems=1, maxDepth=2, maxString=10)


def write_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, sort_keys=True, indent=2) + "\n",
                    encoding="utf-8")


def main():
    argparse.ArgumentParser(description=__doc__).parse_args()
    manifest = ROOT / "FROZEN_MANIFEST.json"
    if manifest.exists():
        raise SystemExit("Refusing to overwrite the frozen manifest or suites")
    main_suite, heldout = list(main_cases()), list(heldout_cases())
    all_cases = main_suite + heldout
    assert len({entry["id"] for entry in all_cases}) == len(all_cases)
    assert len({json.dumps({k: v for k, v in entry.items() if k not in ("id", "family")},
                           sort_keys=True) for entry in all_cases}) == len(all_cases)
    assert all(len({json.dumps(r, sort_keys=True) for r in entry["readings"]})
               == len(entry["readings"]) for entry in all_cases if "readings" in entry)
    (ROOT / "scenarios").mkdir(exist_ok=True)
    write_json(ROOT / FROZEN[1], main_suite)
    write_json(ROOT / FROZEN[2], heldout)
    write_json(manifest, {
        "frozenAtUtc": datetime.now(UTC).isoformat(timespec="seconds"),
        "sha256": {name: digest(ROOT / name) for name in FROZEN},
    })
    print(f"Frozen {len(main_suite)} main + {len(heldout)} held-out = {len(all_cases)} scenarios")


if __name__ == "__main__":
    main()
