# CSCI 561: Foundations of Artificial Intelligence

Two projects I built for CSCI 561. Each one lives in its own folder with a
detailed README, a rules document, and a write up of how the solution
actually works. This top level README is just the map.

## [hw1_RoverAI](./hw1_RoverAI): 3D pathfinding under physics constraints

A rover has to get from `start` to `goal` on a graph whose nodes are 3D
points. Going downhill banks momentum (capped), and going uphill spends
momentum first then energy. The same input file specifies which search
algorithm to run: BFS, UCS, or A\*.

The interesting part is that the rover's momentum has to be part of the
search state, not just the node. Without that, you mark a node visited the
first time you reach it and miss feasible paths that needed more momentum
from a longer detour. UCS and A\* share one Dijkstra style routine that
takes a cost function and a heuristic as parameters.

50 graded test cases ship in `hw1_RoverAI/inputs`, all of which finish in
under a second on a normal laptop. See `hw1_RoverAI/RULES.pdf` for the
problem spec and `hw1_RoverAI/SOLUTION.pdf` for the design write up.

## [hw2_HeirsAI](./hw2_HeirsAI): adversarial agent for the Heirs game

Heirs is a chess like game on a 12 by 12 board with eight custom piece types
per side. There is no check or checkmate; the game ends only when a Prince
is captured. The agent gets the board state and its remaining CPU time on
each turn and has to commit to a move before the budget runs out.

I wrote it twice. The Python version in `agent_python` is the readable
reference: iterative deepening negamax with alpha beta, a transposition
table, and quiescence search. The C++ version in `agent_cpp` runs the same
algorithm but adds the search enhancements that actually matter for
tournament play: PVS, late move reductions, null move pruning, internal
iterative deepening, aspiration windows, check style extensions, futility
pruning, and per machine time calibration. It searches roughly an order of
magnitude more nodes per second on the same hardware, which is the gap
between depth 5 and depth 7 or 8 in a normal middlegame.

The folder also ships the course provided engine, a move legality checker,
and tournament drivers (`compete.py`, `round_robin.py`, `tournament.py`) so
you can pit either agent against the other or against the random and
minimax baselines. See `hw2_HeirsAI/RULES.pdf` for the game spec and
`hw2_HeirsAI/SOLUTION.pdf` for the design write up.

## Layout

```
CSCI561/
  hw1_RoverAI/
    homework.py          search agent (BFS, UCS, A*)
    inputs/, outputs/    50 graded test cases
    pathlens/            reference optimal path costs
    runtimes.txt         per case timings on the reference machine
    RULES.pdf            problem specification
    SOLUTION.pdf         design write up
    README.md
  hw2_HeirsAI/
    agent_python/        Python reference agent
    agent_cpp/           C++ tournament agent + calibration tool
    compete.py           head to head match runner
    round_robin.py       round robin tournament with leaderboard
    tournament.py        bracket tournament runner
    engine, check_moves  course provided binaries
    RULES.pdf            game specification
    SOLUTION.pdf         design write up
    README.md
```

## A note on the rules documents

The original assignment PDFs are not included. The `RULES.pdf` in each
folder is a fresh write up of the problem and the I/O contract, written
from scratch based on what my code actually implements. So they describe
the same problem the course did, in my own words.
