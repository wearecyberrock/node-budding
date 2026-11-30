"""Build the standalone browser version: the GUI plus the C++ engine compiled to WebAssembly, in one HTML file.

    pip install ziglang==0.14.1      # the compiler used for WebAssembly (bundles libc++ for wasm32-wasi)
    python run.py web                # writes dist/node_budding_lab.html (open it in any browser)
"""

from __future__ import annotations

import base64
import json
import re
import subprocess
import sys
from pathlib import Path

from . import api_spec, build, experiments, knowledge, native
from .store import describe
from .validate import finite

GUI = Path(__file__).resolve().parent / "gui"
WASM_EXPORTS = ["nb_version", "nb_alloc", "nb_last_error", "nb_set_error", "nb_free", "nb_race_new", "nb_race_free",
                "nb_race_step", "nb_race_state", "nb_race_dna", "nb_race_instruct", "nb_race_predict", "nb_race_teach",
                "nb_race_settings", "nb_batch"]


def build_wasm(out: Path) -> Path:
    """Compile the engine for wasm32-wasi with Zig: one thread, C++ throws become a recorded message plus a trap."""
    srcs = [str(build.CORE / f"{s}.cpp") for s in build.SOURCES] + [str(build.CORE / "wasm_shim.cpp")]
    exports = [f"-Wl,--export={name}" for name in WASM_EXPORTS]
    cmd = [sys.executable, "-m", "ziglang", "c++", "-target", "wasm32-wasi", "-O2", "-std=c++17", "-fexceptions",
           "-DNB_BUILD", "-DNB_NO_THREADS", "-mexec-model=reactor", "-s", *exports, *srcs, "-o", str(out)]
    out.parent.mkdir(parents=True, exist_ok=True)
    try:
        subprocess.run(cmd, check=True, timeout=build.BUILD_TIMEOUT)
    except FileNotFoundError as e:
        raise RuntimeError("WebAssembly builds need Zig: pip install ziglang==0.14.1") from e
    return out


def _script_json(name: str, value: object) -> str:
    text = json.dumps(value, separators=(",", ":")).replace("</", "<\\/")
    return f"window.{name}={text};"


def page(wasm: Path, artifact: bool = False) -> str:
    """The whole lab as one HTML document. artifact=True leaves out the document skeleton, which the viewer adds."""
    html = (GUI / "index.html").read_text()
    validation_file = build.ROOT / "results" / "validation.json"
    data = "\n".join([
        _script_json("NB_DESCRIBE", describe("this page")),
        _script_json("NB_OPENAPI", api_spec.openapi("http://127.0.0.1:8765", native.version())),
        _script_json("NB_LLMS", knowledge.llms_txt("http://127.0.0.1:8765")),
        _script_json("NB_VALIDATION", finite(json.loads(validation_file.read_text())) if validation_file.exists() else None),
        _script_json("NB_DATASETS", [experiments.load_digits()]),
        f'window.NB_WASM_B64="{base64.b64encode(wasm.read_bytes()).decode()}";',
    ])
    scripts = (f"<script>\n{data}\n</script>\n<script>\n{(GUI / 'local_api.js').read_text()}</script>\n"
               f"<script>\n{(GUI / 'app.js').read_text()}</script>")
    html = html.replace('<link rel="stylesheet" href="/gui/style.css">', f"<style>\n{(GUI / 'style.css').read_text()}</style>")
    html = html.replace('<script src="/gui/app.js"></script>', scripts)
    for href in ("/llms.txt", "/api/openapi.json", "/api"):
        html = html.replace(f'href="{href}"', 'href="#api-h"')
    if artifact:
        html = re.sub(r"<!doctype html>\s*<html[^>]*>\s*<head>\s*", "", html, flags=re.I)
        html = re.sub(r'<meta charset="utf-8">\s*<meta name="viewport"[^>]*>\s*', "", html)
        html = html.replace("</title>", '</title>\n<meta name="claude:viewport-fit-sides" content="cover">', 1)
        html = re.sub(r"</head>\s*<body>\s*", "", html).replace("</body>\n</html>", "")
    return html


def build_page(out_dir: Path, wasm: Path | None = None, artifact: bool = False) -> Path:
    wasm = wasm or build_wasm(build.build_dir() / "nodebud.wasm")
    out = out_dir / ("node_budding_lab_artifact.html" if artifact else "node_budding_lab.html")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(page(wasm, artifact))
    return out
