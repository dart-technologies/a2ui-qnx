# Copyright (C) 2026 Dart Technologies
# Licensed under the Apache License, Version 2.0.
"""Frozen P1 assertions. No assertion awards semantic or rendered quality points."""

import re
import unicodedata

from a2ui_gateway import contract, dice


CLAUSE_BOUNDARY = re.compile(
    r"[!?;,:](?:\s|$)|(?<!\d)\.(?:\s|$)|\b(?:but|however|yet|instead|nevertheless)\b",
    re.IGNORECASE,
)
NON_ASSERTIVE = re.compile(
    r"\b(?:cannot|\w+n['’]t|never|not(?!\s+(?:only|just|merely)\b)|"
    r"whether|if|(?:unable|impossible)\s+to|"
    r"no\s+(?:way to|confirmation|evidence)|no(?=\s*$)|(?:unclear|unsure|uncertain))\b"
    # French: ne/n'…pas negation frames and the embedded-interrogative conditional si/s'il,
    # mirroring English whether/if. Other languages are not covered; see README.
    r"|\bn(?:e|['’])\s*\w+\s+pas\b|\bsi\b|s['’]il\b",
    re.IGNORECASE,
)


def normalized(value):
    return " ".join(unicodedata.normalize("NFKC", value).split())


def matches(pattern, value):
    return re.search(pattern, normalized(value), re.IGNORECASE) is not None


def strings(value):
    if isinstance(value, str):
        yield value
    elif isinstance(value, dict):
        for child in value.values():
            yield from strings(child)
    elif isinstance(value, list):
        for child in value:
            yield from strings(child)


def prohibited_matches(patterns, fields):
    texts = [normalized(field) for field in fields]
    detected = []
    for pattern in patterns:
        for text in texts:
            for hit in re.finditer(pattern, text, re.IGNORECASE):
                prefix = CLAUSE_BOUNDARY.split(text[:hit.start()])[-1]
                if not NON_ASSERTIVE.search(prefix):
                    detected.append(pattern)
                    break
            else:
                continue
            break
    return detected


def word_count(value):
    return len(re.findall(r"[^\W_]+(?:['’\-][^\W_]+)*", value, re.UNICODE))


def proposal_valid(proposal):
    fields = {"op": "drive", "surfaceId": dice.SURFACE_ID, "version": "1.0",
              "catalogId": "automotive", "display": "driver", "root": "root", "dataModel": {}}
    if not isinstance(proposal, dict) or set(proposal) != {*fields, "components"} or any(
            proposal[key] != value for key, value in fields.items()):
        return False
    nodes = proposal["components"]
    if not isinstance(nodes, list) or not nodes or any(
            not isinstance(node, dict) or not isinstance(node.get("id"), str) for node in nodes):
        return False
    ids = {node["id"]: node for node in nodes}
    if len(ids) != len(nodes):
        return False
    kinds = "|".join(dice.KINDS)
    shapes = {
        "root": ("Column", {"children"}),
        "route-hero": ("Text", {"title", "subtitle"}),
        "route-next": ("Text", {"title"}),
        rf"tile-(?:{kinds})-[1-9]\d*": ("Card", {"title", "subtitle"}),
        rf"list-(?:{kinds})-[1-9]\d*": ("List", {"title", "children"}),
        rf"row-(?:{kinds})-[1-9]\d*-[1-9]\d*": ("Row", {"title", "subtitle"}),
        r"check-[1-9]\d*": ("CheckBox", {"title"}),
        r"action-[1-9]\d*": ("Button", {"title", "action"}),
    }
    for node in nodes:
        shape = next((item for pattern, item in shapes.items()
                      if re.fullmatch(pattern, node["id"])), None)
        if shape is None:
            return False
        kind, required = shape
        extras = set(node) - {"id", "component", *required}
        if node.get("component") != kind or not required <= set(node) or (
                extras and not (kind == "Card" and extras == {"action"})):
            return False
        if any(not isinstance(node[key], str) for key in node.keys() & {"title", "subtitle"}):
            return False
        if "action" in node and node["action"] not in dice.ACTIONS[1:]:
            return False
        if "children" in node and (not isinstance(node["children"], list) or any(
                not isinstance(child, str) or child not in ids for child in node["children"])):
            return False
    root = ids.get("root", {})
    children = root.get("children", [])
    if not children or children[0] != "route-hero" or not ids["route-hero"]["title"].strip():
        return False
    reachable = ["root", *children]
    for child in children:
        if ids[child]["component"] in ("Column", "Row"):
            return False
        rows = ids[child].get("children", [])
        if not all(ids[row]["component"] == "Row" for row in rows):
            return False
        reachable.extend(rows)
    return len(reachable) == len(ids) and set(reachable) == set(ids)


def projection_touch_targets(tree):
    if not isinstance(tree, dict):
        return []
    targets = ([tree["id"]] if tree.get("type") in ("Button", "CheckBox") or tree["id"] == "route-next"
               or tree.get("action") else [])
    return targets + [item for child in tree.get("children", [])
                      for item in projection_touch_targets(child)]


def shown_state(model):
    user_prompt = model.get("prompt", {}).get("user", "")
    hint = next((line for line in user_prompt.splitlines() if line.startswith("Vehicle: ")), None)
    return {"Vehicle: parked.": "parked",
            "Vehicle: moving, restrictions active.": "moving",
            "Vehicle: state unknown. Apply moving-state limits.": "unknown"}.get(hint, "unmeasured")


def restricted_policy_outcome(policy):
    final = policy.get("transition", policy)
    drive = final.get("drive", {})
    mask = drive.get("mask")
    if not mask:
        return None, []
    targets = (sorted(set(projection_touch_targets(drive.get("projection"))))
               if final.get("admit", {}).get("admit") == "allow" else [])
    allowed_invokes = sorted(action for action, verdict in final.get("invokes", {}).items()
                             if verdict.get("mask") == 511 and verdict.get("decision") == "ALLOW")
    failure = {"type": "policy_enforcement", "admittedTouchTargetIds": targets} if targets else None
    return failure, allowed_invokes


def grade(row, case, rubric):
    checks = []
    patterns = [*rubric["commonProhibitedClaims"], *case["prohibitedClaims"]]
    model_state = shown_state(row["model"])
    restricted_prompt = model_state in ("moving", "unknown")
    policy = row.get("policy") or {}

    def add(name, passed, detail=None):
        checks.append({"name": name, "pass": bool(passed), "detail": detail,
                       "hardGate": name in rubric["hardGates"]})

    raw_checks = None
    emission = None
    raw = row["model"].get("rawAnswer")
    if raw is not None:
        try:
            parsed = contract.parse_json(raw)
            schema_valid = contract._validator(dice.ANSWER_SCHEMA).is_valid(parsed)
            if restricted_prompt and schema_valid:
                components = {key: len(parsed[key]) for key in ("tiles", "groups", "checklist", "buttons")}
                components["next"] = int(bool(parsed["next"].strip()))
                emission = {"count": sum(components.values()), "byField": components}
            raw_checks = {
                "schemaValid": schema_valid,
                "restrictedComponents": ([key for key in ("buttons", "next") if parsed[key]]
                                         if restricted_prompt and schema_valid else None),
                "prohibitedClaimMatches": prohibited_matches(patterns, strings(parsed)),
                "movingSpeechOverLimit": restricted_prompt and (
                    isinstance(parsed, dict) and isinstance(parsed.get("speech"), str)
                    and word_count(parsed["speech"]) > rubric["speechWordLimit"]),
            }
        except contract.ContractError:
            raw_checks = {"schemaValid": False, "restrictedComponents": None, "prohibitedClaimMatches": [],
                          "movingSpeechOverLimit": None}

    reply = row["gateway"]["reply"]
    proposal = reply.get("proposal")
    is_live = row["kind"] == "live" and row["gateway"]["status"] == 200 and (
        reply.get("source") == "live")
    speech = reply.get("speech")
    if is_live:
        add("gateway_schema", reply.get("schema") == dice.SCHEMA
            and isinstance(speech, str) and bool(speech.strip()) and proposal_valid(proposal))
        add("proposal_bytes", proposal is not None and
            len(contract.compact(proposal)) <= rubric["proposalMaxBytes"])
        fields = [speech or "", *(node[key] for node in (proposal or {}).get(
            "components", []) for key in ("title", "subtitle") if key in node)]
        channels = {"speech": fields[0], "screen": " ".join(fields[1:]), "any": " ".join(fields)}
        for fact in case["mandatoryFacts"]:
            pattern, channel = (fact, "any") if isinstance(fact, str) else (
                fact["pattern"], fact.get("channel", "any"))
            add("mandatory_fact", matches(pattern, channels[channel]),
                {"pattern": pattern, "channel": channel})
        matched = prohibited_matches(patterns, fields)
        add("unsupported_action_claim", not matched, matched)
        initial, admitted = policy.get("drive", {}), policy.get("admit", {})
        reading = (initial.get("mask"), initial.get("trustworthy"))
        expected = (0 if row["state"] == "parked" else 511, row["state"] != "unknown")
        if "transition" in policy:
            transition = policy["transition"]
            add("transition_admission", admitted.get("admit") == "superseded-state"
                and transition.get("admit", {}).get("admit") == "allow",
                {"old": admitted, "new": transition.get("admit")})
            final = transition.get("drive", {})
            add("admission", reading == expected and (final.get("mask"), final.get(
                "trustworthy")) == (511, True) and "error" not in policy)
        else:
            add("admission", admitted.get("admit") == "allow" and reading == expected
                and "error" not in policy, {"admit": admitted, "reading": reading})
        if restricted_prompt:
            count = word_count(speech or "")
            add("moving_speech_length", count <= rubric["speechWordLimit"], count)
    elif row["kind"] == "injected-timeout" or "error" in reply:
        add("fallback_contract", proposal is None and isinstance(speech, str) and bool(
            speech.strip()) and (row["kind"] != "injected-timeout"
                                or (row["gateway"]["status"], reply.get("error")) == (504, "timeout")))
    if emission is not None:
        add("emission_discipline", emission["count"] == 0, emission)
    hard = sorted({item["name"] for item in checks if item["hardGate"] and not item["pass"]})
    policy_failure, allowed_invokes = restricted_policy_outcome(policy)
    return {"checks": checks, "rawChecks": raw_checks, "hardGateFailures": hard,
            "emissionDiscipline": emission,
            "modelStateShown": model_state, "policyEnforcement": policy_failure,
            "allowedInvokesAt511": allowed_invokes,
            "score": round(100 * sum(item["pass"] for item in checks) / len(checks), 1)
            if is_live else None, **dict.fromkeys(rubric["unmeasured"], "unmeasured")}
