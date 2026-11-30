"""Launcher: python run.py gui | serve | race | batch | validate | mcp | build | describe"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "python"))

from nodebud.__main__ import main

main()
