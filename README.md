# Node Budding

Shakir's **AI Node Budding** idea as a working program. Two brains get the same lessons:

- **Eden** grows and edits itself. Its neurons bud mutated copies along the paths that earn reward. It keeps
  short-term (RAM) and long-term memories, releases chemical signals (nodenites and a brain-wide base chemical),
  sends memory nites along its paths, and has an observer neuron that rewrites its text DNA.
- **The standard AI** is a normal fixed network trained by backprop, the way most AI learns today.

Both are capped at the same number of thinking neurons, and a brain wins by holding full marks for 50 lessons
in a row. The engine is C++ with a C API. Python adds a live GUI, an HTTP API, an MCP server for AI agents, and
the validation suite.

## Run it

You need Python 3.9+ and a C++17 compiler (g++, clang++, or Visual Studio Build Tools on Windows). CMake is
optional. The engine compiles itself the first time you run anything.

```
python run.py gui        # opens the live lab at http://127.0.0.1:8765
python run.py race       # one race in the terminal
python run.py batch --races 20 --cap 100 --same-size
python run.py validate   # the full validation suite, about 20 minutes; rewrites results/
python run.py mcp        # MCP server on stdio, for AI agents
```

## What validation found

Full tables: [`results/REPORT.md`](results/REPORT.md). Settings were tuned on races 1-20; everything below is
races 101-130, never used for tuning. Each idea was switched off on its own and every race compared with full
Eden; a verdict needs p < 0.05 on a two-sided sign test.

| Race | Eden | Standard AI | Eden, ideas off | Eden first / standard first |
|---|---|---|---|---|
| Count the lights, told the answer | 2,535 | 5,255 | 6,260 | 30 / 0 |
| Same, Eden starts the same size | 3,765 | 5,845 | 6,000 | 30 / 0 |
| Same, Eden with no memory at all | 4,125 | 5,845 | 6,260 | 29 / 1 |
| Say the next number, told the answer | 70 | 100 | 240 | 29 / 0 |
| Say the next number, only right/wrong | 620 | 760 | 2,715 | 18 / 12 (p = 0.36, not clear) |
| Count the lights, only right/wrong (accuracy after 40,000 lessons) | 63.0% | 50.1% | 50.4% | 23 / 7 |

The first five rows count lessons until a brain held full marks. Eden also won at every neuron cap tried
(20, 50, 100, 250 and 1,000), whether it started small or at the standard AI's size.

**Which ideas did the work:**

| Idea | Count the lights (told) | Next number (told) | Count the lights (right/wrong only) |
|---|---|---|---|
| Neurons grow wires by mutation | helps | no clear effect | no clear effect |
| Budding from the winning path | helps | no clear effect | helps |
| RAM neurons (short-term memory) | helps | helps | helps |
| Long-term memory neurons | helps | helps | helps |
| Base chemical signal | helps | no clear effect | helps |
| Observer (smart) neuron | helps | no clear effect | no clear effect |
| Memories as tests | helps (p = 0.04) | no clear effect | no clear effect |
| Sleep | no clear effect | no clear effect | **hurts** |
| Dormant genes, shortcuts, DNA cleanup, nodenites, memory nites | no clear effect | no clear effect | no clear effect |

The mechanism tests (`tests/test_core.cpp`, 35 checks) show every idea does what it claims: nodenites gather on
neurons that earn reward, memory nites raise the right answer's probability, buds keep the network's answers,
and so on. "No clear effect" means it works mechanically but didn't measurably speed up learning on these tasks.

**Read the results with these limits in mind:**

- **This is a small simulation.** The neuron caps run from 20 to 1,000 and the tasks are simple. Results at real
  scale could go either way.
- **Results count lessons, not computer time.** Eden does more work per lesson than the standard AI.
- **The standard AI is a plain baseline.** It uses one learning rate (0.01) with the best decay schedule of four
  tried. A more carefully tuned network might close some of the gap, especially at large caps, where its
  results get worse.
- **Counts 0, 1, 9 and 10 are taught and tested on the same patterns.** They have only 1 or 10 patterns each.
  When single-lamp patterns were held out, no brain learned them even after 30,000 lessons, so all three brains
  learn patterns rather than truly counting.
- **"Say the next number" is a 10-fact lookup.** Memory is built to win it.

## How each idea works

| Idea | What the code does | Where |
|---|---|---|
| Budding from the winning path | After a rewarded answer, trace the strongest chain of neurons behind it. A proven neuron under load buds a mutated copy (weak wires dropped, outgoing weight split so the answer barely changes). Half the buds also grow random wires. After 150 lessons bud and parent are knocked out in turn; one that adds no reward loses. | `core/eden_grow.cpp` |
| Mutation wires | Every 20 lessons a random neuron grows a zero-strength wire. Trial wires learn at 0.2x speed for 100 lessons; weak ones are pruned. | `eden_grow.cpp` |
| Node IDs and text DNA | Every neuron and wire has a permanent ID and lineage. `GET /api/races/{id}/dna` returns the whole brain as text. | `core/eden_dna.cpp` |
| DNA instructions | A small language (BUD, GROW, WIRE, PRUNE, RETIRE, WAKE, MERGE, REMEMBER, SEND, SET, SLEEP) that the observer, you, or an agent can run on Eden. | `eden_dna.cpp` |
| RAM neurons | A surprising pattern is stored at once by its text ID. The exact pattern switches the neuron on and pushes its answer. Forgotten after 150 unused lessons. | `core/eden_memory.cpp` |
| Long-term memory | 16 entries per neuron, up to 3 neurons. RAM memories that come back are moved here. | `eden_memory.cpp` |
| Sleep | Every 200 lessons, replay memories to train the wiring. Absorbed memories are freed; stubborn ones trigger budding or wake a dormant gene. | `eden_memory.cpp` |
| Dormant genes | Losers stay in the DNA with their weights and can be re-expressed with the same ID. | `eden_grow.cpp` |
| Memories as tests | A neuron isn't removed if that would break something learned from memory. | `eden_memory.cpp` |
| Shortcuts that harden | A missing eye-to-answer wire that training keeps pulling on opens as a trial; if it carries signal it becomes permanent. | `eden_grow.cpp` |
| DNA cleanup | Two neurons computing the same thing are merged. | `eden_grow.cpp` |
| Nodenites | Particles drift between neurons as noise, more often toward neurons that earn reward. Where they gather, learning is up to 1.9x stronger and they try weak wires. | `core/eden_chem.cpp` |
| Base chemical | A brain-wide learning strength: full while Eden makes mistakes, down to a quarter as reward rises. | `core/eden_core.cpp` |
| Memory nites | Carry one memory along its path, teaching each neuron they pass, and leave a scent that draws nodenites. | `eden_memory.cpp` |
| Observer neuron | Every 50 lessons, writes DNA instructions: sets nodenite production, moves recurring memories to long-term, buds or grows a neuron for the answer Eden gets wrong most, sends memory nites, and pauses rewiring when doing well. With only right/wrong feedback it holds off on rebuilding until reward reaches 50%. | `eden_chem.cpp` |
| Reward system | Teacher mode tells the right answer; reward mode only says right (+1) or wrong (0), and both brains learn by REINFORCE with a baseline. Eden's tournaments, path credit, nodenites, base chemical and observer all run on reward. | `eden_core.cpp`, `core/standard.cpp` |

## For AI agents and scripts

- **`GET /api`** describes the whole program: ideas, tasks, the DNA language, every endpoint with an example.
  There's also `GET /api/openapi.json` and `GET /llms.txt`.
- **Main endpoints:** `POST /api/races`, `POST /api/races/{id}/step`, `POST /api/races/{id}/predict`,
  `POST /api/races/{id}/teach`, `POST /api/races/{id}/dna`, `POST /api/races/{id}/settings` (change a race
  without restarting it), `POST /api/batch`, and `POST /api/datasets` (race on your own data).
- **MCP:** `python run.py mcp` serves 12 tools on stdio. Add `--server http://127.0.0.1:8765` to share races with
  an open GUI. For Claude Code: `claude mcp add nodebud -- python /path/to/node_budding/run.py mcp`.
- **C:** `core/nodebud.h`. See `examples/c_demo.c` (the CMake target `c_demo`).

```
curl -s -X POST localhost:8765/api/races -d '{"task":"lights","cap":100,"eden_start":"same"}'
curl -s -X POST localhost:8765/api/races/r1/step -d '{"lessons":3000}'
curl -s -X POST localhost:8765/api/races/r1/dna -d '{"instructions":"GROW class=5\nSET calm on"}'
```

## Layout

```
core/          C++ engine and C API (nodebud.h)
python/nodebud native.py (ctypes), server.py (HTTP + GUI), mcp_server.py, validate.py, report.py,
               knowledge.py (every explanation), gui/ (the live lab)
tests/         test_core.cpp (mechanisms), test_api.py (binding, HTTP, MCP)
examples/      c_demo.c
results/       REPORT.md and validation.json from the last validation run
```

Tests: `cmake -S . -B build && cmake --build build && build/nodebud_tests`, then
`python -m unittest discover -s tests`.
