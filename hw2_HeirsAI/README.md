# Heirs AI — Adversarial Game Agent

Two implementations (Python and C++) of a game-playing agent for **Heirs**, a
chess-like game on a 12×12 board with eight custom piece types. Built for
CSCI 561 (Foundations of Artificial Intelligence).

The game ends when a Prince is captured. Each agent receives the board state
and its remaining CPU-time budget on stdin and must write a single move
to `output.txt` before the budget expires.

## The game in brief

- **Board**: 12×12. Columns are `a b c d e f g h j k m n` (skipping `i` and `l`
  to avoid font ambiguity); rows are `1..12` with row 1 at White's home rank.
- **Pieces** (white uppercase, black lowercase):
  - `B`/`b` **Baby** — forward 1 or 2 squares.
  - `P`/`p` **Prince** — one square, any direction. Capturing it wins the game.
  - `X`/`x` **Princess** — up to 3 squares, any direction, no jumping.
  - `Y`/`y` **Pony** — exactly 1 diagonal square.
  - `G`/`g` **Guard** — up to 2 squares orthogonally, no jumping.
  - `T`/`t` **Tutor** — up to 2 squares diagonally, no jumping.
  - `S`/`s` **Scout** — 1–3 squares forward, optionally offset by one column (can jump).
  - `N`/`n` **Sibling** — 1 square any direction; must land adjacent to a friendly piece.
- **No check/checkmate** — Princes can be left in attacked squares; the game
  ends only on actual capture.

## Two agents, same algorithm family

Both agents share the same core idea — iterative-deepening negamax alpha-beta
with a transposition table and quiescence search — but the C++ version layers
on the techniques needed to push deeper within the time budget.

### Python agent (`agent_python/homework.py`)

- Iterative deepening negamax with alpha-beta pruning.
- Zobrist hashing → transposition table with depth/flag entries.
- Quiescence search over captures (avoids the horizon effect on a Prince hanging
  a move past the leaf).
- Move ordering: MVV-LVA for captures, killer moves, history heuristic.
- Evaluation: tuned material values, centralization, friendly-cluster bonus,
  Prince-attacked penalty, light mobility.
- CPU-time budgeting derived from remaining time and material on the board.

### C++ agent (`agent_cpp/homework.cpp`)

Everything above, plus:

- Principal Variation Search (PVS) with aspiration windows.
- Late Move Reductions (LMR) and Null-Move Pruning (NMP).
- Check / Prince-attack extensions and futility pruning.
- Counter-move heuristic in addition to killers and history.
- Repetition avoidance via a persisted `playdata.txt` of seen positions.
- A separate `calibrate.cpp` benchmark that writes `calibration.txt` with a
  machine speed factor; the agent reads this to scale its time budget so the
  same code stays competitive across faster and slower hardware.

## I/O format

`input.txt`:

```
WHITE | BLACK            # side to move
<my_time> <opp_time>     # remaining CPU seconds, both sides
<12 rows of 12 chars>    # board, top row first; '.' = empty
```

`output.txt`: the chosen move as `<srcCol><srcRow> <dstCol><dstRow>`,
e.g. `e2 e4`.

## Building & running

```bash
# C++ agent
cd agent_cpp
g++ -O2 -std=c++17 -o homework homework.cpp
g++ -O3 -std=c++17 -o calibrate calibrate.cpp
./calibrate           # writes calibration.txt (once per machine)
./homework            # reads input.txt, writes output.txt

# Python agent
cd agent_python
python3 homework.py
```

## Self-play & tournaments

The repo ships with course-provided tooling for evaluating agents against
each other:

- `engine` — reference game engine binary.
- `check_moves` — move legality checker.
- `compete.py` — head-to-head match between two agent directories.
- `round_robin.py` — round-robin tournament across N agents with a leaderboard.
- `tournament.py` — bracket-style tournament runner.

Typical usage:

```bash
python3 compete.py agent_cpp agent_python --time 300 --engine ./engine
python3 round_robin.py agent_cpp agent_python random minimax --games 10
```

## Files

- `agent_cpp/` — C++ agent and calibration utility.
- `agent_python/` — Python reference implementation.
- `engine`, `check_moves` — course-provided binaries (Linux).
- `compete.py`, `round_robin.py`, `tournament.py` — course-provided tournament drivers.
- `RULES.pdf` — full game specification (board, pieces, movement, I/O, time budget).
- `SOLUTION.pdf` — overview of how the agents work (search core, evaluation, what the C++ version adds).
