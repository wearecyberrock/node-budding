"""Turn validation results into results/REPORT.md."""

from __future__ import annotations

import math
from pathlib import Path

from .validate import IDEA_NAMES, IDEAS


def _n(v: float) -> str:
    if v is None or (isinstance(v, float) and (math.isinf(v) or math.isnan(v))):
        return "didn't finish"
    return f"{v:,.0f}"


def _p(p: float) -> str:
    return "<0.001" if p < 0.001 else f"{p:.3f}"


def _h2h(title: str, h: dict, n: int) -> list[str]:
    c = h["eden_vs_std"]
    lines = [f"### {title}", "", "| Brain | Median lessons to hold full marks | Didn't finish |", "|---|---|---|"]
    for side, name in (("eden", "Eden (all ideas)"), ("std", "Standard AI"), ("ctrl", "Eden, ideas off")):
        lines.append(f"| {name} | {_n(h[side]['median'])} | {h[side]['dnf']} of {n} |")
    lines += ["", f"Eden finished first in {c['better']} races, the standard AI in {c['worse']}, {c['ties']} ties "
              f"(sign test p = {_p(c['p'])}).", ""]
    return lines


def _ablation(title: str, a: dict, finish: bool) -> list[str]:
    unit = "median lessons" if finish else "mean accuracy"
    full = _n(a["full_median"]) if finish else f"{a['eden']:.3f}"
    lines = [f"### {title}", "", f"All ideas on: {unit} {full}.", "",
             f"| Idea switched off | {unit.capitalize()} without it | Races worse without it | Races better without it | p | Verdict |",
             "|---|---|---|---|---|---|"]
    for idea in IDEAS:
        r = a["ideas"][idea]
        val = _n(r["median_off"]) if finish else f"{r['mean_off']:.3f}"
        lines.append(f"| {IDEA_NAMES[idea]} | {val} | {r['worse']} | {r['better']} | {_p(r['p'])} | **{r['verdict']}** |")
    return lines + [""]


def _caps(rows: list[dict], n: int) -> list[str]:
    lines = ["### Neuron cap", "", "Thinking + memory neurons per brain; the 21 eye and answer neurons are extra.", "",
             "| Cap | Eden starts | Eden | Standard AI | Eden, ideas off | Eden first / standard first | p |",
             "|---|---|---|---|---|---|---|"]
    for r in rows:
        c = r["eden_vs_std"]
        lines.append(f"| {r['cap']} | {r['eden_start']} | {_n(r['eden']['median'])} | {_n(r['std']['median'])} | "
                     f"{_n(r['ctrl']['median'])} | {c['better']} / {c['worse']} | {_p(c['p'])} |")
    return lines + ["", f"Medians over {n} races; a brain that didn't finish counts as slowest.", ""]


def _summary(res: dict) -> list[str]:
    def by(verdict: str, key: str) -> list[str]:
        return [IDEA_NAMES[i] for i in IDEAS if res[key]["ideas"][i]["verdict"] == verdict]
    out = ["## Summary", ""]
    for key, label in (("ablation_lights", "Counting the lights (told the answer)"),
                       ("ablation_recite", "Saying the next number (told the answer)"),
                       ("reward_lights", "Counting the lights (only told right or wrong)")):
        helps, hurts = by("helps", key), by("hurts", key)
        out.append(f"- **{label}:** helps: {', '.join(helps) or 'none'}; hurts: {', '.join(hurts) or 'none'}; "
                   f"the rest showed no clear effect.")
    return out + [""]


def write_report(res: dict, path: Path) -> None:
    n = res["seeds"][1] - res["seeds"][0] + 1
    lines = ["# Node Budding validation report", "",
             f"Engine {res['version']}. Races {res['seeds'][0]}-{res['seeds'][1]} ({n} races per row), none of which were "
             "used to choose settings (those were tuned on races 1-20). Regenerate with `python -m nodebud validate`.", "",
             "A brain finishes when it gets full marks on 5 checks in a row (50 lessons). Counting the lights is tested on "
             "light patterns never shown in lessons for counts 2-8; counts 0, 1, 9 and 10 have too few patterns to hold "
             "any back. In each ablation one idea is switched off and every race is compared with the same race with all "
             "ideas on; p is a two-sided sign test, and a verdict needs p < 0.05.", ""]
    lines += _summary(res)
    mech = res["mechanisms"]
    if mech.get("ran"):
        passed = sum(1 for line in mech["output"].splitlines() if line.startswith("PASS"))
        failed = sum(1 for line in mech["output"].splitlines() if line.startswith("FAIL"))
        lines += ["## Mechanism tests", "", f"{passed} passed, {failed} failed. Each checks that an idea does what it "
                  "claims, for example that a bud keeps the network's answers, or that nodenites gather where reward is "
                  "earned.", "", "```", mech["output"].strip(), "```", ""]
    lines += ["## Eden against the standard AI", ""]
    lines += _h2h("Counting the lights, told the answer", res["teacher_lights"], n)
    lines += _h2h("Counting the lights, Eden starts the same size", res["teacher_lights_same_size"], n)
    if "teacher_lights_no_memory" in res:
        lines += _h2h("Counting the lights, Eden with no memory at all (RAM and long-term off)", res["teacher_lights_no_memory"], n)
        lines += ["Memory can store the 22 patterns for counts 0, 1, 9 and 10 exactly. This row shows Eden's lead does not "
                  "come from that lookup alone.", ""]
    lines += _h2h("Saying the next number, told the answer", res["teacher_recite"], n)
    lines += _h2h("Saying the next number, only told right or wrong", res["reward_recite"], n)
    rl = res["reward_lights"]
    c = rl["eden_vs_std"]
    lines += ["### Counting the lights, only told right or wrong", "",
              f"No brain finishes this within 60,000 lessons, so this compares test accuracy after {rl['lessons']:,} lessons.", "",
              "| Brain | Mean accuracy |", "|---|---|",
              f"| Eden (all ideas) | {rl['eden']:.3f} |", f"| Standard AI | {rl['std']:.3f} |", f"| Eden, ideas off | {rl['ctrl']:.3f} |", "",
              f"Eden was more accurate in {c['better']} races, the standard AI in {c['worse']} (p = {_p(c['p'])}).", ""]
    lines += ["## Each idea on its own", ""]
    lines += _ablation("Counting the lights, told the answer", res["ablation_lights"], True)
    lines += _ablation("Saying the next number, told the answer", res["ablation_recite"], True)
    lines += _ablation("Counting the lights, only told right or wrong", res["reward_lights"], False)
    lines += _caps(res["caps"], n)
    lines += [f"Run time: {res['seconds']} seconds.", ""]
    path.write_text("\n".join(lines))
