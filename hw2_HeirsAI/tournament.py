#!/usr/bin/env python3
"""
tournament.py – Automated tournament for Heirs agents (parallel).

Usage:
    python tournament.py <agent1_dir> <agent2_dir> [options]
    python tournament.py agent_v1 agent_v2 --games 20 --time 60
    python tournament.py agent_v1 agent_v2 --games 10 --workers 8

Options:
    --games N       Number of games (half as WHITE, half as BLACK) [default: 10]
    --time  T       Time per side in seconds [default: 300]
    --engine PATH   Path to engine binary [default: ./engine]
    --max-moves N   Max moves per game [default: 1000]
    --workers N     Parallel games (default: number of CPU cores)
    --verbose       Print board after every move
    --quick         Use 30s per side for faster iteration
    --summary-only  Only print final summary, suppress per-game output
"""

import argparse
import os
import shutil
import subprocess
import sys
import json
import time
import threading
from collections import defaultdict
from datetime import datetime
from concurrent.futures import ProcessPoolExecutor, as_completed


def _run_single_game(args_tuple):
    """Run a single game in an isolated directory. Called by process pool."""
    (game_num, compete_script, dir1, dir2, time_limit, engine_path,
     max_moves, verbose, save_games_dir, label_w, label_b) = args_tuple

    # Create isolated copies so parallel games don't stomp on each other
    game_tag = f"_tournament_{os.getpid()}_{game_num}"
    w_dir = dir1 + game_tag + "_w"
    b_dir = dir2 + game_tag + "_b"

    try:
        shutil.copytree(dir1, w_dir)
        shutil.copytree(dir2, b_dir)

        cmd = [
            sys.executable, compete_script, w_dir, b_dir,
            "--time", str(time_limit),
            "--engine", engine_path,
            "--max-moves", str(max_moves),
        ]
        # Always use --verbose when saving games to capture board states
        if verbose or save_games_dir:
            cmd.append("--verbose")

        start = time.time()
        try:
            result = subprocess.run(
                cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, timeout=time_limit * 4 + 60
            )
            output = result.stdout
        except subprocess.TimeoutExpired:
            output = ""
        elapsed = time.time() - start

        game_result = {
            "game_num": game_num,
            "white": label_w,
            "black": label_b,
            "winner": None,
            "reason": "",
            "wall_time": elapsed,
            "white_time_left": 0.0,
            "black_time_left": 0.0,
        }

        for line in output.split('\n'):
            if "GAME OVER:" in line:
                if "wins!" in line:
                    if "WHITE" in line:
                        game_result["winner"] = "white"
                    elif "BLACK" in line:
                        game_result["winner"] = "black"
                elif "Draw" in line:
                    game_result["winner"] = "draw"
            if "Reason:" in line:
                game_result["reason"] = line.split("Reason:")[-1].strip()
            if "Final CPU times:" in line:
                parts = line.split("WHITE")[-1].strip()
                try:
                    w_part, b_part = parts.split(", BLACK")
                    game_result["white_time_left"] = float(w_part.replace("s", "").strip())
                    game_result["black_time_left"] = float(b_part.replace("s", "").strip())
                except:
                    pass

        # Save full game log if requested
        if save_games_dir and output:
            game_file = os.path.join(save_games_dir, f"game_{game_num:03d}_{label_w}_vs_{label_b}.txt")
            with open(game_file, "w") as gf:
                gf.write(f"Game {game_num}: {label_w} (White) vs {label_b} (Black)\n")
                gf.write(f"Winner: {game_result['winner']}\n")
                gf.write(f"Reason: {game_result['reason']}\n")
                gf.write(f"White time left: {game_result['white_time_left']:.2f}s\n")
                gf.write(f"Black time left: {game_result['black_time_left']:.2f}s\n")
                gf.write(f"Wall time: {elapsed:.1f}s\n")
                gf.write(f"\n{'='*60}\n\n")
                gf.write(output)

        return game_result

    finally:
        shutil.rmtree(w_dir, ignore_errors=True)
        shutil.rmtree(b_dir, ignore_errors=True)


def print_summary(results, agent1_name, agent2_name):
    """Print a detailed summary of all games."""
    agent1_wins = agent2_wins = draws = 0
    agent1_wins_as_white = agent1_wins_as_black = 0
    agent2_wins_as_white = agent2_wins_as_black = 0
    reasons = defaultdict(int)
    total_time_a1 = total_time_a2 = 0.0
    games_played = 0

    for r in results:
        games_played += 1
        reasons[r["reason"]] += 1
        a1_is_white = r.get("a1_is_white", True)

        if r["winner"] == "draw":
            draws += 1
        elif r["winner"] == "white":
            if a1_is_white:
                agent1_wins += 1; agent1_wins_as_white += 1
            else:
                agent2_wins += 1; agent2_wins_as_white += 1
        elif r["winner"] == "black":
            if not a1_is_white:
                agent1_wins += 1; agent1_wins_as_black += 1
            else:
                agent2_wins += 1; agent2_wins_as_black += 1

        if a1_is_white:
            total_time_a1 += r["white_time_left"]
            total_time_a2 += r["black_time_left"]
        else:
            total_time_a1 += r["black_time_left"]
            total_time_a2 += r["white_time_left"]

    win_rate_a1 = agent1_wins / games_played * 100 if games_played > 0 else 0

    print(f"\n{'='*70}")
    print(f"  TOURNAMENT SUMMARY")
    print(f"{'='*70}")
    print(f"  Agent 1: {agent1_name}")
    print(f"  Agent 2: {agent2_name}")
    print(f"  Games played: {games_played}")
    print(f"{'─'*70}")
    print(f"  Results (from Agent 1 perspective):")
    print(f"    Wins:   {agent1_wins:3d}  ({agent1_wins/games_played*100:.1f}%)")
    print(f"      as White: {agent1_wins_as_white}")
    print(f"      as Black: {agent1_wins_as_black}")
    print(f"    Losses: {agent2_wins:3d}  ({agent2_wins/games_played*100:.1f}%)")
    print(f"      as White: {agent2_wins_as_white}")
    print(f"      as Black: {agent2_wins_as_black}")
    print(f"    Draws:  {draws:3d}  ({draws/games_played*100:.1f}%)")
    print(f"{'─'*70}")
    print(f"  Agent 1 win rate: {win_rate_a1:.1f}%")
    if games_played > 0:
        print(f"  Avg time remaining: Agent1={total_time_a1/games_played:.1f}s  Agent2={total_time_a2/games_played:.1f}s")
    print(f"{'─'*70}")
    print(f"  Game end reasons:")
    for reason, count in sorted(reasons.items(), key=lambda x: -x[1]):
        print(f"    {count:2d}x  {reason}")
    print(f"{'='*70}")

    if agent1_wins > agent2_wins:
        print(f"\n  >> Agent 1 ({agent1_name}) is STRONGER ({win_rate_a1:.0f}% win rate)")
    elif agent2_wins > agent1_wins:
        print(f"\n  >> Agent 2 ({agent2_name}) is STRONGER ({100-win_rate_a1:.0f}% win rate)")
    else:
        print(f"\n  >> EVEN match ({win_rate_a1:.0f}% win rate each)")

    return {
        "agent1": agent1_name, "agent2": agent2_name,
        "games": games_played, "agent1_wins": agent1_wins,
        "agent2_wins": agent2_wins, "draws": draws,
        "win_rate_a1": win_rate_a1,
    }


def format_duration(seconds):
    if seconds < 60:
        return f"{seconds:.0f}s"
    elif seconds < 3600:
        m, s = divmod(int(seconds), 60)
        return f"{m}m{s:02d}s"
    else:
        h, rem = divmod(int(seconds), 3600)
        m, s = divmod(rem, 60)
        return f"{h}h{m:02d}m{s:02d}s"


def main():
    parser = argparse.ArgumentParser(description="Run tournament between two Heirs agents")
    parser.add_argument("dir1", help="Agent 1 directory")
    parser.add_argument("dir2", help="Agent 2 directory")
    parser.add_argument("--games", type=int, default=10, help="Total games (split evenly W/B)")
    parser.add_argument("--time", type=float, default=300, help="Time per side in seconds")
    parser.add_argument("--engine", default="./engine", help="Path to engine binary")
    parser.add_argument("--max-moves", type=int, default=1000, help="Max moves per game")
    parser.add_argument("--workers", type=int, default=None, help="Parallel games (default: CPU cores)")
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument("--quick", action="store_true", help="Use 30s time limit")
    parser.add_argument("--summary-only", action="store_true", help="Suppress per-game output")
    parser.add_argument("--save-games", action="store_true",
                        help="Save full board states for each game to individual files")
    parser.add_argument("--compete-script", default="./compete.py", help="Path to compete.py")
    args = parser.parse_args()

    if args.quick:
        args.time = 30

    if not os.path.isfile(args.compete_script):
        sys.exit(f"Cannot find compete.py at {args.compete_script}")
    if not os.path.isfile(args.engine):
        sys.exit(f"Cannot find engine at {args.engine}")

    for d in [args.dir1, args.dir2]:
        if d.lower() not in ("random", "minimax"):
            if not os.path.isdir(d):
                sys.exit(f"Agent directory not found: {d}")

    total = args.games
    half = total // 2
    num_workers = args.workers or min(os.cpu_count() or 1, total)

    dir1 = os.path.abspath(args.dir1)
    dir2 = os.path.abspath(args.dir2)
    compete = os.path.abspath(args.compete_script)
    engine = os.path.abspath(args.engine)

    # ── Auto-calibrate each agent based on its language ──
    def detect_agent_type(agent_dir):
        """Return 'cpp' if homework.cpp exists, 'py' if homework.py, else None."""
        if os.path.isfile(os.path.join(agent_dir, "homework.cpp")) or \
           (os.path.isfile(os.path.join(agent_dir, "homework")) and os.access(os.path.join(agent_dir, "homework"), os.X_OK)):
            return "cpp"
        if os.path.isfile(os.path.join(agent_dir, "homework.py")):
            return "py"
        return None

    def calibrate_agent(agent_dir, agent_type):
        """Run the appropriate calibration for an agent. Exits on failure."""
        adir = os.path.abspath(agent_dir)
        if agent_type == "cpp":
            cpp_src = os.path.join(adir, "calibrate.cpp")
            if not os.path.isfile(cpp_src):
                # Check cwd as fallback
                cpp_src = os.path.join(os.getcwd(), "calibrate.cpp")
            if not os.path.isfile(cpp_src):
                sys.exit(f"  FATAL: C++ agent in {adir} but no calibrate.cpp found")
            bin_path = os.path.join(adir, "calibrate")
            if not (os.path.isfile(bin_path) and os.access(bin_path, os.X_OK)):
                print(f"  Compiling {cpp_src}...")
                rc = subprocess.run(
                    ["g++", "-O3", "-std=c++17", "-o", bin_path, cpp_src],
                    cwd=adir, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=30
                )
                if rc.returncode != 0:
                    sys.exit(f"  FATAL: Failed to compile calibrate.cpp\n{rc.stderr.strip()}")
            cal_cmd = [bin_path]
        else:
            py_src = os.path.join(adir, "calibrate.py")
            if not os.path.isfile(py_src):
                py_src = os.path.join(os.getcwd(), "calibrate.py")
            if not os.path.isfile(py_src):
                sys.exit(f"  FATAL: Python agent in {adir} but no calibrate.py found")
            cal_cmd = [sys.executable, os.path.abspath(py_src)]

        print(f"  Running calibration for {os.path.basename(adir)} ({agent_type}): {' '.join(cal_cmd)}")
        cal_result = subprocess.run(
            cal_cmd, cwd=adir,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=30
        )
        if cal_result.stdout.strip():
            print(f"    {cal_result.stdout.strip()}")
        if cal_result.returncode != 0:
            sys.exit(f"  FATAL: Calibration failed for {adir} (exit code {cal_result.returncode})\n{cal_result.stderr.strip()}")
        cal_txt = os.path.join(adir, "calibration.txt")
        if not os.path.isfile(cal_txt):
            sys.exit(f"  FATAL: calibration.txt not created for {adir}")

    for d in [dir1, dir2]:
        if d.lower() in ("random", "minimax"):
            continue
        atype = detect_agent_type(d)
        if atype is None:
            sys.exit(f"  FATAL: No homework.cpp or homework.py found in {d}")
        calibrate_agent(d, atype)

    print(f"\nTournament: {args.dir1} vs {args.dir2}")
    print(f"Games: {total} ({half} as W + {total - half} as B), Time: {args.time}s/side, Workers: {num_workers}")
    print(f"{'='*70}")

    # Set up game log directory if requested
    save_games_dir = None
    if args.save_games:
        ts = datetime.now().strftime("%Y%m%d_%H%M%S")
        safe1 = os.path.basename(os.path.normpath(args.dir1))
        safe2 = os.path.basename(os.path.normpath(args.dir2))
        save_games_dir = f"games_{safe1}_vs_{safe2}_{ts}"
        os.makedirs(save_games_dir, exist_ok=True)
        print(f"  Saving game logs to: {save_games_dir}/")

    # Build game specs: first half agent1=White, second half agent1=Black
    game_args = []
    game_meta = []

    for i in range(half):
        gn = i + 1
        game_args.append((gn, compete, dir1, dir2,
                          args.time, engine, args.max_moves, args.verbose,
                          save_games_dir, args.dir1, args.dir2))
        game_meta.append({"a1_is_white": True, "game_num": gn})

    for i in range(total - half):
        gn = half + i + 1
        game_args.append((gn, compete, dir2, dir1,
                          args.time, engine, args.max_moves, args.verbose,
                          save_games_dir, args.dir2, args.dir1))
        game_meta.append({"a1_is_white": False, "game_num": gn})

    # Progress tracking
    tournament_start = time.time()
    completed = 0
    lock = threading.Lock()

    def print_progress():
        pct = completed / total * 100
        bar_w = 30
        filled = int(bar_w * completed / total)
        bar = '█' * filled + '░' * (bar_w - filled)
        elapsed = format_duration(time.time() - tournament_start)
        if completed > 0:
            avg = (time.time() - tournament_start) / completed
            eta = format_duration(avg * (total - completed))
        else:
            eta = "..."
        sys.stdout.write(
            f"\r  [{bar}] {pct:5.1f}% | {completed}/{total} done | "
            f"Elapsed: {elapsed} | ETA: {eta}   "
        )
        sys.stdout.flush()

    print_progress()

    # Run games in parallel
    results = [None] * total

    with ProcessPoolExecutor(max_workers=num_workers) as pool:
        future_to_idx = {
            pool.submit(_run_single_game, game_args[i]): i
            for i in range(total)
        }

        for future in as_completed(future_to_idx):
            idx = future_to_idx[future]
            try:
                result = future.result()
            except Exception as e:
                result = {
                    "game_num": game_meta[idx]["game_num"],
                    "winner": None, "reason": f"Error: {e}",
                    "wall_time": 0, "white_time_left": 0, "black_time_left": 0,
                }

            result["a1_is_white"] = game_meta[idx]["a1_is_white"]
            results[idx] = result

            with lock:
                completed += 1
                if not args.summary_only:
                    gn = result["game_num"]
                    w = result["winner"] or "?"
                    sys.stdout.write(f"\n  Game {gn}: {w} | {result['reason']}")
                print_progress()

    print()  # newline after progress bar

    summary = print_summary(results, args.dir1, args.dir2)

    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    safe1 = os.path.basename(os.path.normpath(args.dir1))
    safe2 = os.path.basename(os.path.normpath(args.dir2))
    json_path = f"tournament_{safe1}_vs_{safe2}_{timestamp}.json"
    # Atomic write: write to temp file, then rename to avoid corruption
    tmp_path = json_path + ".tmp"
    json_data = json.dumps({"summary": summary, "games": results}, indent=2)
    with open(tmp_path, "w") as f:
        f.write(json_data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp_path, json_path)
    print(f"\nDetailed results saved to: {json_path} ({len(json_data)} bytes)")


if __name__ == "__main__":
    main()