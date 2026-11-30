# Eden Node Lab - live results

Updated 2026-10-20T20:39:12Z | engine 2.0.0 | server http://127.0.0.1:8765

Eden is a self-growing network (neurons bud mutated copies along rewarded paths, keep short and long-term memory, release chemical signals, and rewrite their own DNA). It races a standard fixed backprop network on the same lessons with the same neuron cap. A brain wins by holding full marks for 50 lessons in a row.

## Races open now (2)

### Race r1 - lights / teacher (cap 29, seed 1, via gui/api)

Lesson 5,312 | finished

**Verdict:** EDEN WINS: full marks at lesson 2,630 vs 3,090 (1.17x fewer lessons)

| Brain | Test accuracy | Best | Streak | Neurons | Full marks at lesson |
|---|---|---|---|---|---|
| Eden (grows itself) | 100.0% | 1000.0% | 12 | 50 | 2,630 |
| Standard AI (fixed backprop) | 100.0% | 1000.0% | 6 | 50 | 3,090 |

### Race r2 - math / reward (cap 29, seed 1, via gui/api)

Lesson 0 | running

**Verdict:** in progress, standard AI ahead on test accuracy (8.3% vs 5.6%)

| Brain | Test accuracy | Best | Streak | Neurons | Full marks at lesson |
|---|---|---|---|---|---|
| Eden (grows itself) | 5.6% | 0.0% | 0 | 33 | not yet |
| Standard AI (fixed backprop) | 8.3% | 0.0% | 0 | 68 | not yet |

## Finished races (most recent last)

| Race | Task / mode | Cap | Verdict |
|---|---|---|---|
| r32 (gui/api) | lights / teacher | 33 | in progress, neck and neck (9.3% vs 8.6%) |
| r33 (gui/api) | lights / teacher | 34 | in progress, Eden ahead on test accuracy (9.3% vs 4.3%) |
| r34 (gui/api) | lights / teacher | 35 | in progress, Eden ahead on test accuracy (9.3% vs 2.9%) |
| r35 (gui/api) | lights / teacher | 36 | EDEN WINS: full marks at lesson 2,440 vs 4,430 (1.82x fewer lessons) |
| r36 (gui/api) | recite / teacher | 36 | EDEN WINS: full marks at lesson 30 vs 80 (2.67x fewer lessons) |
| r37 (gui/api) | math / teacher | 36 | in progress, Eden ahead on test accuracy (11.1% vs 8.3%) |
| r38 (gui/api) | math / teacher | 37 | in progress, neck and neck (11.1% vs 11.1%) |
| r40 (gui/api) | math / teacher | 39 | in progress, standard AI ahead on test accuracy (16.7% vs 11.1%) |
| r41 (gui/api) | math / teacher | 40 | in progress, Eden ahead on test accuracy (11.1% vs 2.8%) |
| r44 (gui/api) | math / teacher | 42 | not enough data yet |
| r46 (gui/api) | math / teacher | 42 | not enough data yet |
| r47 (gui/api) | math / teacher | 42 | in progress, neck and neck (80.6% vs 80.6%) |
| r48 (gui/api) | colors / teacher | 42 | in progress, standard AI ahead on test accuracy (37.5% vs 12.5%) |
| r49 (gui/api) | colors / teacher | 42 | STANDARD AI WINS: full marks at lesson 80 vs 230 (2.88x fewer lessons) |
| r50 (gui/api) | colors / teacher | 42 | TIE: both held full marks first at lesson 80 |
| r51 (gui/api) | colors / reward | 42 | EDEN LEADS: Eden held full marks at lesson 39,280; the standard AI has not yet |
| r52 (gui/api) | lights / reward | 42 | in progress, standard AI ahead on test accuracy (27.9% vs 7.9%) |
| r53 (gui/api) | lights / reward | 42 | in progress, Eden ahead on test accuracy (57.1% vs 28.6%) |
| r54 (gui/api) | recite / reward | 42 | EDEN WINS: full marks at lesson 250 vs 1,150 (4.60x fewer lessons) |
| r55 (gui/api) | letters / reward | 42 | EDEN LEADS: Eden held full marks at lesson 4,370; the standard AI has not yet |
| r56 (gui/api) | letters / reward | 42 | EDEN LEADS: Eden held full marks at lesson 2,520; the standard AI has not yet |
| r57 (gui/api) | letters / reward | 42 | in progress, Eden ahead on test accuracy (84.6% vs 50.0%) |
| r58 (gui/api) | letters / reward | 42 | in progress, Eden ahead on test accuracy (7.7% vs 3.8%) |
| r1 (cli) | recite / teacher | 50 | EDEN WINS: full marks at lesson 30 vs 40 (1.33x fewer lessons) |
| r1 (gui/api) | lights / teacher | 29 | EDEN WINS: full marks at lesson 2,630 vs 3,090 (1.17x fewer lessons) |

## Recent events

```
{"seq":1,"time":"2026-10-20T20:37:15Z","type":"app_started","data":{"version":"1.0.0","engine":"2.0.0"}}
{"seq":2,"time":"2026-10-20T20:37:29Z","type":"race_created","race":"r1","data":{"task":"lights","mode":"teacher","cap":29,"seed":1,"origin":"gui/api"}}
{"seq":3,"time":"2026-10-20T20:38:22Z","type":"full_marks","race":"r1","data":{"brain":"eden","label":"Eden (grows itself)","lesson":2630}}
{"seq":4,"time":"2026-10-20T20:38:32Z","type":"full_marks","race":"r1","data":{"brain":"std","label":"Standard AI (fixed backprop)","lesson":3090}}
{"seq":5,"time":"2026-10-20T20:38:42Z","type":"race_created","race":"r2","data":{"task":"math","mode":"reward","cap":29,"seed":1,"origin":"gui/api"}}
{"seq":6,"time":"2026-10-20T20:39:12Z","type":"race_finished","race":"r1","data":{"verdict":"EDEN WINS: full marks at lesson 2,630 vs 3,090 (1.17x fewer lessons)"}}
```

## For AI agents

- Read this file, `summary.json` (all races + history), `events.jsonl` (every event), `races/<id>.json`.
- Over HTTP: `GET /api/agent/report`, `GET /api/agent/summary`, `GET /api/agent/events?since=<seq>`, full API at `GET /api`.
- Drive it: `POST /api/races {"task":"lights","cap":100}`, `POST /api/races/<id>/step {"lessons":3000}`, `POST /api/races/<id>/dna {"instructions":"GROW class=5"}`.
