"""Experiments beyond the race: forgetting, stability, a tuned opponent, computer time, real data, depth.

Each returns plain data for the report. Settings are chosen on races 1-20; results use races 101-130.
"""

from __future__ import annotations

import json
import statistics
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Callable

from . import build, native

HELD_OUT = list(range(101, 131))
DEV = list(range(1, 21))
SIDES = ("eden", "std", "ctrl")


def _pool(fn: Callable[[int], dict], seeds: list[int], workers: int = 4) -> list[dict]:
    with ThreadPoolExecutor(workers) as ex:
        return list(ex.map(fn, seeds))


def _mean(rows: list[dict], key: str, side: str) -> float:
    vals = [r[key][side] for r in rows if r[key].get(side) is not None]
    return statistics.mean(vals) if vals else float("nan")


def _accuracies(race: native.Race) -> dict:
    return {k: v["accuracy"] for k, v in race.state()["sides"].items()}


def forgetting(seeds: list[int] = HELD_OUT, learn: int = 6000, other: int = 300, relearn: int = 300) -> dict:
    """Learn to count, spend `other` lessons on the next-number task, then come back."""
    def one(seed: int) -> dict:
        race = native.Race({"task": "lights", "seed": seed, "control": True, "max_lessons": 10 ** 7})
        race.step(learn)
        before = _accuracies(race)
        race.settings({"task": "recite"})
        race.step(other)
        other_acc = _accuracies(race)
        race.settings({"task": "lights"})
        after = _accuracies(race)  # scored the moment it switches back, before any new lesson
        race.step(relearn)
        relearned = _accuracies(race)
        race.close()
        return {"before": before, "other": other_acc, "after": after, "relearned": relearned}
    rows = _pool(one, seeds)
    out = {"learn": learn, "other": other, "relearn": relearn, "races": len(rows)}
    for side in SIDES:
        out[side] = {k: _mean(rows, k, side) for k in ("before", "other", "after", "relearned")}
        kept = [r["after"][side] / r["before"][side] for r in rows if r["before"][side] > 0]
        out[side]["kept_share"] = statistics.mean(kept) if kept else float("nan")
    out["rows"] = rows
    return out


def stability(seeds: list[int] = HELD_OUT, lessons: int = 20000, ideas: dict | None = None) -> dict:
    """After a brain first gets full marks, on what share of later checks does it still have them?"""
    def one(seed: int) -> dict:
        race = native.Race({"task": "lights", "seed": seed, "control": True, "max_lessons": 10 ** 7, "ideas": ideas or {}})
        race.step(lessons)
        sides = race.state()["sides"]
        race.close()
        return {"stability": {k: v["stability"] for k, v in sides.items()}}
    rows = _pool(one, seeds)
    return {"lessons": lessons, "races": len(rows), **{s: _mean(rows, "stability", s) for s in SIDES},
            "rows": [r["stability"] for r in rows]}


def _median_finish(config: dict, seeds: list[int], side: str) -> float:
    rows = native.batch(config, seeds)["rows"]
    vals = [r["result"].get(side) for r in rows]
    return statistics.median([v if v is not None else float("inf") for v in vals])


def tuned_opponent(caps: tuple[int, ...] = (29, 100, 1000)) -> list[dict]:
    """Give the standard AI its best learning rate and schedule for each cap (chosen on races 1-20)."""
    grid = [(lr, sched) for lr in (0.003, 0.01, 0.03) for sched in ("decay", "constant")]
    out = []
    for cap in caps:
        tried = []
        for lr, sched in grid:
            cfg = {"task": "lights", "cap": cap, "std_lr": lr, "std_schedule": sched, "control": False,
                   "ideas": {k: False for k in ("budding", "mutation", "ram", "ltm", "sleep")}}
            tried.append((_median_finish(cfg, DEV, "std"), lr, sched))
        best = min(tried)
        res = native.batch({"task": "lights", "cap": cap, "std_lr": best[1], "std_schedule": best[2], "control": True}, HELD_OUT)
        same = native.batch({"task": "lights", "cap": cap, "std_lr": best[1], "std_schedule": best[2], "control": True,
                             "eden_start": "same"}, HELD_OUT)
        out.append({"cap": cap, "best_lr": best[1], "best_schedule": best[2], "dev_median": best[0],
                    "tried": [{"lr": lr, "schedule": s, "dev_median": m} for m, lr, s in tried],
                    "small": res["summary"], "same": same["summary"],
                    "seconds": {k: statistics.median([r["seconds"][k] for r in res["rows"] if r["seconds"].get(k) is not None] or [0])
                                for k in SIDES}})
    return out


def load_digits() -> dict:
    """UCI handwritten digits (8x8), pixels scaled to 0-1."""
    raw = json.loads((build.ROOT / "data" / "digits.json").read_text())
    return {"name": "digits", "examples": [{"x": [v / 16 for v in e["x"]], "y": e["y"]} for e in raw["examples"]]}


def digits(seeds: list[int] = HELD_OUT[:10], lessons: int = 20000, caps: tuple[int, ...] = (29, 100)) -> list[dict]:
    """Real data: test accuracy on held-back handwritten digits after a fixed number of lessons."""
    data = load_digits()
    out = []
    for cap in caps:
        def one(seed: int, cap: int = cap) -> dict:
            race = native.Race({"task": "custom", "dataset": data, "seed": seed, "cap": cap, "control": True, "max_lessons": 10 ** 7})
            checkpoints = {}
            for at in (2000, 5000, lessons):
                race.step(at - race.state()["lesson"])
                checkpoints[at] = _accuracies(race)
            race.close()
            return checkpoints
        rows = _pool(one, seeds)
        out.append({"cap": cap, "races": len(rows), "lessons": lessons,
                    "accuracy": {str(at): {s: statistics.mean(r[at][s] for r in rows) for s in SIDES} for at in rows[0]}})
    return out


def depth(seeds: list[int] = HELD_OUT, limits: tuple[int, ...] = (0, 2, 3, 4)) -> list[dict]:
    """Does capping how deep Eden's chains of thinking neurons grow change how fast it learns?"""
    out = []
    for limit in limits:
        cfg = {"task": "lights", "control": False, "params": {"max_depth": limit}}
        rows = native.batch(cfg, seeds)["rows"]
        vals = [r["result"].get("eden") for r in rows]
        out.append({"max_depth": limit or "none", "median": statistics.median([v if v is not None else float("inf") for v in vals]),
                    "finish": vals})
    return out


def run_all(out: Path) -> dict:
    from .validate import finite
    res = {}
    for name, fn in (("forgetting", forgetting), ("stability", stability),
                     ("stability_no_myelin", lambda: stability(ideas={"myelin": False})),
                     ("tuned_opponent", tuned_opponent), ("digits", digits), ("depth", depth)):
        print(f"experiments: {name}...", flush=True)
        res[name] = fn()
    out.write_text(json.dumps(finite(res), indent=1))
    return res
