"""What the program is, in words. One source for the GUI, the API description, llms.txt and MCP."""

from __future__ import annotations

SUMMARY = (
    "Node Budding races two neural networks on the same lessons. Eden is a network that grows and edits itself: "
    "neurons bud mutated copies along the paths that earn reward, keep short- and long-term memories, release "
    "chemical signals, and an observer neuron rewrites its text DNA. The standard AI is a normal fixed network "
    "trained by backprop. Both are capped at the same number of thinking neurons. A brain wins by holding full "
    "marks for 50 lessons in a row."
)

TASKS = {
    "lights": "Count the lights: 10 lamps, some lit; answer how many are on (0-10). Counts 2-8 are tested on light "
              "patterns never shown in lessons, so passing means it generalized.",
    "recite": "Say the next number: lamp n is lit, answer n+1. Only 10 facts, so memory can win outright; it is a "
              "demo of memory, not of learning.",
    "math": "Math addition: A + B (0-5 + 0-5 = 0-10) using 12 input signals. Tests arithmetic learning and generalization.",
    "colors": "Color vision: 3 RGB sensor inputs with jitter classified into 8 color categories.",
    "letters": "Alphabet sequence: 26 letters of the alphabet (one-hot). Predict what comes next: A->B, ..., Z->A.",
    "custom": "Your own data, sent through the API: any number of inputs, answers 0..K-1. 20% of each answer's "
              "examples are held back as the test.",
}

MODES = {
    "teacher": "After each guess the brain is told the right answer (supervised learning).",
    "reward": "After each guess the brain is only told right (+1) or wrong (0). It has to explore and learn from "
              "reward alone (reinforcement learning; the standard AI uses REINFORCE with a baseline).",
}

IDEAS = {
    "budding": ("Budding from the winning path",
                "When an answer earns reward, Eden traces the strongest chain of neurons behind it. A proven neuron "
                "under heavy load buds: it copies itself, drops its weak wires and mutates. Every other bud also grows "
                "random new wires. After 150 lessons bud and parent are knocked out in turn; one that adds no reward "
                "loses."),
    "mutation": ("Neurons grow wires by mutation",
                 "Every 20 lessons a random neuron grows a new wire at zero strength. It learns gently for its first "
                 "100 lessons; wires still weak after 300 are pruned."),
    "ram": ("RAM neurons (short-term memory)",
            "A surprising pattern is stored at once, by its text ID, in one of 6 RAM neurons wired to the right "
            "answer. When that exact pattern returns, the decoder switches the neuron on and it pushes the answer. "
            "An entry unused for 150 lessons is forgotten."),
    "ltm": ("Long-term memory neurons",
            "Each long-term neuron holds 16 entries, up to 3 neurons. A RAM memory that came back is moved here by the "
            "observer. Entries stay until the wiring has absorbed them and the space is needed."),
    "sleep": ("Sleep",
              "Every 200 lessons Eden replays its memories to train its own wiring. Memories the wiring can now answer "
              "alone are absorbed. One that still won't absorb after two sleeps makes the neurons on its path bud, or "
              "wakes a dormant gene for that answer."),
    "dormant": ("Dormant genes",
                "A neuron that loses is kept in the DNA as a dormant gene with its wiring, and can be switched back on "
                "with the same ID and weights."),
    "regression": ("Memories as tests",
                   "Before a neuron is removed, Eden checks that everything it learned from memory still gets the right "
                   "answer without it. If something would break, the neuron stays."),
    "shortcuts": ("Shortcuts that harden",
                  "If training keeps pulling on an eye-to-answer wire that doesn't exist, Eden opens a trial shortcut. "
                  "Shortcuts that carry real signal after 150 lessons become permanent; the rest close."),
    "cleanup": ("DNA cleanup",
                "During sleep Eden reads its DNA for two neurons that compute the same thing and merges them, freeing a "
                "slot."),
    "nodenites": ("Nodenites",
                  "Chemical particles that drift between neurons as noise. They move more often toward neurons on paths "
                  "that earn reward, raise learning where they gather (up to 1.9x), add a little noise there while "
                  "learning, and now and then try a weak new wire. The observer sets how many are made."),
    "base_chem": ("Base chemical signal",
                  "A brain-wide level that scales all of Eden's learning. It stays at full strength while Eden makes "
                  "mistakes and falls to a quarter as reward rises, so learned wiring settles instead of wobbling."),
    "memnites": ("Memory nites",
                 "Messengers that carry one memory along the neurons on its path, teaching each neuron they pass, and "
                 "leave a scent that draws nodenites there."),
    "observer": ("Observer (smart) neuron",
                 "Watches reward and writes DNA instructions: sets nodenite production, moves recurring RAM memories to "
                 "long-term memory, finds the answer Eden gets wrong most and buds or grows a neuron aimed at it, sends "
                 "memory nites, turns calm mode on when doing well, and holds off on rebuilding while reward is too low "
                 "to learn from. It takes one neuron slot."),
    "myelin": ("Myelin (protects what worked)",
               "A myelin neuron wraps the wires that carried each right answer a little more, up to 80%: a fully wrapped "
               "wire learns at 20% speed, so 80% of the pattern is fixed and 20% stays plastic. A wrong answer thins the "
               "sheath on the wires that misled it, so bad habits can still be unlearned. It takes one neuron slot."),
}

DNA_INSTRUCTIONS = [
    ("BUD <neuron> [reason]", "Copy a thinking neuron with mutations; it then competes with its parent."),
    ("GROW class=<answer>", "Grow a new neuron aimed at one answer, starting from that answer's average pattern."),
    ("WIRE <from>><to> [weight]", "Add a wire, e.g. WIRE I3>O4 0.2. Wires only point toward the answers."),
    ("PRUNE <from>><to>", "Remove a wire."),
    ("RETIRE <neuron>", "Turn a neuron into a dormant gene."),
    ("WAKE <neuron>", "Re-express a dormant gene."),
    ("MERGE <keep> <remove>", "Merge the second neuron into the first."),
    ("REMEMBER <RAM id>", "Move a short-term memory into long-term memory."),
    ("SEND <memory entry id>", "Send a memory nite carrying that entry along its path."),
    ("SET nodenites <rate>", "Nodenites produced per lesson (0-1)."),
    ("SET calm on|off", "Pause or resume rewiring."),
    ("SLEEP", "Sleep now: replay memories and clean up."),
]

FAIRNESS = [
    "Both brains get the same lessons in the same order and the same cap on thinking neurons.",
    "Both learn by backprop with Adam at the same base learning rate (0.01). The standard AI uses a decaying rate "
    "(lr / sqrt(1 + t/2000)), the best of the schedules tried for it.",
    "Eden's extra practice (sleep replays, memory nites) is matched: the standard AI gets the same number of extra "
    "practice steps on its own recent lessons.",
    "Settings were tuned on races 1-20; the validation report uses races 101-130.",
]

VIEW_GUIDE = {
    "eyes": "Left column: the 10 eyes. A lit eye is a lit lamp.",
    "answers": "Right column: answers 0-10. Fill shows how sure the brain is; a dark ring is its answer, the small "
               "arrow points at the right answer.",
    "thinking": "Middle: thinking neurons, colored by how strongly they fire (orange = negative). Columns show depth.",
    "path": "A colored ring marks the winning path behind the last rewarded answer.",
    "tournament": "A dashed ring marks a bud and its parent competing.",
    "wires": "Dark wires push an answer up, orange wires push it down; thicker means stronger. Dashed wires are on "
             "trial. Thick wires are hardened shortcuts; a pink halo is a myelin sheath (brighter = more of the wire fixed).",
    "memory": "Bottom lane: diamonds are RAM neurons, squares are long-term memory banks. A filled shape fired on this "
              "lesson.",
    "nodenites": "Small gold dots drifting around neurons are nodenites; they bunch up where reward is earned.",
    "memnites": "Small white diamonds moving along wires are memory nites carrying a memory.",
    "observer": "The star at the top is the observer neuron. It glows when it writes instructions.",
    "myelin": "The hexagon at the top is the myelin neuron. It wraps the wires behind right answers.",
}


def ideas_list() -> list[dict]:
    return [{"key": k, "name": n, "what": w} for k, (n, w) in IDEAS.items()]


def llms_txt(base_url: str) -> str:
    lines = ["# Node Budding", "", SUMMARY, "", "## Tasks"]
    lines += [f"- {k}: {v}" for k, v in TASKS.items()]
    lines += ["", "## Modes"] + [f"- {k}: {v}" for k, v in MODES.items()]
    lines += ["", "## Eden's ideas (each can be switched off)"] + [f"- {k} ({n}): {w}" for k, (n, w) in IDEAS.items()]
    lines += ["", "## DNA instructions (POST text to /api/races/{id}/dna)"] + [f"- {s}: {e}" for s, e in DNA_INSTRUCTIONS]
    lines += ["", "## Fairness"] + [f"- {f}" for f in FAIRNESS]
    lines += ["", "## API", f"Machine-readable description: {base_url}/api", f"OpenAPI: {base_url}/api/openapi.json", "",
              "Quick start:",
              f"  curl -s -X POST {base_url}/api/races -d '{{\"task\":\"lights\",\"seed\":1}}'",
              f"  curl -s -X POST {base_url}/api/races/r1/step -d '{{\"lessons\":2000}}'",
              f"  curl -s {base_url}/api/races/r1/dna",
              f"  curl -s -X POST {base_url}/api/races/r1/predict -d '{{\"key\":\"1110000000\"}}'",
              "", "MCP (for agents): run `python -m nodebud mcp` as a stdio MCP server."]
    return "\n".join(lines) + "\n"
