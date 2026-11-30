"""Races and datasets held in memory, shared by the HTTP API, the GUI and the MCP server."""

from __future__ import annotations

import threading
from typing import Any

from . import knowledge, native

MAX_STEP = 20000
MAX_RACES = 64


class NotFound(Exception):
    pass


class BadRequest(ValueError):
    pass


class Store:
    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._races: dict[str, native.Race] = {}
        self._datasets: dict[str, dict] = {}
        self._next = 1

    # ---------- datasets ----------
    def add_dataset(self, body: dict) -> dict:
        name = str(body.get("name") or "").strip()
        examples = body.get("examples")
        if not name or not isinstance(examples, list) or not examples:
            raise BadRequest('send {"name": "...", "examples": [{"x": [numbers], "y": answer}, ...]}')
        native.Race({"task": "custom", "dataset": {**body, "name": name}}).close()  # the engine validates it
        with self._lock:
            self._datasets[name] = {**body, "name": name}
        return {"name": name, "examples": len(examples)}

    def datasets(self) -> list[dict]:
        with self._lock:
            return [{"name": n, "examples": len(d["examples"])} for n, d in self._datasets.items()]

    def _resolve(self, config: dict) -> dict:
        config = dict(config or {})
        ds = config.get("dataset")
        if isinstance(ds, str):
            with self._lock:
                if ds not in self._datasets:
                    raise BadRequest(f"no dataset called {ds!r}; POST it to /api/datasets first")
                config["dataset"] = self._datasets[ds]
            config.setdefault("task", "custom")
        return config

    # ---------- races ----------
    def _race(self, rid: str) -> native.Race:
        with self._lock:
            if rid not in self._races:
                raise NotFound(f"no race {rid!r}")
            return self._races[rid]

    def create(self, config: dict) -> dict:
        race = native.Race(self._resolve(config))
        with self._lock:
            if len(self._races) >= MAX_RACES:
                oldest = next(iter(self._races))
                self._races.pop(oldest).close()
            rid = f"r{self._next}"
            self._next += 1
            self._races[rid] = race
        return {"id": rid, "state": race.state()}

    def list(self) -> list[dict]:
        with self._lock:
            items = list(self._races.items())
        out = []
        for rid, race in items:
            s = race.state()
            out.append({"id": rid, "lesson": s["lesson"], "task": s["config"]["task"], "mode": s["config"]["mode"],
                        "done": s["done"]})
        return out

    def delete(self, rid: str) -> dict:
        with self._lock:
            race = self._races.pop(rid, None)
        if race is None:
            raise NotFound(f"no race {rid!r}")
        race.close()
        return {"deleted": rid}

    def state(self, rid: str, detail: str = "summary") -> dict:
        if detail not in ("summary", "view", "full"):
            raise BadRequest("detail must be summary, view or full")
        return self._race(rid).state(detail)

    def step(self, rid: str, lessons: int, detail: str = "summary") -> dict:
        n = int(lessons)
        if not 0 <= n <= MAX_STEP:
            raise BadRequest(f"lessons must be 0..{MAX_STEP} per call")
        race = self._race(rid)
        ran = race.step(n) if n else 0
        return {"ran": ran, "state": race.state(detail)}

    def settings(self, rid: str, changes: dict) -> dict:
        return self._race(rid).settings(self._resolve(changes))

    def dna(self, rid: str) -> str:
        return self._race(rid).dna()

    def instruct(self, rid: str, instructions: str) -> dict:
        if not isinstance(instructions, str) or not instructions.strip():
            raise BadRequest('send {"instructions": "BUD H1\\nSET calm on"} (one instruction per line)')
        return self._race(rid).instruct(instructions)

    def predict(self, rid: str, body: dict) -> dict:
        return self._race(rid).predict(x=body.get("x"), key=body.get("key"))

    def teach(self, rid: str, examples: list) -> dict:
        if not isinstance(examples, list) or not examples:
            raise BadRequest('send {"examples": [{"x": [...], "y": answer}]}')
        return self._race(rid).teach(examples)

    def batch(self, body: dict) -> dict:
        config = self._resolve(body.get("config") or {})
        seeds = body.get("seeds") or list(range(1, int(body.get("races", 20)) + 1))
        if len(seeds) > 200:
            raise BadRequest("at most 200 races per batch")
        return native.batch(config, [int(s) for s in seeds], body.get("threads"))


def describe(base_url: str) -> dict[str, Any]:
    """Everything an agent needs to understand and drive the program."""
    from .api_spec import ENDPOINTS
    return {
        "name": "Node Budding", "version": native.version(), "summary": knowledge.SUMMARY,
        "tasks": knowledge.TASKS, "modes": knowledge.MODES, "ideas": knowledge.ideas_list(),
        "dna_instructions": [{"syntax": s, "effect": e} for s, e in knowledge.DNA_INSTRUCTIONS],
        "fairness": knowledge.FAIRNESS, "view_guide": knowledge.VIEW_GUIDE,
        "config_keys": {
            "task": "lights | recite | custom", "mode": "teacher | reward", "seed": "race number (same number = same lessons)",
            "cap": "thinking + memory neurons per brain, 20-1000", "eden_start": "6 (default) or \"same\" as the standard AI",
            "ideas": "{idea: true|false}", "fair": "match Eden's extra practice (default true)",
            "control": "also run Eden with every idea off", "std_schedule": "decay | constant", "dataset": "name of a dataset you POSTed",
            "params": "advanced Eden settings, e.g. {\"growth_gate\": 0.5}",
        },
        "endpoints": ENDPOINTS, "openapi": f"{base_url}/api/openapi.json", "llms_txt": f"{base_url}/llms.txt",
        "mcp": "python -m nodebud mcp  (stdio MCP server; add --server URL to share races with a running GUI)",
    }
