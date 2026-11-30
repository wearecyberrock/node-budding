"""HTTP API and GUI server (standard library only). Binds to 127.0.0.1 unless told otherwise."""

from __future__ import annotations

import json
import re
import threading
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any, Callable
from urllib.parse import parse_qs, urlparse

from . import api_spec, build, knowledge, native
from .experiments import load_digits
from .store import BadRequest, NotFound, Store, describe

GUI = Path(__file__).resolve().parent / "gui"
MAX_BODY = 8 * 1024 * 1024
TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8",
         ".svg": "image/svg+xml"}

Route = tuple[str, "re.Pattern[str]", Callable[..., Any]]


def build_routes(store: Store, base: Callable[[], str]) -> list[Route]:
    def rid(pattern: str) -> re.Pattern[str]:
        return re.compile("^" + pattern.replace("{id}", r"(?P<id>r\d+)") + "$")

    return [
        ("GET", rid("/api"), lambda q, b: describe(base())),
        ("GET", rid("/api/openapi.json"), lambda q, b: api_spec.openapi(base(), native.version())),
        ("GET", rid("/api/ideas"), lambda q, b: knowledge.ideas_list()),
        ("GET", rid("/api/races"), lambda q, b: store.list()),
        ("POST", rid("/api/races"), lambda q, b: store.create(b)),
        ("GET", rid("/api/races/{id}"), lambda q, b, id: store.state(id, q.get("detail", "summary"))),
        ("DELETE", rid("/api/races/{id}"), lambda q, b, id: store.delete(id)),
        ("POST", rid("/api/races/{id}/step"), lambda q, b, id: store.step(id, b.get("lessons", 1), b.get("detail", "summary"))),
        ("POST", rid("/api/races/{id}/settings"), lambda q, b, id: store.settings(id, b)),
        ("GET", rid("/api/races/{id}/dna"), lambda q, b, id: store.dna(id)),
        ("POST", rid("/api/races/{id}/dna"), lambda q, b, id: store.instruct(id, b.get("instructions", ""))),
        ("POST", rid("/api/races/{id}/predict"), lambda q, b, id: store.predict(id, b)),
        ("POST", rid("/api/races/{id}/teach"), lambda q, b, id: store.teach(id, b.get("examples"))),
        ("POST", rid("/api/batch"), lambda q, b: store.batch(b)),
        ("GET", rid("/api/datasets"), lambda q, b: store.datasets()),
        ("POST", rid("/api/datasets"), lambda q, b: store.add_dataset(b)),
        ("GET", rid("/llms.txt"), lambda q, b: knowledge.llms_txt(base())),
        ("GET", rid("/api/validation"), lambda q, b: validation_results()),
    ]


def validation_results() -> dict:
    path = build.ROOT / "results" / "validation.json"
    if not path.exists():
        return {"available": False, "how": "run: python run.py validate"}
    from .validate import finite
    return finite(json.loads(path.read_text()))


class Handler(BaseHTTPRequestHandler):
    routes: list[Route] = []
    server_version = "nodebud"

    def log_message(self, fmt: str, *args: Any) -> None:  # quiet by default
        pass

    def _send(self, code: int, body: Any, ctype: str | None = None) -> None:
        if isinstance(body, (dict, list)):
            data, ctype = json.dumps(body).encode(), "application/json"
        elif isinstance(body, str):
            data, ctype = body.encode(), ctype or "text/plain; charset=utf-8"
        else:
            data = body
        self.send_response(code)
        self.send_header("Content-Type", ctype or "application/octet-stream")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def _body(self) -> dict:
        n = int(self.headers.get("Content-Length") or 0)
        if n > MAX_BODY:
            raise BadRequest("request body too large")
        raw = self.rfile.read(n) if n else b""
        if not raw.strip():
            return {}
        try:
            value = json.loads(raw)
        except json.JSONDecodeError as e:
            raise BadRequest(f"body is not valid JSON: {e}") from e
        if not isinstance(value, dict):
            raise BadRequest("body must be a JSON object")
        return value

    def _static(self, path: str) -> bool:
        name = "index.html" if path in ("/", "/index.html") else path.removeprefix("/gui/")
        target = (GUI / name).resolve()
        if path != "/" and not path.startswith("/gui/") and path != "/index.html":
            return False
        if GUI not in target.parents or not target.is_file():
            return False
        self._send(200, target.read_bytes(), TYPES.get(target.suffix, "application/octet-stream"))
        return True

    def _dispatch(self, method: str) -> None:
        url = urlparse(self.path)
        query = {k: v[-1] for k, v in parse_qs(url.query).items()}
        try:
            if method == "GET" and self._static(url.path):
                return
            for m, pattern, fn in self.routes:
                match = pattern.match(url.path)
                if m != method or not match:
                    continue
                body = self._body() if method == "POST" else {}
                self._send(200, fn(query, body, **match.groupdict()))
                return
            self._send(404, {"error": f"no endpoint {method} {url.path}; see GET /api"})
        except NotFound as e:
            self._send(404, {"error": e.args[0] if e.args else "not found"})
        except (BadRequest, native.EngineError, ValueError, TypeError) as e:
            self._send(400, {"error": str(e)})

    def do_GET(self) -> None:
        self._dispatch("GET")

    def do_POST(self) -> None:
        self._dispatch("POST")

    def do_DELETE(self) -> None:
        self._dispatch("DELETE")


def make_server(host: str = "127.0.0.1", port: int = 8765, store: Store | None = None) -> ThreadingHTTPServer:
    if store is None:
        store = Store()
        store.add_dataset(load_digits())
    httpd = ThreadingHTTPServer((host, port), Handler)
    shown = "127.0.0.1" if host in ("0.0.0.0", "") else host
    def base() -> str:
        return f"http://{shown}:{httpd.server_address[1]}"

    handler = type("BoundHandler", (Handler,), {"routes": build_routes(store, base)})
    httpd.RequestHandlerClass = handler
    return httpd


def serve(host: str = "127.0.0.1", port: int = 8765, open_browser: bool = False) -> None:
    native.lib()  # build the engine before the first request
    httpd = make_server(host, port)
    url = f"http://{'127.0.0.1' if host in ('0.0.0.0', '') else host}:{httpd.server_address[1]}"
    print(f"Node Budding running at {url}  (API: {url}/api, agents: {url}/llms.txt). Ctrl+C stops it.")
    if host not in ("127.0.0.1", "localhost"):
        print("warning: the API has no login; anyone who can reach this address can drive it.")
    if open_browser:
        threading.Timer(0.6, lambda: webbrowser.open(url)).start()
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        httpd.server_close()
