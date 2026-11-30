# AI Agent Guide: Eden Node Lab

This document explains how AI agents (Hermes, Antigravity, Claude, OpenAI, or local scripts) can monitor, analyse, and steer the Eden Node Lab.

---

## 1. What the System Is

Eden Node Lab simulates Shakir's **AI Node Budding** architecture against standard neural network architectures:
* **Eden (Budding)**: A neural network that replicates its successful backpropagation paths during reward feedback, growing mutated nodes and pruning non-performant pathways from within.
* **Standard AI**: A fixed-topology dense network trained using traditional backpropagation or REINFORCE.
* **Control**: Eden with budding and memory features disabled.

---

## 2. Reading Results for Analysis (Zero-Friction Access)

### Option A: Read Directly From Disk
If your agent process is running on the same machine/server:
- `results/live/report.md`: Markdown summary updated every second. Contains verdicts, comparative lesson tables, accuracy, and recent events. Perfect to read and quote directly in responses.
- `results/live/summary.json`: JSON structure of all active and finished races.
- `results/live/events.jsonl`: Line-delimited JSON stream of system actions.
- `results/live/races/{id}.json`: Granular per-race data.

### Option B: Read Over HTTP
When interacting with a running lab instance (`http://localhost:8765` or remote VPS):
- `GET /api/agent/report` → Get the live markdown report.
- `GET /api/agent/summary` → Get the machine-readable summary.
- `GET /api/agent/events?since={seq}` → Stream recent events.
- `GET /llms.txt` → System instructions and architectural summary for LLMs.

---

## 3. Controlling and Experimenting as an Agent

Agents can design and launch their own experiments through the HTTP API:

### 1. Launch a New Race
```bash
curl -X POST http://127.0.0.1:8765/api/races \
  -H "Content-Type: application/json" \
  -d '{
    "task": "lights",
    "mode": "teacher",
    "cap": 100,
    "seed": 42
  }'
```
Response returns `{"id": "r1", "state": ...}`.

### 2. Step the Simulation
```bash
curl -X POST http://127.0.0.1:8765/api/races/r1/step \
  -H "Content-Type: application/json" \
  -d '{"lessons": 5000}'
```

### 3. Modify Eden's Genetic Instructions (DNA)
Agents can directly instruct Eden's observer neuron to modify behavior:
```bash
curl -X POST http://127.0.0.1:8765/api/races/r1/dna \
  -H "Content-Type: application/json" \
  -d '{
    "instructions": "GROW class=5\nSET calm on"
  }'
```

### 4. A/B Testing Ideas (Ablation)
Test the effect of specific mechanisms (e.g. disabling sleep or budding):
```bash
curl -X POST http://127.0.0.1:8765/api/races/r1/settings \
  -H "Content-Type: application/json" \
  -d '{
    "ideas": {
      "sleep": false,
      "budding": true
    }
  }'
```

---

## 4. CLI Batch Mode for Overnight Benchmarks

Agents with terminal access can execute batches synchronously:
```bash
./eden-node race --task lights --cap 100 --lessons 20000
./eden-node batch --task recite --cap 50 --races 20 --threads 4
```
Results will be automatically recorded to the journal and printed to stdout as JSON.
