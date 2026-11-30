"""The HTTP API, described once: used for /api, /api/openapi.json and the GUI's API console."""

from __future__ import annotations

ENDPOINTS = [
    {"method": "GET", "path": "/api", "does": "Describe the whole program for an agent: ideas, tasks, DNA language, endpoints."},
    {"method": "GET", "path": "/api/ideas", "does": "List Eden's ideas with what each one does."},
    {"method": "POST", "path": "/api/races", "does": "Start a race.",
     "body": {"task": "lights", "mode": "teacher", "seed": 1, "cap": 29, "eden_start": 6, "ideas": {"sleep": True}}},
    {"method": "GET", "path": "/api/races", "does": "List races."},
    {"method": "GET", "path": "/api/races/{id}?detail=summary", "does": "Race state. detail=view adds both networks, detail=full adds the DNA text."},
    {"method": "POST", "path": "/api/races/{id}/step", "does": "Run lessons (a finished race keeps training).", "body": {"lessons": 500, "detail": "summary"}},
    {"method": "POST", "path": "/api/races/{id}/settings", "does": "Change ideas, fairness or task on the running race; the brains keep what they learned.",
     "body": {"ideas": {"sleep": False}, "fair": True, "task": "recite", "mode": "reward"}},
    {"method": "GET", "path": "/api/races/{id}/dna", "does": "Eden's DNA as plain text."},
    {"method": "POST", "path": "/api/races/{id}/dna", "does": "Run DNA instructions on Eden, one per line.", "body": {"instructions": "BUD H1\nSET calm on"}},
    {"method": "POST", "path": "/api/races/{id}/predict", "does": "Ask both brains about one input, without teaching them.",
     "body": {"key": "1110000000"}},
    {"method": "POST", "path": "/api/races/{id}/teach", "does": "Give both brains your own lessons.", "body": {"examples": [{"key": "1100000000", "y": 2}]}},
    {"method": "DELETE", "path": "/api/races/{id}", "does": "End a race."},
    {"method": "POST", "path": "/api/batch", "does": "Run many races and summarize who finished first (with an ideas-off control).",
     "body": {"config": {"task": "lights"}, "races": 20}},
    {"method": "POST", "path": "/api/datasets", "does": "Upload a dataset, then race on it with {\"dataset\": name}.",
     "body": {"name": "xor", "examples": [{"x": [0, 0], "y": 0}, {"x": [0, 1], "y": 1}, {"x": [1, 0], "y": 1}, {"x": [1, 1], "y": 0}]}},
    {"method": "GET", "path": "/api/datasets", "does": "List uploaded datasets."},
    {"method": "GET", "path": "/api/validation", "does": "The latest validation results (python run.py validate writes them)."},
    {"method": "GET", "path": "/llms.txt", "does": "Plain-text guide for language models."},
]


def openapi(base_url: str, version: str) -> dict:
    paths: dict = {}
    for e in ENDPOINTS:
        path = e["path"].split("?")[0]
        op: dict = {"summary": e["does"], "responses": {"200": {"description": "JSON result"}, "400": {"description": "{\"error\": ...}"}}}
        if "{id}" in path:
            op["parameters"] = [{"name": "id", "in": "path", "required": True, "schema": {"type": "string"}, "example": "r1"}]
        if "body" in e:
            op["requestBody"] = {"content": {"application/json": {"schema": {"type": "object"}, "example": e["body"]}}}
        paths.setdefault(path, {})[e["method"].lower()] = op
    return {"openapi": "3.0.3", "info": {"title": "Node Budding", "version": version}, "servers": [{"url": base_url}], "paths": paths}
