"""MCP server over stdio, so agents (Claude Code, Hermes, ...) can drive Node Budding as tools.

    python -m nodebud mcp                              # races live inside this process
    python -m nodebud mcp --server http://127.0.0.1:8765  # share races with a running GUI
"""

from __future__ import annotations

import json
import sys
import urllib.error
import urllib.request
from typing import Any

from . import knowledge, native
from .experiments import load_digits
from .store import BadRequest, NotFound, Store, describe

RACE_ID = {"type": "string", "description": "Race id from create_race, e.g. r1"}
TOOLS = [
    ("describe_program", "Explain Node Budding: what Eden and the standard AI are, every idea, the tasks, the DNA "
     "instruction language and the fairness rules. Call this first.", {}),
    ("create_race", "Start a race between Eden and the standard AI. Returns its id and first state.",
     {"config": {"type": "object", "description": "Optional: task (lights|recite|custom), mode (teacher|reward), seed, cap "
                 "(20-1000), eden_start (6 or \"same\"), ideas ({idea: false} to switch ideas off), control (true adds Eden "
                 "with ideas off), dataset (name of an uploaded dataset)."}}),
    ("list_races", "List running races.", {}),
    ("step_race", "Run lessons. A finished race keeps training.", {"race_id": RACE_ID, "lessons": {"type": "integer", "description": "1-20000"}}),
    ("race_state", "Who can count to what, finish lessons, accuracy per answer and Eden's counters.",
     {"race_id": RACE_ID, "detail": {"type": "string", "enum": ["summary", "full"], "description": "full adds Eden's DNA text"}}),
    ("read_dna", "Read Eden's DNA: every neuron's ID, lineage, label and wires, its memories, dormant genes and recent instructions.",
     {"race_id": RACE_ID}),
    ("edit_dna", "Run DNA instructions on Eden, one per line: BUD H3 | GROW class=5 | WIRE I2>O4 0.2 | PRUNE I2>O4 | RETIRE H3 | "
     "WAKE H3 | MERGE H1 H2 | REMEMBER R4 | SEND L1.2 | SET nodenites 0.1 | SET calm on | SLEEP. Returns each line's result.",
     {"race_id": RACE_ID, "instructions": {"type": "string"}}),
    ("ask_brains", "Ask both brains about one input without teaching them. For lights give key, e.g. \"1101000000\".",
     {"race_id": RACE_ID, "key": {"type": "string"}, "x": {"type": "array", "items": {"type": "number"}}}),
    ("teach", "Give both brains your own lessons: examples [{\"key\": \"1100000000\", \"y\": 2}] or [{\"x\": [...], \"y\": 2}].",
     {"race_id": RACE_ID, "examples": {"type": "array", "items": {"type": "object"}}}),
    ("change_settings", "Change a running race without restarting: {\"ideas\": {\"sleep\": false}, \"fair\": true, \"task\": \"recite\"}.",
     {"race_id": RACE_ID, "settings": {"type": "object"}}),
    ("run_batch", "Run many races (default 20) with an ideas-off control and summarize who finished first.",
     {"config": {"type": "object"}, "races": {"type": "integer"}}),
    ("upload_dataset", "Upload your own data: {\"name\": \"...\", \"examples\": [{\"x\": [...], \"y\": 0}]}; then create_race with {\"dataset\": name}.",
     {"dataset": {"type": "object"}}),
]


class LocalBackend:
    def __init__(self) -> None:
        self.store = Store()
        self.store.add_dataset(load_digits())

    def call(self, tool: str, a: dict) -> Any:
        s = self.store
        table = {
            "describe_program": lambda: describe("(no HTTP server; use these tools)"),
            "create_race": lambda: s.create(a.get("config") or {}),
            "list_races": s.list,
            "step_race": lambda: s.step(a["race_id"], a.get("lessons", 100)),
            "race_state": lambda: s.state(a["race_id"], a.get("detail", "summary")),
            "read_dna": lambda: s.dna(a["race_id"]),
            "edit_dna": lambda: s.instruct(a["race_id"], a.get("instructions", "")),
            "ask_brains": lambda: s.predict(a["race_id"], a),
            "teach": lambda: s.teach(a["race_id"], a.get("examples")),
            "change_settings": lambda: s.settings(a["race_id"], a.get("settings") or {}),
            "run_batch": lambda: s.batch({"config": a.get("config") or {}, "races": a.get("races", 20)}),
            "upload_dataset": lambda: s.add_dataset(a.get("dataset") or {}),
        }
        return table[tool]()


class HttpBackend:
    def __init__(self, url: str) -> None:
        self.url = url.rstrip("/")

    def _req(self, method: str, path: str, body: dict | None = None) -> Any:
        data = json.dumps(body).encode() if body is not None else None
        req = urllib.request.Request(self.url + path, data=data, method=method, headers={"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(req, timeout=600) as r:
                raw = r.read().decode()
                return json.loads(raw) if r.headers.get_content_type() == "application/json" else raw
        except urllib.error.HTTPError as e:
            raise BadRequest(json.loads(e.read().decode()).get("error", str(e))) from e

    def call(self, tool: str, a: dict) -> Any:
        rid = a.get("race_id", "")
        table = {
            "describe_program": lambda: self._req("GET", "/api"),
            "create_race": lambda: self._req("POST", "/api/races", a.get("config") or {}),
            "list_races": lambda: self._req("GET", "/api/races"),
            "step_race": lambda: self._req("POST", f"/api/races/{rid}/step", {"lessons": a.get("lessons", 100)}),
            "race_state": lambda: self._req("GET", f"/api/races/{rid}?detail={a.get('detail', 'summary')}"),
            "read_dna": lambda: self._req("GET", f"/api/races/{rid}/dna"),
            "edit_dna": lambda: self._req("POST", f"/api/races/{rid}/dna", {"instructions": a.get("instructions", "")}),
            "ask_brains": lambda: self._req("POST", f"/api/races/{rid}/predict", {k: a[k] for k in ("x", "key") if k in a}),
            "teach": lambda: self._req("POST", f"/api/races/{rid}/teach", {"examples": a.get("examples")}),
            "change_settings": lambda: self._req("POST", f"/api/races/{rid}/settings", a.get("settings") or {}),
            "run_batch": lambda: self._req("POST", "/api/batch", {"config": a.get("config") or {}, "races": a.get("races", 20)}),
            "upload_dataset": lambda: self._req("POST", "/api/datasets", a.get("dataset") or {}),
        }
        return table[tool]()


def tool_list() -> list[dict]:
    out = []
    for name, desc, props in TOOLS:
        required = [k for k in props if k == "race_id"]
        out.append({"name": name, "description": desc,
                    "inputSchema": {"type": "object", "properties": props, "required": required}})
    return out


def _initialize(params: dict, backend: Any) -> dict:
    return {"protocolVersion": params.get("protocolVersion", "2025-06-18"), "capabilities": {"tools": {}},
            "serverInfo": {"name": "nodebud", "version": native.version()},
            "instructions": knowledge.SUMMARY + " Start with describe_program, then create_race and step_race."}


METHODS = {
    "initialize": _initialize,
    "ping": lambda params, backend: {},
    "tools/list": lambda params, backend: {"tools": tool_list()},
    "tools/call": lambda params, backend: call_tool(backend, params.get("name", ""), params.get("arguments") or {}),
}


def handle(msg: dict, backend: Any) -> dict | None:
    method, mid, params = msg.get("method"), msg.get("id"), msg.get("params") or {}
    if mid is None:
        return None  # notifications need no reply
    fn = METHODS.get(method)
    if fn is None:
        return {"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": f"unknown method {method}"}}
    return {"jsonrpc": "2.0", "id": mid, "result": fn(params, backend)}


def call_tool(backend: Any, name: str, args: dict) -> dict:
    if name not in {t[0] for t in TOOLS}:
        return {"content": [{"type": "text", "text": f"unknown tool {name}"}], "isError": True}
    try:
        out = backend.call(name, args)
        text = out if isinstance(out, str) else json.dumps(out, indent=1)
        return {"content": [{"type": "text", "text": text}], "isError": False}
    except (BadRequest, NotFound, native.EngineError, KeyError, ValueError, TypeError) as e:
        return {"content": [{"type": "text", "text": f"error: {e}"}], "isError": True}


def run(server_url: str | None = None) -> None:
    backend: Any = HttpBackend(server_url) if server_url else LocalBackend()
    for line in sys.stdin:
        if not line.strip():
            continue
        try:
            msg = json.loads(line)
        except json.JSONDecodeError:
            reply: dict | None = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "parse error"}}
        else:
            reply = handle(msg, backend)
        if reply is not None:
            sys.stdout.write(json.dumps(reply) + "\n")
            sys.stdout.flush()
