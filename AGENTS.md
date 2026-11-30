# Node Budding

A self-contained research simulation, not part of the Hermes agent: Eden (a self-growing network)
races a standard backprop network. Read `README.md` first.

- **Engine:** C++17 in `core/` (one class per idea area: `eden_grow.cpp`, `eden_memory.cpp`,
  `eden_chem.cpp`, `eden_dna.cpp`). The C API in `core/nodebud.h` is JSON in, JSON out.
- **Python:** `python/nodebud/` (ctypes binding, stdlib HTTP server, MCP server, validation).
  `knowledge.py` is the single source for every explanation; change wording there.
- **Run:** `python run.py gui` (builds the engine on first use), `python run.py mcp` for agents.
- **Test:** `cmake -S . -B build && cmake --build build && build/nodebud_tests` (mechanism tests),
  `python -m unittest discover -s tests` from this folder (Python API tests),
  `python run.py validate` (held-out races 101-130; rewrites `results/`).
- **Rules:** tune settings only on races 1-20; report on 101-130. A learning change means
  re-running validation and updating `results/` and the README numbers in the same commit.
