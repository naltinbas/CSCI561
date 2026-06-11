# Rover AI — 3D Pathfinding with Energy & Momentum

A pathfinding agent for a rover navigating a 3D terrain graph under physical
constraints. Implemented for CSCI 561 (Foundations of Artificial Intelligence).

The rover must travel from `start` to `goal` along edges of a graph whose nodes
are 3D coordinates. Each move uphill costs energy/momentum; each move downhill
banks momentum (capped at a per-instance limit). The agent supports three
search strategies selected per input.

## Algorithms

| Algorithm | Cost model | Heuristic |
|-----------|-----------|-----------|
| **BFS**   | Edge count (unit step)          | none |
| **UCS**   | 2D Euclidean distance (xy plane) | none |
| **A\***   | 3D Euclidean distance            | 3D Euclidean distance to goal (admissible) |

UCS and A\* share a Dijkstra-style implementation; A\* simply adds the heuristic
to the priority key. State is `(node, momentum)` so that physically distinct
arrivals at the same node are explored independently.

### Energy / momentum model

For an edge `u -> v` with `dz = z_v - z_u`:

- **Downhill or flat (`dz <= 0`)** — always traversable; new momentum is
  `min(momentum_limit, momentum - dz)`.
- **Uphill (`dz > 0`)** — traversable only if `dz <= energy_limit + momentum`;
  new momentum is `max(0, momentum - dz)`.

## I/O format

`input.txt`:

```
<ALGO>              # BFS | UCS | A*
<energy_limit>
<momentum_limit>
<N>                 # number of nodes
<name> <x> <y> <z>  # N lines; must include "start" and "goal"
<M>                 # number of edges
<a> <b>             # M lines, undirected
```

`output.txt`: either a space-separated path from `start` to `goal`, or
`FAIL` if no feasible path exists.

## Running

```bash
cp inputs/input1.txt input.txt
python3 homework.py
cat output.txt
```

## Test suite

50 graded test cases live in `inputs/`, with expected outputs in `outputs/`
and reference optimal path costs in `pathlens/`. Recorded single-machine
runtimes are in `runtimes.txt` (all cases finish in well under 1 second).

## Files

- `homework.py` — the agent (parser, transition model, BFS, UCS, A\*).
- `inputs/`, `outputs/`, `pathlens/` — 50 graded test cases.
- `runtimes.txt` — per-case timing on the reference machine.
- `RULES.pdf` — problem specification (input/output format, search algorithms, energy/momentum model).
- `SOLUTION.pdf` — overview of how the agent works (state design, transition function, search pipeline).
