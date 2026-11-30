# Eden Node Lab

**AI Node Budding** — Shakir's self-replicating neural network architecture implemented as a native C++ application with an interactive visual lab, an HTTP API, and a live AI-readable journal for automated agent analysis.

---

## 1. Quick Start on Windows

### Desktop App (One Click)
A desktop shortcut named **"Eden Node Lab"** is on your Desktop.
Double-click it to launch the app:
- It opens immediately in its own clean window (runs via Microsoft Edge / Chrome in native app mode).
- It runs the self-growing C++ engine locally at high speed.
- When you close the window, the app shuts down cleanly.
- Target executable: `dist\EdenNodeLab\EdenNode.exe`

### Command Line / Agent Runner
For scripts, automated runs, or terminal usage, use `eden-node.exe`:

```powershell
cd "C:\Users\shaki\Desktop\EDEN NODE PROJECT\node_budding\dist\EdenNodeLab"

# Run a single race in the terminal (outputs JSON + updates results/live/)
.\eden-node.exe race --task lights --cap 100 --lessons 20000

# Run a batch of 20 races across multiple seeds
.\eden-node.exe batch --task lights --cap 100 --races 20

# View the latest live markdown report
.\eden-node.exe report

# Start the background server manually
.\eden-node.exe serve --port 8765 --open
```

---

## 2. Deploying on the Eden Server (VPS `srv2054668`)

The Linux version runs as an independent 24/7 background service right next to `eleveden.service` and `hermes-gateway.service`.

### One-line deployment:
On your Ubuntu server:
```bash
cd "/opt/Elevedenbot/ElevEden Platform/node_budding" # or your chosen directory
sudo bash app/build_linux.sh --install
```

### What `--install` does:
1. Compiles the C++ engine and `eden-node` executable using standard `g++` (zero Python or CMake required).
2. Generates a secure random access token in `/etc/eden-node.env`.
3. Installs and enables the `eden-node.service` systemd daemon.
4. Starts the lab running 24/7 on port `8765`.
5. Prints your private web link: `http://YOUR_SERVER_IP:8765/?token=YOUR_TOKEN`.

---

## 3. Real-Time AI Agent Integration

Any AI agent (Hermes, Antigravity, Claude, or custom scripts) can observe, evaluate, and control Eden Node Lab in real time without needing browser interaction.

### Live Journal on Disk:
The engine continuously streams its progress to `results/live/`:
- **`report.md`**: Human- and LLM-readable summary of every open and finished race, complete with plain-language verdicts (e.g. `EDEN WINS: full marks at lesson 30 vs 40`).
- **`summary.json`**: Structured snapshot of all active races, test accuracies, neuron counts, and streaks.
- **`events.jsonl`**: Real-time event stream logging births of buds, nodenite surges, DNA rewrites, full marks milestones, and completions.
- **`history.jsonl`**: Archive of all finished races.

### HTTP Endpoints for AI Agents:
- `GET /api/agent/report` → Returns the markdown report directly.
- `GET /api/agent/summary` → Returns the structured JSON summary.
- `GET /api/agent/events?since=N` → Polls new events since sequence number `N`.
- `POST /api/races` → Starts a new race with custom hyperparameters.
- `POST /api/races/{id}/dna` → Allows an AI agent to edit Eden's DNA instructions dynamically (e.g. `GROW class=5`, `SET calm on`).
- `GET /llms.txt` → Machine-readable overview of the whole architecture and endpoints.

---

## 4. Rebuilding

If you edit the C++ core files or want to rebuild from source:
- **Windows**: Run `powershell -ExecutionPolicy Bypass -File app\build_windows.ps1`
- **Linux**: Run `bash app/build_linux.sh`
