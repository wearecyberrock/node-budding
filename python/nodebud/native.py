"""ctypes binding to the C++ engine (libnodebud). Builds the library on first use."""

from __future__ import annotations

import ctypes
import json
import os
import sys
import threading
import weakref
from pathlib import Path
from typing import Any

from . import build

_lib: ctypes.CDLL | None = None
_load_lock = threading.Lock()


class EngineError(RuntimeError):
    """The engine refused a request; the message says why."""


def _bind(lib: ctypes.CDLL) -> ctypes.CDLL:
    text = ctypes.c_void_p  # returned strings are freed with nb_free, so keep the raw pointer
    sigs = {
        "nb_version": ([], ctypes.c_char_p),
        "nb_last_error": ([], ctypes.c_char_p),
        "nb_free": ([ctypes.c_void_p], None),
        "nb_race_new": ([ctypes.c_char_p], ctypes.c_int),
        "nb_race_free": ([ctypes.c_int], None),
        "nb_race_step": ([ctypes.c_int, ctypes.c_int], ctypes.c_int),
        "nb_race_state": ([ctypes.c_int, ctypes.c_char_p], text),
        "nb_race_dna": ([ctypes.c_int], text),
        "nb_race_instruct": ([ctypes.c_int, ctypes.c_char_p], text),
        "nb_race_predict": ([ctypes.c_int, ctypes.c_char_p], text),
        "nb_race_teach": ([ctypes.c_int, ctypes.c_char_p], text),
        "nb_race_settings": ([ctypes.c_int, ctypes.c_char_p], text),
        "nb_batch": ([ctypes.c_char_p], text),
    }
    for name, (args, res) in sigs.items():
        fn = getattr(lib, name)
        fn.argtypes = args
        fn.restype = res
    return lib


def lib() -> ctypes.CDLL:
    """Load the engine, building it first if no compiled copy exists."""
    global _lib
    with _load_lock:
        if _lib is None:
            path = Path(os.environ["NODEBUD_LIB"]) if os.environ.get("NODEBUD_LIB") else build.library_path()
            if not path.exists():
                print("nodebud: compiling the C++ engine (one time)...", file=sys.stderr)
                path = build.build()
            _lib = _bind(ctypes.CDLL(str(path)))
        return _lib


def _take(ptr: int | None) -> str:
    if not ptr:
        raise EngineError(lib().nb_last_error().decode("utf-8", "replace"))
    try:
        return ctypes.string_at(ptr).decode("utf-8", "replace")
    finally:
        lib().nb_free(ptr)


def _enc(value: Any) -> bytes:
    return (value if isinstance(value, str) else json.dumps(value)).encode()


def version() -> str:
    return lib().nb_version().decode()


def batch(config: dict, seeds: list[int], threads: int | None = None) -> dict:
    req = {"config": config, "seeds": seeds, "threads": threads or os.cpu_count() or 1}
    return json.loads(_take(lib().nb_batch(_enc(req))))


class Race:
    """One race between Eden and the standard AI (and optionally the ideas-off control)."""

    def __init__(self, config: dict | None = None):
        self.config = dict(config or {})
        self.handle = lib().nb_race_new(_enc(self.config))
        if not self.handle:
            raise EngineError(lib().nb_last_error().decode("utf-8", "replace"))
        # frees the C++ race when this object goes away, and once at interpreter exit
        self._free = weakref.finalize(self, lib().nb_race_free, self.handle)

    def close(self) -> None:
        self._free()
        self.handle = 0

    def step(self, lessons: int = 1) -> int:
        n = lib().nb_race_step(self.handle, int(lessons))
        if n < 0:
            raise EngineError(lib().nb_last_error().decode("utf-8", "replace"))
        return n

    def state(self, detail: str = "summary") -> dict:
        return json.loads(_take(lib().nb_race_state(self.handle, detail.encode())))

    def dna(self) -> str:
        return _take(lib().nb_race_dna(self.handle))

    def instruct(self, instructions: str) -> dict:
        return json.loads(_take(lib().nb_race_instruct(self.handle, instructions.encode())))

    def predict(self, x: list[float] | None = None, key: str | None = None) -> dict:
        body: dict[str, Any] = {}
        if x is not None:
            body["x"] = x
        if key is not None:
            body["key"] = key
        return json.loads(_take(lib().nb_race_predict(self.handle, _enc(body))))

    def teach(self, examples: list[dict]) -> dict:
        return json.loads(_take(lib().nb_race_teach(self.handle, _enc({"examples": examples}))))

    def settings(self, changes: dict) -> dict:
        return json.loads(_take(lib().nb_race_settings(self.handle, _enc(changes))))
