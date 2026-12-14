# Copyright (C) 2026 Dart Technologies
# Licensed under the Apache License, Version 2.0.
"""DICE live voice: POST /v1/dice turns one utterance into {speech, proposal}.

The model fills a small answer schema (hero, tiles, groups, checklist, buttons); the gateway,
not the model, writes the ids and the A2UI drive proposal Host B feeds to PolicyRenderGate, so a
live answer can only use the shared DICE catalog: root Column, Text hero (survives driving), Card
tiles, read-only List/Row groups, CheckBox checklist, Button actions, navigation-class actions
only, under 4 KiB, no images or styling. Only a recorded beat may name a host-owned chapter. The three recorded beats are answered from bundled data before any model is asked;
other prompts race the realtime profile of every configured provider and the first valid answer
wins. Nothing here is a policy decision: a2uid still admits, prunes and authorizes on Host B.
"""

from __future__ import annotations

import concurrent.futures
import difflib
import hashlib
import json
import pathlib
import re
import time
from typing import Any

from . import contract

SCHEMA = "dice.voice.v1"
DATA = contract.ROOT / "a2ui-automotive" / "botopia" / "dice-voice.json"
SURFACE_ID = "dice-errand"
MAX_PROPOSAL_BYTES = 4096
MAX_UTTERANCE_CHARS = 400
MAX_HISTORY = 4
MAX_TILES, MAX_CHECKS, MAX_BUTTONS = 6, 5, 2
MAX_GROUPS, MAX_ROWS = 2, 3
CHAPTERS = ("route", "arrival", "charge")
KINDS = ("route", "dinner", "coffee", "store", "parking", "walk", "checklist", "charging",
         "weather", "info")
ACTIONS = ("", "navigate", "open", "select")
BEAT_MATCH = 0.82
WORD_MATCH = 0.7
# Words a re-phrasing adds without changing the question ("we are" for "we're", "umm").
_FILLER = frozenset(["a", "am", "an", "and", "are", "can", "could", "do", "does", "have", "i",
                     "is", "it", "just", "not", "of", "please", "so", "the", "to", "we", "will",
                     "would", "you"])
_HESITATION = re.compile(r"^(?:u+[hm]+|h+m+|e+r+m*|a+h+|o+h+)$")
DEFAULT_DEADLINE_MS = 6000
LIVE_MAX_TOKENS = 1200
_WORD = re.compile(r"\berrand(s)?\b", re.IGNORECASE)
_QUALIFIER = re.compile(
    r"\b(?:no|not|never|without|neither|nor|cannot|\w+n['’]t|if|unless|except|only|"
    r"maybe|might|may|could|uncertain|unconfirmed|unverified|unknown|unable|"
    r"pending|assuming|apparently|probably|possibly|estimat\w*|preview|sample|"
    r"subject to|as of|depends on|outdated|stale)\b", re.IGNORECASE)
_WORD_END = re.compile(r"\S+(?=\s|$)")
_NORMAL = re.compile(r"[^a-z0-9 ]+")


def _text(_limit: int) -> dict:
    return {"type": "string"}  # Only keywords every vendor enforces; compose() clips lengths.


_TILE = {"type": "object", "additionalProperties": False,
         "required": ["kind", "title", "subtitle", "action"],
         "properties": {"kind": {"type": "string", "enum": list(KINDS)}, "title": _text(32),
                        "subtitle": _text(48), "action": {"type": "string", "enum": list(ACTIONS)}}}
_ROW = {"type": "object", "additionalProperties": False, "required": ["title", "subtitle"],
        "properties": {"title": _text(32), "subtitle": _text(48)}}
_GROUP = {"type": "object", "additionalProperties": False, "required": ["kind", "title", "rows"],
          "properties": {"kind": {"type": "string", "enum": list(KINDS)}, "title": _text(32),
                         "rows": {"type": "array", "items": _ROW}}}
ANSWER_SCHEMA = {
    "type": "object", "additionalProperties": False,
    "required": ["speech", "hero", "next", "tiles", "groups", "checklist", "buttons"],
    "properties": {
        "speech": _text(200),
        "hero": {"type": "object", "additionalProperties": False, "required": ["title", "subtitle"],
                 "properties": {"title": _text(40), "subtitle": _text(56)}},
        "next": _text(56),
        "tiles": {"type": "array", "items": _TILE},
        "groups": {"type": "array", "items": _GROUP},
        "checklist": {"type": "array", "items": {
            "type": "object", "additionalProperties": False, "required": ["title"],
            "properties": {"title": _text(32)}}},
        "buttons": {"type": "array", "items": {
            "type": "object", "additionalProperties": False, "required": ["title", "action"],
            "properties": {"title": _text(24),
                           "action": {"type": "string", "enum": list(ACTIONS[1:])}}}},
    },
}


class DiceError(Exception):
    def __init__(self, code: str, detail: str | None = None):
        super().__init__(code)
        self.code, self.detail = code, detail


def load_data(path: pathlib.Path = DATA) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def normalize(utterance: str) -> str:
    said = utterance.lower().replace("'", "").replace("\u2019", "").replace("\u2018", "")
    return " ".join(_NORMAL.sub(" ", said).split())


def match_beat(data: dict, utterance: str) -> dict | None:
    """The recorded beat this utterance is, allowing for speech-to-text drift."""
    said = normalize(utterance)
    best, score = None, 0.0
    for beat in data["beats"]:
        ratio = difflib.SequenceMatcher(None, said, normalize(beat["utterance"])).ratio()
        if ratio > score:
            best, score = beat, ratio
    if score < BEAT_MATCH:
        return None
    # Drift garbles words; it does not swap them. A word the beat never says (Apple for
    # Samsung) is a different question and goes to the model.
    known = normalize(best["utterance"]).split()
    for word in said.split():
        if len(word) <= 2 or word in _FILLER or _HESITATION.match(word):
            continue
        if not difflib.get_close_matches(word, known, n=1, cutoff=WORD_MATCH):
            return None
    return best


def _clean(value: str, limit: int) -> str:
    value = " ".join(_WORD.sub(lambda m: "stops" if m.group(1) else "trip", value or "").split())
    if len(value) <= limit:
        return value
    # A later qualifier can scope an earlier clause, even across punctuation.
    if _QUALIFIER.search(value):
        return ""
    end = 0
    for word in _WORD_END.finditer(value):
        if word.end() >= limit:
            break
        end = word.end()
    return value[:end].rstrip(" ,;:") + "…" if end else ""


def _preview(subtitle: str) -> str:
    return subtitle if "preview" in subtitle.lower() else (
        f"{subtitle} · preview" if subtitle else "Preview")


def compose(answer: dict, chapter: str | None = None) -> tuple[str, dict]:
    """Validated answer -> (speech, drive proposal). Ids are the catalog's artwork keys.

    chapter is for recorded beats only: Host B expands it into its own chapter tree."""
    answer = {"groups": [], **answer}
    errors = sorted(contract._validator(ANSWER_SCHEMA).iter_errors(answer), key=str)
    if errors or (chapter is not None and chapter not in CHAPTERS):
        raise DiceError("refusal", "answer_schema")
    speech = _clean(answer["speech"], 200)
    hero = answer["hero"]
    title = _clean(hero["title"], 40)
    if not title or not speech:
        raise DiceError("refusal", "empty_answer")
    # Each block is one root child plus the nodes it owns, so trimming never orphans a Row.
    blocks = [[{"id": "route-hero", "component": "Text", "title": title,
                "subtitle": _preview(_clean(hero["subtitle"], 56))}]]
    next_line = _clean(answer["next"], 56)
    if next_line:
        blocks.append([{"id": "route-next", "component": "Text", "title": next_line}])
    counts: dict[str, int] = {}
    for tile in answer["tiles"][:MAX_TILES]:
        counts[tile["kind"]] = counts.get(tile["kind"], 0) + 1
        node = {"id": f"tile-{tile['kind']}-{counts[tile['kind']]}", "component": "Card",
                "title": _clean(tile["title"], 32), "subtitle": _clean(tile["subtitle"], 48)}
        if tile["action"]:
            node["action"] = tile["action"]
        blocks.append([node])
    lists: dict[str, int] = {}
    for group in answer["groups"][:MAX_GROUPS]:
        if not group["rows"]:
            continue
        kind = group["kind"]
        lists[kind] = lists.get(kind, 0) + 1
        g = lists[kind]
        rows = [{"id": f"row-{kind}-{g}-{n}", "component": "Row",
                 "title": _clean(row["title"], 32), "subtitle": _clean(row["subtitle"], 48)}
                for n, row in enumerate(group["rows"][:MAX_ROWS], 1)]
        blocks.append([{"id": f"list-{kind}-{g}", "component": "List",
                        "title": _clean(group["title"], 32),
                        "children": [r["id"] for r in rows]}, *rows])
    for n, item in enumerate(answer["checklist"][:MAX_CHECKS], 1):
        blocks.append([{"id": f"check-{n}", "component": "CheckBox",
                        "title": _clean(item["title"], 32)}])
    for n, button in enumerate(answer["buttons"][:MAX_BUTTONS], 1):
        blocks.append([{"id": f"action-{n}", "component": "Button",
                        "title": _clean(button["title"], 24), "action": button["action"]}])
    proposal = _proposal(blocks, chapter)
    while len(contract.compact(proposal)) > MAX_PROPOSAL_BYTES and len(blocks) > 1:
        blocks.pop()  # Drop trailing blocks; the hero always stays.
        proposal = _proposal(blocks, chapter)
    return speech, proposal


def _proposal(blocks: list[list[dict]], chapter: str | None = None) -> dict:
    root = {"id": "root", "component": "Column", "children": [b[0]["id"] for b in blocks]}
    proposal = {"op": "drive", "surfaceId": SURFACE_ID, "version": "1.0", "catalogId": "automotive",
                "display": "driver", "root": "root",
                "components": [root, *(node for block in blocks for node in block)],
                "dataModel": {}}
    if chapter:
        proposal["chapter"] = chapter
    return proposal


SYSTEM = """You are DICE, the in-car voice concierge on an Android Automotive head unit. Answer the \
driver in one or two short spoken sentences (speech) and compose the screen from a fixed tile \
catalog. Sound like a calm, competent human concierge: no filler, no lists in speech, never \
read the tiles aloud verbatim, never say "errand".

Screen (the app draws artwork per tile kind; you only write words):
- hero: the single most useful line (title, like "Queens Center · 35 min") with a short subtitle. \
It is the only thing that stays visible while the car is moving, so put the essential fact there.
- next: optional one-line detail under the hero, shown only when parked ("" for none).
- tiles: up to 6 cards shown when parked, as a tile grid; kind is one of route, dinner, coffee, \
store, parking, walk, checklist, charging, weather, info. Short titles (<= 3 words) and \
subtitles with the concrete numbers. Use action navigate to route there, select to pick an \
option, open to show detail, "" for none.
- groups: up to 2 lists shown when parked, each with a kind, a short title and up to 3 rows \
(title and subtitle), for several options of one kind such as chargers or coffee spots; use a \
group instead of one tile per option (empty otherwise).
- checklist: items the driver asked to remember (empty otherwise).
- buttons: at most 2 primary actions (navigate, open or select).

Facts: use only the bundled preview trip below and what the driver says. It is sample data, \
not live traffic: never claim live conditions, prices or availability you were not given. If \
asked for something outside it, give a helpful generic answer, say it is a preview, and keep \
the hero on the trip. Driving status is in the request; while moving keep speech under 15 words."""


def build_prompt(data: dict, utterance: str, display: dict, history: list[dict]) -> tuple[str, str]:
    mask = display.get("activeRestrictions")
    unknown = display.get("trustworthy") is not True or type(mask) is not int or mask < 0
    vehicle = ("state unknown. Apply moving-state limits." if unknown else
               "moving, restrictions active." if mask else "parked.")
    lines = ["Bundled preview trip (sample data):", contract.canonical(data["trip"]).decode(),
             "Vehicle: " + vehicle]
    if unknown or mask:
        lines.append("Use only the hero on screen and keep speech to 15 words or fewer.")
    for turn in history[-MAX_HISTORY:]:
        lines.append(f"Earlier driver: {turn.get('utterance', '')[:MAX_UTTERANCE_CHARS]}")
        lines.append(f"Earlier you said: {turn.get('speech', '')[:200]}")
    lines.append(f"Driver says: {utterance}")
    return SYSTEM, "\n".join(lines)


class Dice:
    """One /v1/dice turn: beat, then exact cache, then a live provider race."""

    def __init__(self, gateway, data: dict | None = None, providers: list[str] | None = None,
                 deadline_ms: int | None = None, models: dict | None = None):
        self.gateway = gateway
        self.data = data or load_data()
        live = self.data.get("live", {})
        # An explicit --dice-providers wins and races those providers' own realtime models.
        self.providers = providers or live.get("providers")
        self.models = models if models is not None else ({} if providers else live.get("models", {}))
        self.deadline_ms = deadline_ms or live.get("deadlineMs") or DEFAULT_DEADLINE_MS
        self.cache_dir = gateway.cache.root / "dice"
        self._pool = concurrent.futures.ThreadPoolExecutor(max_workers=8,
                                                           thread_name_prefix="dice-vendor")
        # Composed once at start: a bad beat fails here, and a beat turn is a dict lookup.
        self._beats = {b["id"]: compose(
            {"speech": b["speech"], **{k: v for k, v in b["answer"].items() if k != "chapter"}},
            b["answer"].get("chapter")) for b in self.data["beats"]}

    def configured_providers(self) -> list[str]:
        names = self.providers or list(self.gateway.config["providers"])
        return [p for p in names if p in self.gateway.config["providers"]
                and "realtime_low_latency" in self.gateway.config["providers"][p]["profiles"]]

    def live_providers(self) -> list[str]:
        """Raceable: keyed API or a logged-in CLI. A CLI answers per turn like any provider;
        its startup latency is part of what the deadline measures."""
        return [p for p in self.configured_providers() if self.gateway.transport(p) in ("api", "cli")]

    def handle(self, request: Any) -> tuple[int, dict]:
        started = time.monotonic()
        try:
            body = self._turn(self._parse(request), started)
            return 200, body
        except DiceError as error:
            status = {"bad_request": 400, "timeout": 504, "provider_unconfigured": 503}.get(
                error.code, 502)
            return status, {"schema": SCHEMA, "error": error.code, "detail": error.detail,
                            "speech": _FALLBACK_SPEECH.get(error.code, _FALLBACK_SPEECH["*"]),
                            "latencyMs": _ms(started)}
        except Exception as error:  # noqa: BLE001 - never a traceback or vendor text.
            return 500, {"schema": SCHEMA, "error": "internal", "detail": type(error).__name__,
                         "speech": _FALLBACK_SPEECH["*"], "latencyMs": _ms(started)}

    def _parse(self, request: Any) -> dict:
        if not isinstance(request, dict) or request.get("schema") != SCHEMA:
            raise DiceError("bad_request", "schema")
        utterance = request.get("utterance")
        if not isinstance(utterance, str) or not utterance.strip() \
                or len(utterance) > MAX_UTTERANCE_CHARS:
            raise DiceError("bad_request", "utterance")
        display = request.get("display") or {}
        history = request.get("history") or []
        if not isinstance(display, dict) or not isinstance(history, list):
            raise DiceError("bad_request", "shape")
        mode = request.get("mode", "auto")
        if mode not in ("auto", "cached", "live"):
            raise DiceError("bad_request", "mode")
        return {"utterance": utterance.strip(), "display": display,
                "history": [h for h in history if isinstance(h, dict)][-MAX_HISTORY:],
                "mode": mode, "turnId": str(request.get("turnId", ""))[:64]}

    def _turn(self, turn: dict, started: float) -> dict:
        if turn["mode"] != "live":
            beat = match_beat(self.data, turn["utterance"])
            if beat is not None:
                speech, proposal = self._beats[beat["id"]]
                return self._reply(turn, started, "beat", speech, proposal, beat=beat["id"])
        system, user = build_prompt(self.data, turn["utterance"], turn["display"],
                                    turn["history"])
        models = ",".join(f"{p}:{self._model(p)}" for p in sorted(self.configured_providers()))
        key = hashlib.sha256((models + "\0" + system + "\0" + user).encode()).hexdigest()
        hit = self._cache_get(key)
        if hit is not None and turn["mode"] != "live":
            return self._reply(turn, started, "cache", hit["speech"], hit["proposal"],
                               provider=hit.get("provider"), model=hit.get("model"))
        if turn["mode"] == "cached" or self.gateway.offline:
            raise DiceError("cache_miss", "offline")
        provider, model, speech, proposal = self._race(system, user)
        self._cache_put(key, {"speech": speech, "proposal": proposal, "provider": provider,
                              "model": model})
        return self._reply(turn, started, "live", speech, proposal, provider=provider, model=model)

    def _race(self, system: str, user: str) -> tuple[str, str, str, dict]:
        providers = self.live_providers()
        if not providers:
            raise DiceError("provider_unconfigured", "no_realtime_key")
        futures = {self._pool.submit(self._ask, p, system, user): p for p in providers}
        failures = []
        try:
            for future in concurrent.futures.as_completed(futures,
                                                          timeout=self.deadline_ms / 1000):
                try:
                    return future.result()
                except Exception as error:  # noqa: BLE001 - any loser just loses the race
                    failures.append(f"{futures[future]}:{getattr(error, 'code', type(error).__name__)}")
        except concurrent.futures.TimeoutError:
            raise DiceError("timeout", "deadline") from None
        finally:
            for future in futures:
                future.cancel()
        raise DiceError("upstream", ",".join(failures)[:200])

    def _ask(self, provider: str, system: str, user: str) -> tuple[str, str, str, dict]:
        chosen = self.gateway.settings(provider, "realtime_low_latency")
        spec = self.gateway.config["providers"][provider]
        model = self._model(provider)
        adapter, base_url = spec.get("adapter"), spec.get("baseUrl")
        if self.gateway.transport(provider) == "cli":
            adapter, base_url = spec["cli"]["adapter"], spec["cli"]["command"]
        done = self.gateway._complete(
            adapter, base_url, model, chosen.get("effort"),
            min(int(chosen.get("maxTokens", LIVE_MAX_TOKENS)), LIVE_MAX_TOKENS),
            self.gateway._key(provider), system, user, ANSWER_SCHEMA,
            self.deadline_ms / 1000)
        answer = contract.parse_json(done.text)
        speech, proposal = compose(answer)
        return provider, done.served_model or model, speech, proposal

    def _model(self, provider: str) -> str:
        return self.models.get(provider) or self.gateway.model(provider, "realtime_low_latency")

    def _reply(self, turn: dict, started: float, source: str, speech: str, proposal: dict,
               **extra) -> dict:
        body = {"schema": SCHEMA, "turnId": turn["turnId"], "source": source, "speech": speech,
                "proposal": proposal, "latencyMs": _ms(started)}
        body.update({k: v for k, v in extra.items() if v})
        return body

    def _cache_path(self, key: str) -> pathlib.Path:
        return self.cache_dir / f"{key}.json"

    def _cache_get(self, key: str) -> dict | None:
        try:
            entry = json.loads(self._cache_path(key).read_text(encoding="utf-8"))
            if not isinstance(entry["speech"], str) or \
                    len(contract.compact(entry["proposal"])) > MAX_PROPOSAL_BYTES:
                return None
            return entry
        except (OSError, ValueError, KeyError, TypeError):
            return None

    def _cache_put(self, key: str, entry: dict) -> None:
        try:
            self.cache_dir.mkdir(parents=True, exist_ok=True)
            tmp = self._cache_path(key).with_suffix(".tmp")
            tmp.write_text(json.dumps(entry, sort_keys=True), encoding="utf-8")
            tmp.replace(self._cache_path(key))
        except OSError:
            pass  # A cache that cannot write only costs latency next time.

    def close(self) -> None:
        self._pool.shutdown(wait=False, cancel_futures=True)


_FALLBACK_SPEECH = {
    "timeout": "Sorry, that took too long. Try asking again.",
    "cache_miss": "I can only answer the rehearsed questions right now.",
    "*": "Sorry, I couldn't put that together. Try asking another way.",
}


def _ms(since: float) -> int:
    return int((time.monotonic() - since) * 1000)
