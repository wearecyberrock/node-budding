"""Compile the C++ engine into a shared library, with CMake if present, else the compiler directly."""

from __future__ import annotations

import os
import platform
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CORE = ROOT / "core"
BUILD_TIMEOUT = 1800  # seconds; a full build takes well under a minute
SOURCES = ["json", "tasks", "standard", "eden_core", "eden_grow", "eden_memory", "eden_chem", "eden_dna", "eden_myelin", "race", "capi"]


def _lib_name() -> str:
    system = platform.system()
    if system == "Windows":
        return "nodebud.dll"
    if system == "Darwin":
        return "libnodebud.dylib"
    return "libnodebud.so"


def build_dir() -> Path:
    return Path(os.environ.get("NODEBUD_BUILD_DIR", ROOT / "build"))


def library_path() -> Path:
    return build_dir() / _lib_name()


def _compile_direct(out: Path) -> None:
    srcs = [str(CORE / f"{s}.cpp") for s in SOURCES]
    if platform.system() == "Windows" and shutil.which("cl"):
        cmd = ["cl", "/nologo", "/O2", "/std:c++17", "/EHsc", "/LD", "/DNB_BUILD", f"/I{CORE}", *srcs, f"/Fe:{out}"]
    else:
        cxx = os.environ.get("CXX") or shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
        if not cxx:
            raise RuntimeError("no C++ compiler found: install g++, clang++ or Visual Studio Build Tools, or set CXX")
        cmd = [cxx, "-std=c++17", "-O2", "-shared", "-fPIC", "-DNB_BUILD", "-fvisibility=hidden", f"-I{CORE}", *srcs, "-o", str(out)]
        if platform.system() != "Windows":
            cmd.append("-pthread")
    subprocess.run(cmd, check=True, cwd=out.parent, timeout=BUILD_TIMEOUT)


def build(force: bool = False) -> Path:
    """Build libnodebud and return its path."""
    out = library_path()
    if out.exists() and not force:
        return out
    out.parent.mkdir(parents=True, exist_ok=True)
    if shutil.which("cmake"):
        subprocess.run(["cmake", "-S", str(ROOT), "-B", str(out.parent), "-DCMAKE_BUILD_TYPE=Release"], check=True,
                       stdout=subprocess.DEVNULL, timeout=BUILD_TIMEOUT)
        subprocess.run(["cmake", "--build", str(out.parent), "--config", "Release", "-j", str(os.cpu_count() or 2)], check=True,
                       timeout=BUILD_TIMEOUT)
        for candidate in (out, out.parent / "Release" / out.name):
            if candidate.exists():
                if candidate != out:
                    shutil.copy2(candidate, out)
                return out
    _compile_direct(out)
    return out
