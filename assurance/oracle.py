"""Executable expectations for Dart's automotive contract, not a reference backend.

Catalog: aaos-car-libs/a2ui-automotive/conformance/automotive.yaml.
Authority and admission: docs/WIRE-SCHEMA.md and schemas/action-classes-v1.json.
Portable display strings use Unicode scalar units here; the catalog contract
does not specify a Unicode unit, so the report treats that difference as parity
evidence, not a demonstrated contract violation.
"""

import hashlib
import json

CATALOG = frozenset(
    "Text Image Icon Video AudioPlayer Row Column List Card Tabs Modal Divider Button "
    "TextField CheckBox ChoicePicker Slider DateTimeInput".split()
)
GLANCEABLE = frozenset("Text Icon Row Column Divider Button".split())
LAYOUT = frozenset(("Row", "Column", "Divider"))
TYPE_DENIALS = {
    0x002: "TextField ChoicePicker",
    0x008: "TextField DateTimeInput",
    0x010: "Video",
    0x020: "Video Tabs Modal",
    0x040: "TextField CheckBox ChoicePicker Slider DateTimeInput",
}
CLASSES = (
    "SAFE", "NAVIGATION", "TEXT_ENTRY", "CONSEQUENTIAL", "DESTRUCTIVE",
)
BUILTINS = {
    name: cls
    for cls, names in zip(CLASSES, (
        "play pause stop resume next previous skip dismiss close scroll mute unmute",
        "open back navigate select expand collapse",
        "search compose edit rename",
        "send call purchase buy share post subscribe checkout",
        "delete remove erase clear unsubscribe reset",
    ), strict=True)
    for name in names.split()
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class Reject(ValueError):
    pass


def _require(condition, category="malformed"):
    if not condition:
        raise Reject(category)


def strict_json(text):
    def object_pairs(pairs):
        result = dict(pairs)
        _require(len(result) == len(pairs))
        return result

    def nonfinite(_):
        raise Reject("malformed")

    try:
        return json.loads(text, object_pairs_hook=object_pairs, parse_constant=nonfinite)
    except (json.JSONDecodeError, UnicodeError, RecursionError) as exc:
        raise Reject("malformed") from exc


def allowed_types(mask, trusted):
    if not trusted or mask & 0x1ff == 0x1ff:
        return GLANCEABLE
    denied = {kind for bit, types in TYPE_DENIALS.items() if mask & bit for kind in types.split()}
    return CATALOG - denied


def budgets(reading):
    if reading is None:
        return (60, 6, 2)
    mask = reading["mask"]
    return tuple(
        max_positive(reading.get(key), default) if mask & bit else None
        for key, default, bit in (("maxString", 60, 4), ("maxItems", 6, 32), ("maxDepth", 2, 32))
    )


def max_positive(value, fallback):
    return value if value is not None and value > 0 else fallback


def action_verdict(name, declared, reading, profile):
    fallback = "CONSEQUENTIAL" if profile == "aaos-model" else "DESTRUCTIVE"
    owned = BUILTINS.get(name.strip(" \t\r\n").lower(), fallback)
    cls = max((owned, declared or owned), key=CLASSES.index)
    if reading is None:
        mask = 0x1ff
    else:
        mask = reading["mask"]
    if CLASSES.index(cls) >= 3:
        return cls, "REFUSE" if mask else "CONFIRM"
    return cls, "REFUSE" if cls == "TEXT_ENTRY" and mask & 8 else "ALLOW"


def _resolved(value, model):
    if isinstance(value, dict) and isinstance(value.get("path"), str):
        path = value["path"]
        if not path.startswith("/"):
            return None
        value = model
        for part in path[1:].split("/"):
            if not isinstance(value, dict):
                return None
            value = value.get(part.replace("~1", "/").replace("~0", "~"))
    if value is None or isinstance(value, str):
        return value
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"))


def _project(request):
    _require(isinstance(request.get("root"), str) and isinstance(request.get("components"), list))
    catalog = request.get("catalogId", "automotive")
    _require(catalog in (None, "automotive"), "catalog")
    model = request.get("dataModel", {})
    _require(isinstance(model, dict))
    entries = {}
    for component in request["components"]:
        _require(isinstance(component, dict))
        _require(all(isinstance(component.get(key), str) for key in ("id", "component")))
        _require(component["component"] in CATALOG, "catalog")
        _require(component.get("@catalogId", catalog) == "automotive", "catalog")
        entries.setdefault(component["id"], {}).update(component)
    visited = set()

    def walk(key, depth):
        _require(key in entries and key not in visited and depth <= 64 and len(visited) < 1000,
                 "integrity")
        visited.add(key)
        component = entries[key]
        result = {"id": key, "type": component["component"]}
        for field in ("title", "subtitle", "action", "voicePhrase"):
            value = _resolved(component.get(field), model)
            if value is not None:
                result[field] = value
        if (declared := component.get("actionClass")) is not None:
            _require(isinstance(declared, str) and declared.strip() in CLASSES)
            result["actionClass"] = declared.strip()
        children = component.get("children", [])
        _require(isinstance(children, list) and all(isinstance(child, str) for child in children))
        result["children"] = [walk(child, depth + 1) for child in children]
        return result

    return walk(request["root"], 1)


def _truncate(value, limit):
    if limit is None or len(value) <= limit:
        return value
    return value[:limit - 1] + "…" if limit else ""


def _visible(root, reading):
    allowed = allowed_types(0 if reading is None else reading["mask"], reading is not None)
    max_string, max_items, max_depth = budgets(reading)
    spent = 0

    def walk(node, depth):
        nonlocal spent
        if node["type"] not in allowed or (max_depth is not None and depth > max_depth):
            return None
        if node["type"] not in LAYOUT:
            if max_items is not None and spent >= max_items:
                return None
            spent += 1
        result = dict(node)
        for field in ("title", "subtitle"):
            if field in node:
                result[field] = _truncate(node[field], max_string)
        if max_string is not None:
            if "action" in node:
                phrase = node.get("voicePhrase", node.get("title"))
                if phrase is not None:
                    result["voicePhrase"] = _truncate(phrase, max(0, max_string - 6))
            elif "voicePhrase" in node:
                result["voicePhrase"] = _truncate(node["voicePhrase"], max_string)
        result["children"] = [
            visible for child in node["children"] if (visible := walk(child, depth + 1)) is not None
        ]
        return result

    return walk(root, 1)


def evaluate(request, reading, profile):
    """Evaluate drive/invoke or their shared shape errors for one display reading."""
    try:
        if isinstance(request, str):
            request = strict_json(request)
        _require(isinstance(request, dict))
        _require(set(request) <= {
            "op", "surfaceId", "version", "catalogId", "components", "dataModel", "root",
            "display", "action", "token", "projection",
        })
        _require(not ({"token", "projection"} & request.keys()))
        op = request.get("op", "drive")
        _require(op in ("drive", "invoke"))
        if op == "invoke":
            _require(isinstance(request.get("action"), str))
            cls, decision = action_verdict(request["action"], None, reading, profile)
            return {"class": cls, "decision": decision}
        _require(request.get("version", "1.0") in ("1.0", "v0.9"))
        root = _project(request)
        tree = _visible(root, reading)
        decisions, classes = {}, {}

        def collect(node):
            if node is not None:
                if "action" in node:
                    cls, decision = action_verdict(
                        node["action"], node.get("actionClass"), reading, profile)
                    classes[node["id"]], decisions[node["id"]] = cls, decision
                for child in node["children"]:
                    collect(child)

        collect(tree)
        return {"projection": tree, "classes": classes, "decisions": decisions}
    except Reject as exc:
        return {"error": str(exc)}


class AdmissionOracle:
    """Display state machine with a logical clock, independent of daemon tokens."""

    def __init__(self, bound):
        self.bound = bound
        self.now = 0
        self.displays = {}
        self.issued = {}
        self.latest = {}

    def reading(self, display):
        reading, expiry, _ = self.displays.get(display, (None, None, 0))
        return reading if expiry is not None and self.now <= expiry else None

    def revision(self, display):
        return (self.displays.get(display, (None, None, 0))[2],
                self.reading(display) is not None)

    def signal(self, display, reading):
        previous = self.reading(display)
        trusted = reading if reading.get("source", "delivered") == "delivered" else None
        before = None if previous is None else (previous["mask"], budgets(previous))
        after = None if trusted is None else (trusted["mask"], budgets(trusted))
        revision, _ = self.revision(display)
        expiry = self.now + (reading.get("maxStalenessMs") or 30_000)
        self.displays[display] = (trusted, expiry, revision + (before != after))

    def issue(self, display, label):
        self.issued[label] = (display, self.revision(display), self.now)
        self.latest[display] = label
        labels = [key for key, record in self.issued.items() if record[0] == display]
        if len(labels) > 64:
            del self.issued[labels[0]]

    def admit(self, label, *, tag_matches=True, bytes_match=True):
        if label not in self.issued:
            return "unsigned-projection"
        if not tag_matches or not bytes_match:
            return "projection-tampered"
        display, issued_revision, issued_time = self.issued[label]
        if self.bound and (self.latest[display] != label
                           or self.revision(display) != issued_revision
                           or self.now - issued_time >= 2000):
            return "superseded-state"
        return "allow"
