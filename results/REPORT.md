# Node Budding validation report

Engine 2.0.0. Races 101-130 (30 races per row), none of which were used to choose settings (those were tuned on races 1-20). Regenerate with `python -m nodebud validate`.

A brain finishes when it gets full marks on 5 checks in a row (50 lessons). Counting the lights is tested on light patterns never shown in lessons for counts 2-8; counts 0, 1, 9 and 10 have too few patterns to hold any back. In each ablation one idea is switched off and every race is compared with the same race with all ideas on; p is a two-sided sign test, and a verdict needs p < 0.05.

## Summary

- **Counting the lights (told the answer):** helps: Budding from the winning path, Neurons grow wires by mutation, RAM (short-term memory) neurons, Long-term memory neurons, Memories as tests, Base chemical signal, Observer (smart) node; hurts: none; the rest showed no clear effect.
- **Saying the next number (told the answer):** helps: RAM (short-term memory) neurons, Long-term memory neurons; hurts: none; the rest showed no clear effect.
- **Counting the lights (only told right or wrong):** helps: Budding from the winning path, RAM (short-term memory) neurons, Long-term memory neurons, Base chemical signal; hurts: Sleep; the rest showed no clear effect.

## Mechanism tests

35 passed, 0 failed. Each checks that an idea does what it claims, for example that a bud keeps the network's answers, or that nodenites gather where reward is earned.

```
PASS  json parses nested values
PASS  json rejects malformed input
PASS  lights test patterns never appear in lessons  -- 118 held-out patterns, 0 leaks
PASS  standard AI backprop matches numeric gradients  -- 8 weights checked
PASS  Eden backprop matches numeric gradients through grown wiring  -- 223 weights, 20 neuron-to-neuron wires
PASS  a bud records its parent and generation
PASS  budding keeps the network's answers almost unchanged  -- correlation 0.9934
PASS  a bud that adds nothing loses its tournament
PASS  the loser is kept as a dormant gene with its wiring
PASS  re-expressing a dormant gene restores the same neuron ID and weights
PASS  memory tests block removing a neuron that a learned memory depends on
PASS  RAM recall pushes the stored answer for that exact pattern
PASS  RAM does not fire for a different pattern
PASS  REMEMBER moves a RAM entry into a long-term bank
PASS  long-term memory still recalls it
PASS  a long-term bank holds 16 entries, then a new bank opens
PASS  RAM forgets an entry nobody used within its time limit
PASS  sleep replay teaches the wiring a memory, then frees its RAM neuron  -- p(right) 0.1277 → 0.6912 after 7 sleeps
PASS  a memory nite teaches the neurons it visits  -- 15 visits, p(right) 0.09258 → 0.1212
PASS  DNA cleanup merges a duplicate neuron without changing any answer  -- max change 5.551e-17
PASS  DNA instructions BUD, GROW, WIRE, PRUNE, SET run and bad ones are refused
PASS  the DNA text lists neurons, lineage and the instruction log
PASS  budding and tournaments happen in a race  -- 37 buds
PASS  mutation wires and trial shortcuts appear  -- 101 / 359
PASS  RAM fills and Eden sleeps
PASS  the observer runs and keeps producing nodenites
PASS  nodenites gather on neurons that earn reward  -- credit where nodenites sit 0.6828 vs average 0.6471
PASS  the base chemical calms learning as reward rises  -- base 0.25
PASS  the observer writes DNA instructions that control nodenite production
PASS  the observer moves recurring short-term memories to long-term memory  -- 10 moved
PASS  the same race number replays exactly
PASS  reward-only mode: both brains learn from right/wrong alone  -- Eden 1, standard 1
PASS  cap 20: both brains the same size, Eden within its cap
PASS  cap 1000: both brains the same size, Eden within its cap
PASS  switching task and ideas keeps the same brains and lesson count

35 passed, 0 failed
```

## Eden against the standard AI

### Counting the lights, told the answer

| Brain | Median lessons to hold full marks | Didn't finish |
|---|---|---|
| Eden (all ideas) | 2,535 | 0 of 30 |
| Standard AI | 5,255 | 0 of 30 |
| Eden, ideas off | 6,260 | 3 of 30 |

Eden finished first in 30 races, the standard AI in 0, 0 ties (sign test p = <0.001).

### Counting the lights, Eden starts the same size

| Brain | Median lessons to hold full marks | Didn't finish |
|---|---|---|
| Eden (all ideas) | 3,765 | 0 of 30 |
| Standard AI | 5,845 | 0 of 30 |
| Eden, ideas off | 6,000 | 0 of 30 |

Eden finished first in 30 races, the standard AI in 0, 0 ties (sign test p = <0.001).

### Counting the lights, Eden with no memory at all (RAM and long-term off)

| Brain | Median lessons to hold full marks | Didn't finish |
|---|---|---|
| Eden (all ideas) | 4,125 | 0 of 30 |
| Standard AI | 5,845 | 0 of 30 |
| Eden, ideas off | 6,260 | 3 of 30 |

Eden finished first in 29 races, the standard AI in 1, 0 ties (sign test p = <0.001).

Memory can store the 22 patterns for counts 0, 1, 9 and 10 exactly. This row shows Eden's lead does not come from that lookup alone.

### Saying the next number, told the answer

| Brain | Median lessons to hold full marks | Didn't finish |
|---|---|---|
| Eden (all ideas) | 70 | 0 of 30 |
| Standard AI | 100 | 0 of 30 |
| Eden, ideas off | 240 | 0 of 30 |

Eden finished first in 29 races, the standard AI in 0, 1 ties (sign test p = <0.001).

### Saying the next number, only told right or wrong

| Brain | Median lessons to hold full marks | Didn't finish |
|---|---|---|
| Eden (all ideas) | 620 | 0 of 30 |
| Standard AI | 760 | 1 of 30 |
| Eden, ideas off | 2,715 | 1 of 30 |

Eden finished first in 18 races, the standard AI in 12, 0 ties (sign test p = 0.362).

### Counting the lights, only told right or wrong

No brain finishes this within 60,000 lessons, so this compares test accuracy after 40,000 lessons.

| Brain | Mean accuracy |
|---|---|
| Eden (all ideas) | 0.630 |
| Standard AI | 0.501 |
| Eden, ideas off | 0.504 |

Eden was more accurate in 23 races, the standard AI in 7 (p = 0.005).

## Each idea on its own

### Counting the lights, told the answer

All ideas on: median lessons 2,535.

| Idea switched off | Median lessons without it | Races worse without it | Races better without it | p | Verdict |
|---|---|---|---|---|---|
| Budding from the winning path | 4,250 | 28 | 1 | <0.001 | **helps** |
| Neurons grow wires by mutation | 4,920 | 29 | 1 | <0.001 | **helps** |
| RAM (short-term memory) neurons | 4,125 | 28 | 2 | <0.001 | **helps** |
| Long-term memory neurons | 3,170 | 25 | 5 | <0.001 | **helps** |
| Sleep | 2,580 | 15 | 14 | 1.000 | **no clear effect** |
| Dormant genes | 2,655 | 17 | 12 | 0.458 | **no clear effect** |
| Memories as tests | 2,745 | 21 | 9 | 0.043 | **helps** |
| Shortcuts that harden | 2,665 | 18 | 12 | 0.362 | **no clear effect** |
| DNA cleanup | 2,365 | 11 | 18 | 0.265 | **no clear effect** |
| Nodenites | 2,845 | 19 | 11 | 0.200 | **no clear effect** |
| Base chemical signal | 3,435 | 29 | 1 | <0.001 | **helps** |
| Memory nites | 2,535 | 17 | 12 | 0.458 | **no clear effect** |
| Observer (smart) node | 2,905 | 22 | 8 | 0.016 | **helps** |

### Saying the next number, told the answer

All ideas on: median lessons 70.

| Idea switched off | Median lessons without it | Races worse without it | Races better without it | p | Verdict |
|---|---|---|---|---|---|
| Budding from the winning path | 70 | 0 | 0 | 1.000 | **no clear effect** |
| Neurons grow wires by mutation | 70 | 1 | 0 | 1.000 | **no clear effect** |
| RAM (short-term memory) neurons | 195 | 30 | 0 | <0.001 | **helps** |
| Long-term memory neurons | 140 | 30 | 0 | <0.001 | **helps** |
| Sleep | 70 | 0 | 0 | 1.000 | **no clear effect** |
| Dormant genes | 70 | 0 | 0 | 1.000 | **no clear effect** |
| Memories as tests | 70 | 0 | 0 | 1.000 | **no clear effect** |
| Shortcuts that harden | 70 | 0 | 0 | 1.000 | **no clear effect** |
| DNA cleanup | 70 | 0 | 0 | 1.000 | **no clear effect** |
| Nodenites | 70 | 0 | 0 | 1.000 | **no clear effect** |
| Base chemical signal | 70 | 0 | 0 | 1.000 | **no clear effect** |
| Memory nites | 70 | 0 | 0 | 1.000 | **no clear effect** |
| Observer (smart) node | 70 | 0 | 0 | 1.000 | **no clear effect** |

### Counting the lights, only told right or wrong

All ideas on: mean accuracy 0.630.

| Idea switched off | Mean accuracy without it | Races worse without it | Races better without it | p | Verdict |
|---|---|---|---|---|---|
| Budding from the winning path | 0.548 | 21 | 9 | 0.043 | **helps** |
| Neurons grow wires by mutation | 0.684 | 10 | 20 | 0.099 | **no clear effect** |
| RAM (short-term memory) neurons | 0.440 | 26 | 4 | <0.001 | **helps** |
| Long-term memory neurons | 0.500 | 21 | 9 | 0.043 | **helps** |
| Sleep | 0.713 | 9 | 21 | 0.043 | **hurts** |
| Dormant genes | 0.622 | 4 | 0 | 0.125 | **no clear effect** |
| Memories as tests | 0.610 | 18 | 12 | 0.362 | **no clear effect** |
| Shortcuts that harden | 0.638 | 16 | 13 | 0.711 | **no clear effect** |
| DNA cleanup | 0.660 | 15 | 13 | 0.851 | **no clear effect** |
| Nodenites | 0.693 | 10 | 20 | 0.099 | **no clear effect** |
| Base chemical signal | 0.493 | 24 | 5 | <0.001 | **helps** |
| Memory nites | 0.639 | 3 | 5 | 0.727 | **no clear effect** |
| Observer (smart) node | 0.526 | 19 | 11 | 0.200 | **no clear effect** |

### Neuron cap

Thinking + memory neurons per brain; the 21 eye and answer neurons are extra.

| Cap | Eden starts | Eden | Standard AI | Eden, ideas off | Eden first / standard first | p |
|---|---|---|---|---|---|---|
| 20 | small | 3,395 | 5,510 | 6,955 | 27 / 3 | <0.001 |
| 20 | same | 3,790 | 5,925 | 6,005 | 29 / 1 | <0.001 |
| 50 | small | 2,405 | 5,065 | 5,815 | 30 / 0 | <0.001 |
| 50 | same | 3,730 | 5,645 | 6,305 | 30 / 0 | <0.001 |
| 100 | small | 2,480 | 5,040 | 5,245 | 30 / 0 | <0.001 |
| 100 | same | 4,095 | 5,245 | 7,020 | 28 / 2 | <0.001 |
| 250 | small | 2,370 | 5,945 | 5,320 | 30 / 0 | <0.001 |
| 250 | same | 4,545 | 6,020 | 9,195 | 30 / 0 | <0.001 |
| 1000 | small | 2,325 | 7,635 | 5,390 | 30 / 0 | <0.001 |
| 1000 | same | 4,805 | 7,575 | 9,470 | 30 / 0 | <0.001 |

Medians over 30 races; a brain that didn't finish counts as slowest.

Run time: 1078 seconds.
