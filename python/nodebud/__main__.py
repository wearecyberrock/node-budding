"""Command line: python -m nodebud <command>. Run with no command for help."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from . import build, native


def _ideas_off(text: str | None) -> dict:
    return {k.strip(): False for k in (text or "").split(",") if k.strip()}


def _config(a: argparse.Namespace) -> dict:
    cfg = {"task": a.task, "mode": a.mode, "cap": a.cap, "ideas": _ideas_off(a.ideas_off)}
    if a.same_size:
        cfg["eden_start"] = "same"
    return cfg


def cmd_race(a: argparse.Namespace) -> None:
    race = native.Race({**_config(a), "seed": a.seed, "control": True})
    step = max(1, a.lessons // 10)
    print("lesson   Eden        Standard    Ideas off   (can count to / finished at)")
    for _ in range(10):
        race.step(step)
        s = race.state()
        cells = []
        for k in ("eden", "std", "ctrl"):
            v = s["sides"][k]
            done = f"@{v['result']['lesson']}" if v["result"] else ""
            cells.append(f"{v['reach']:>3} {done:<8}")
        print(f"{s['lesson']:>6}   " + "".join(c.ljust(12) for c in cells))


def cmd_batch(a: argparse.Namespace) -> None:
    res = native.batch({**_config(a), "control": True}, list(range(a.first, a.first + a.races)))
    s = res["summary"]
    print(json.dumps({"wins": s["wins"], **{k: s[k] for k in ("eden", "std", "ctrl")}}, indent=1))


def cmd_validate(a: argparse.Namespace) -> None:
    from . import validate
    out = Path(a.out)
    validate.run_all(out, quick=a.quick)
    print(f"wrote {out / 'REPORT.md'}")


def cmd_serve(a: argparse.Namespace) -> None:
    from .server import serve
    serve(a.host, a.port, open_browser=a.cmd == "gui")


def cmd_mcp(a: argparse.Namespace) -> None:
    from .mcp_server import run
    run(a.server)


def cmd_describe(a: argparse.Namespace) -> None:
    from .store import describe
    print(json.dumps(describe("http://127.0.0.1:8765"), indent=1))


def cmd_web(a: argparse.Namespace) -> None:
    from . import web
    out = web.build_page(Path(a.out), Path(a.wasm) if a.wasm else None, artifact=a.artifact)
    print(f"wrote {out}")


COMMANDS = {
    "build": lambda a: print(build.build(force=a.force)),
    "gui": cmd_serve, "serve": cmd_serve, "race": cmd_race, "batch": cmd_batch,
    "validate": cmd_validate, "mcp": cmd_mcp, "describe": cmd_describe, "web": cmd_web,
}


def main(argv: list[str] | None = None) -> None:
    p = argparse.ArgumentParser(prog="python -m nodebud", description="Node Budding: Eden vs a standard AI.")
    sub = p.add_subparsers(dest="cmd")
    b = sub.add_parser("build", help="compile the C++ engine")
    b.add_argument("--force", action="store_true")
    for name, help_ in (("gui", "start the server and open the live GUI"), ("serve", "start the HTTP API (and GUI) without opening a browser")):
        s = sub.add_parser(name, help=help_)
        s.add_argument("--host", default="127.0.0.1")
        s.add_argument("--port", type=int, default=8765)
    for name, help_ in (("race", "run one race in the terminal"), ("batch", "run many races and summarize")):
        r = sub.add_parser(name, help=help_)
        r.add_argument("--task", default="lights", choices=["lights", "recite"])
        r.add_argument("--mode", default="teacher", choices=["teacher", "reward"])
        r.add_argument("--cap", type=int, default=29)
        r.add_argument("--same-size", action="store_true", help="Eden starts as big as the standard AI")
        r.add_argument("--ideas-off", help="comma-separated ideas to switch off, e.g. sleep,shortcuts")
        if name == "race":
            r.add_argument("--seed", type=int, default=1)
            r.add_argument("--lessons", type=int, default=6000)
        else:
            r.add_argument("--races", type=int, default=20)
            r.add_argument("--first", type=int, default=1, help="first race number")
    v = sub.add_parser("validate", help="run the validation suite and write results/REPORT.md")
    v.add_argument("--quick", action="store_true", help="8 races per row instead of 30")
    v.add_argument("--out", default=str(build.ROOT / "results"))
    m = sub.add_parser("mcp", help="run as an MCP server on stdio, for AI agents")
    m.add_argument("--server", help="URL of a running nodebud server to share races with")
    sub.add_parser("describe", help="print the program description agents read")
    w = sub.add_parser("web", help="build the standalone browser version (engine in WebAssembly; needs pip install ziglang)")
    w.add_argument("--out", default=str(build.ROOT / "dist"))
    w.add_argument("--wasm", help="use an already built nodebud.wasm")
    w.add_argument("--artifact", action="store_true", help="leave out the document skeleton (for the claude.ai viewer)")
    a = p.parse_args(argv)
    handler = COMMANDS.get(a.cmd)
    if handler is None:
        p.print_help(sys.stderr)
        return
    handler(a)


if __name__ == "__main__":
    main()
