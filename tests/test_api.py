"""Python-side tests: binding, HTTP API, MCP server. Run from node_budding/: python -m unittest discover -s tests"""

from __future__ import annotations

import json
import sys
import threading
import unittest
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))

from nodebud import mcp_server, native
from nodebud.server import make_server


class BindingTests(unittest.TestCase):
    def test_race_learns_and_keeps_training_after_finish(self) -> None:
        race = native.Race({"task": "recite", "seed": 3})
        race.step(400)
        state = race.state()
        self.assertTrue(state["done"])
        self.assertEqual(state["sides"]["eden"]["reach"], 10)
        self.assertEqual(race.step(50), 50)
        self.assertEqual(race.state()["lesson"], 450)

    def test_bad_config_raises_engine_error(self) -> None:
        with self.assertRaises(native.EngineError):
            native.Race({"cap": 0})
        with self.assertRaises(native.EngineError):
            native.Race({"ideas": {"telepathy": True}})

    def test_live_settings_keep_the_brains(self) -> None:
        race = native.Race({"task": "lights", "seed": 2})
        race.step(300)
        neurons = race.state()["sides"]["eden"]["neurons"]
        state = race.settings({"task": "recite", "ideas": {"sleep": False}, "mode": "reward"})
        self.assertEqual(state["lesson"], 300)
        self.assertEqual(state["task"]["name"], "recite")
        self.assertFalse(state["config"]["ideas"]["sleep"])
        self.assertEqual(state["config"]["mode"], "reward")
        self.assertEqual(state["sides"]["eden"]["neurons"], neurons)


class HttpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.httpd = make_server("127.0.0.1", 0)
        cls.base = f"http://127.0.0.1:{cls.httpd.server_address[1]}"
        threading.Thread(target=cls.httpd.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.httpd.shutdown()
        cls.httpd.server_close()

    def call(self, method: str, path: str, body: dict | None = None) -> tuple[int, object]:
        data = json.dumps(body).encode() if body is not None else None
        req = urllib.request.Request(self.base + path, data=data, method=method)
        try:
            with urllib.request.urlopen(req) as r:
                raw = r.read().decode()
                return r.status, json.loads(raw) if r.headers.get_content_type() == "application/json" else raw
        except urllib.error.HTTPError as e:
            return e.code, json.loads(e.read().decode())

    def test_describe_lists_every_idea_and_endpoint(self) -> None:
        code, d = self.call("GET", "/api")
        self.assertEqual(code, 200)
        self.assertEqual(len(d["ideas"]), 14)
        self.assertTrue(any(e["path"] == "/api/races/{id}/dna" for e in d["endpoints"]))

    def test_race_dna_predict_teach_round_trip(self) -> None:
        _, created = self.call("POST", "/api/races", {"task": "lights", "seed": 5})
        rid = created["id"]
        code, stepped = self.call("POST", f"/api/races/{rid}/step", {"lessons": 500})
        self.assertEqual((code, stepped["ran"]), (200, 500))
        _, dna = self.call("GET", f"/api/races/{rid}/dna")
        self.assertIn("NODE H1", dna)
        _, res = self.call("POST", f"/api/races/{rid}/dna", {"instructions": "SET calm on\nBOGUS"})
        self.assertEqual([r["ok"] for r in res["results"]], [True, False])
        _, ans = self.call("POST", f"/api/races/{rid}/predict", {"key": "1100000000"})
        self.assertIn(ans["eden"]["answer"], range(-1, 11))
        _, taught = self.call("POST", f"/api/races/{rid}/teach", {"examples": [{"key": "1100000000", "y": 2}]})
        self.assertEqual(taught["lesson"], 501)

    def test_errors_are_json_with_reasons(self) -> None:
        code, err = self.call("GET", "/api/races/r999")
        self.assertEqual(code, 404)
        self.assertEqual(err["error"], "no race 'r999'")
        code, err = self.call("POST", "/api/races", {"mode": "dreaming"})
        self.assertEqual(code, 400)
        self.assertIn("mode", err["error"])

    def test_custom_dataset_race(self) -> None:
        xor = [{"x": [a, b], "y": a ^ b} for a in (0, 1) for b in (0, 1)] * 3
        code, _ = self.call("POST", "/api/datasets", {"name": "xor", "examples": xor})
        self.assertEqual(code, 200)
        code, created = self.call("POST", "/api/races", {"dataset": "xor"})
        self.assertEqual(code, 200)
        self.assertEqual(created["state"]["task"]["n_in"], 2)

    def test_gui_is_served_and_paths_cannot_escape(self) -> None:
        code, page = self.call("GET", "/")
        self.assertEqual(code, 200)
        self.assertIn("Node Budding Lab", page)
        code, _ = self.call("GET", "/gui/../server.py")
        self.assertEqual(code, 404)


class McpTests(unittest.TestCase):
    def test_handshake_and_tool_call(self) -> None:
        backend = mcp_server.LocalBackend()
        init = mcp_server.handle({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18"}}, backend)
        self.assertEqual(init["result"]["serverInfo"]["name"], "nodebud")
        self.assertIsNone(mcp_server.handle({"jsonrpc": "2.0", "method": "notifications/initialized"}, backend))
        tools = mcp_server.handle({"jsonrpc": "2.0", "id": 2, "method": "tools/list"}, backend)["result"]["tools"]
        self.assertIn("edit_dna", [t["name"] for t in tools])
        made = mcp_server.handle({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                                  "params": {"name": "create_race", "arguments": {"config": {"task": "recite"}}}}, backend)
        self.assertFalse(made["result"]["isError"])
        bad = mcp_server.handle({"jsonrpc": "2.0", "id": 4, "method": "tools/call",
                                 "params": {"name": "step_race", "arguments": {"race_id": "r42", "lessons": 1}}}, backend)
        self.assertTrue(bad["result"]["isError"])


if __name__ == "__main__":
    unittest.main()
