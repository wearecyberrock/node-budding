"""Validation suite: does each idea work, and does Eden beat the standard AI?

Everything here runs on races 101-130, which were never used while choosing settings (those
were tuned on races 1-20). Each idea is switched off on its own and compared race by race
with full Eden; a two-sided sign test says whether the difference is more than luck.
"""

from __future__ import annotations

import json
import math
import statistics
import subprocess
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from . import build, native

IDEAS = ["budding", "mutation", "ram", "ltm", "sleep", "dormant", "regression", "shortcuts", "cleanup",
         "nodenites", "base_chem", "memnites", "observer", "myelin"]
IDEA_NAMES = {
    "budding": "Budding from the winning path", "mutation": "Neurons grow wires by mutation",
    "ram": "RAM (short-term memory) neurons", "ltm": "Long-term memory neurons", "sleep": "Sleep",
    "dormant": "Dormant genes", "regression": "Memories as tests", "shortcuts": "Shortcuts that harden",
    "cleanup": "DNA cleanup", "nodenites": "Nodenites", "base_chem": "Base chemical signal",
    "memnites": "Memory nites", "observer": "Observer (smart) node", "myelin": "Myelin (protects what worked)",
}
SEEDS = list(range(101, 131))
REWARD_LESSONS = 40000


def finite(value):
    """JSON has no infinity: a race that never finished is written as null."""
    if isinstance(value, float) and not math.isfinite(value):
        return None
    if isinstance(value, dict):
        return {k: finite(v) for k, v in value.items()}
    if isinstance(value, list):
        return [finite(v) for v in value]
    return value


def sign_test(wins: int, losses: int) -> float:
    """Two-sided sign test p-value; ties are dropped."""
    n = wins + losses
    if n == 0:
        return 1.0
    k = min(wins, losses)
    tail = sum(math.comb(n, i) for i in range(k + 1)) / 2 ** n
    return min(1.0, 2 * tail)


def _finish(row: dict, side: str) -> float:
    v = row["result"].get(side)
    return math.inf if v is None else float(v)


def _median(values: list[float]) -> float:
    return statistics.median(values) if values else math.nan


def compare(a: list[float], b: list[float], lower_is_better: bool = True) -> dict:
    """Paired comparison of b against a: how often b is better, and the sign-test p-value."""
    better = sum(1 for x, y in zip(a, b) if (y < x if lower_is_better else y > x))
    worse = sum(1 for x, y in zip(a, b) if (y > x if lower_is_better else y < x))
    return {"better": better, "worse": worse, "ties": len(a) - better - worse, "p": sign_test(better, worse)}


def verdict(cmp: dict) -> str:
    """For an idea switched off: 'worse' without it means the idea helps."""
    if cmp["p"] >= 0.05:
        return "no clear effect"
    return "helps" if cmp["worse"] > cmp["better"] else "hurts"


def race_batch(config: dict, seeds: list[int] = SEEDS) -> list[dict]:
    return native.batch(config, seeds)["rows"]


def accuracy_after(config: dict, lessons: int, seeds: list[int] = SEEDS, workers: int = 4) -> dict[str, list[float]]:
    """Test accuracy of each brain after a fixed number of lessons (for races too slow to finish)."""
    def one(seed: int) -> dict:
        race = native.Race({**config, "seed": seed, "max_lessons": lessons + 10})
        race.step(lessons)
        sides = race.state()["sides"]
        race.close()
        return {k: v["accuracy"] for k, v in sides.items()}
    with ThreadPoolExecutor(workers) as ex:
        rows = list(ex.map(one, seeds))
    return {k: [r[k] for r in rows] for k in rows[0]}


def head_to_head(config: dict) -> dict:
    rows = race_batch({**config, "control": True})
    out = {"config": config, "rows": rows}
    for side in ("eden", "std", "ctrl"):
        out[side] = {"median": _median([_finish(r, side) for r in rows]),
                     "dnf": sum(1 for r in rows if r["result"].get(side) is None)}
    eden, std, ctrl = ([_finish(r, s) for r in rows] for s in ("eden", "std", "ctrl"))
    out["eden_vs_std"] = compare(std, eden)
    out["eden_vs_ctrl"] = compare(ctrl, eden)
    return out


def ablation(config: dict) -> dict:
    config = {**config, "control": False}
    full = [_finish(r, "eden") for r in race_batch(config)]
    out = {"config": config, "full_median": _median(full), "ideas": {}}
    for idea in IDEAS:
        off = [_finish(r, "eden") for r in race_batch({**config, "ideas": {idea: False}})]
        cmp = compare(full, off)
        out["ideas"][idea] = {"median_off": _median(off), **cmp, "verdict": verdict(cmp)}
    return out


def reward_ablation(config: dict, lessons: int = REWARD_LESSONS) -> dict:
    base = accuracy_after({**config, "control": True}, lessons)
    out = {"config": config, "lessons": lessons, "eden": statistics.mean(base["eden"]),
           "std": statistics.mean(base["std"]), "ctrl": statistics.mean(base["ctrl"]),
           "eden_vs_std": compare(base["std"], base["eden"], lower_is_better=False),
           "eden_vs_ctrl": compare(base["ctrl"], base["eden"], lower_is_better=False), "ideas": {}}
    for idea in IDEAS:
        off = accuracy_after({**config, "ideas": {idea: False}}, lessons)["eden"]
        cmp = compare(base["eden"], off, lower_is_better=False)
        out["ideas"][idea] = {"mean_off": statistics.mean(off), **cmp, "verdict": verdict(cmp)}
    return out


def cap_sweep(caps: tuple[int, ...] = (20, 50, 100, 250, 1000)) -> list[dict]:
    rows = []
    for cap in caps:
        for start in ("small", "same"):
            h = head_to_head({"task": "lights", "cap": cap, "eden_start": start})
            rows.append({"cap": cap, "eden_start": start, "eden": h["eden"], "std": h["std"], "ctrl": h["ctrl"],
                         "eden_vs_std": h["eden_vs_std"]})
    return rows


def mechanism_tests() -> dict:
    exe = build.build_dir() / ("nodebud_tests.exe" if build._lib_name().endswith(".dll") else "nodebud_tests")
    if not exe.exists():
        return {"ran": False, "output": "test binary not built (needs CMake)"}
    proc = subprocess.run([str(exe)], capture_output=True, text=True, check=False, timeout=600)
    return {"ran": True, "passed": proc.returncode == 0, "output": proc.stdout}


def run_all(out_dir: Path, quick: bool = False) -> dict:
    global SEEDS
    if quick:
        SEEDS = SEEDS[:8]
    t0 = time.time()
    results: dict = {"seeds": [SEEDS[0], SEEDS[-1]], "version": native.version()}
    steps = [
        ("mechanisms", mechanism_tests),
        ("teacher_lights", lambda: head_to_head({"task": "lights"})),
        ("teacher_lights_same_size", lambda: head_to_head({"task": "lights", "eden_start": "same"})),
        ("teacher_lights_no_memory", lambda: head_to_head({"task": "lights", "ideas": {"ram": False, "ltm": False}})),
        ("teacher_recite", lambda: head_to_head({"task": "recite"})),
        ("reward_recite", lambda: head_to_head({"task": "recite", "mode": "reward"})),
        ("ablation_lights", lambda: ablation({"task": "lights"})),
        ("ablation_recite", lambda: ablation({"task": "recite"})),
        ("reward_lights", lambda: reward_ablation({"task": "lights", "mode": "reward"}, 8000 if quick else REWARD_LESSONS)),
        ("caps", (lambda: cap_sweep((20, 50))) if quick else cap_sweep),
    ]
    for name, fn in steps:
        print(f"validate: {name}...", flush=True)
        results[name] = fn()
    results["seconds"] = round(time.time() - t0)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "validation.json").write_text(json.dumps(finite(results), indent=1, default=str))
    from .report import write_report
    write_report(results, out_dir / "REPORT.md")
    return results
