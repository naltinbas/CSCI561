#!/usr/bin/env python3
"""
round_robin.py – Round-robin tournament between multiple Heirs agents.

Usage:
    python round_robin.py dir1 dir2 dir3 ... [options]
    python round_robin.py champ1 champ2 champ3 champ4 champ5 --games 20 --time 300

Plays every pair of agents, tracks wins/losses/draws, and produces a leaderboard.
"""

import argparse
import os
import sys
import json
import time
import shutil
import subprocess
import threading
from itertools import combinations
from datetime import datetime
from concurrent.futures import ProcessPoolExecutor, as_completed


def _run_single_game(args_tuple):
    """Run a single game in an isolated directory."""
    (game_id, compete_script, dir1, dir2, time_limit, engine_path,
     max_moves, label_w, label_b) = args_tuple

    game_tag = f"_rr_{os.getpid()}_{game_id}"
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
            "game_id": game_id,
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

        return game_result

    finally:
        shutil.rmtree(w_dir, ignore_errors=True)
        shutil.rmtree(b_dir, ignore_errors=True)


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
    parser = argparse.ArgumentParser(description="Round-robin tournament between Heirs agents")
    parser.add_argument("dirs", nargs="+", help="Agent directories (at least 2)")
    parser.add_argument("--games", type=int, default=20, help="Games per matchup (split W/B)")
    parser.add_argument("--time", type=float, default=300, help="Time per side in seconds")
    parser.add_argument("--engine", default="./engine", help="Path to engine binary")
    parser.add_argument("--compete-script", default="./compete.py", help="Path to compete.py")
    parser.add_argument("--max-moves", type=int, default=1000, help="Max moves per game")
    parser.add_argument("--workers", type=int, default=None, help="Parallel games (default: CPU cores / 2)")
    args = parser.parse_args()

    agents = args.dirs
    if len(agents) < 2:
        sys.exit("Need at least 2 agents")

    for d in agents:
        if not os.path.isdir(d):
            sys.exit(f"Agent directory not found: {d}")
    if not os.path.isfile(args.compete_script):
        sys.exit(f"Cannot find compete.py at {args.compete_script}")
    if not os.path.isfile(args.engine):
        sys.exit(f"Cannot find engine at {args.engine}")

    num_workers = args.workers or max(1, (os.cpu_count() or 2) // 2)
    compete = os.path.abspath(args.compete_script)
    engine = os.path.abspath(args.engine)
    agent_dirs = {os.path.basename(os.path.normpath(d)): os.path.abspath(d) for d in agents}
    agent_names = list(agent_dirs.keys())

    # Check for duplicate names
    if len(agent_names) != len(set(agent_names)):
        # Deduplicate by appending index
        agent_dirs = {}
        agent_names = []
        for i, d in enumerate(agents):
            name = os.path.basename(os.path.normpath(d))
            if name in agent_dirs:
                name = f"{name}_{i}"
            agent_dirs[name] = os.path.abspath(d)
            agent_names.append(name)

    matchups = list(combinations(agent_names, 2))
    total_matchups = len(matchups)
    games_per_matchup = args.games
    half = games_per_matchup // 2
    total_games = total_matchups * games_per_matchup

    print(f"Round-Robin Tournament")
    print(f"  Agents: {', '.join(agent_names)}")
    print(f"  Matchups: {total_matchups} pairs × {games_per_matchup} games = {total_games} total games")
    print(f"  Time: {args.time}s/side, Workers: {num_workers}")
    print(f"{'='*70}")

    # Calibrate each agent based on its language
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

        print(f"  Calibrating {os.path.basename(adir)} ({agent_type})...")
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

    for name, adir in agent_dirs.items():
        atype = detect_agent_type(adir)
        if atype is None:
            sys.exit(f"  FATAL: No homework.cpp or homework.py found in {adir}")
        calibrate_agent(adir, atype)

    # Build all games
    all_game_args = []
    all_game_meta = []  # (agent_a, agent_b, a_is_white)
    game_id = 0

    for a, b in matchups:
        dir_a = agent_dirs[a]
        dir_b = agent_dirs[b]
        # First half: a=White
        for i in range(half):
            game_id += 1
            all_game_args.append((game_id, compete, dir_a, dir_b,
                                  args.time, engine, args.max_moves, a, b))
            all_game_meta.append({"a": a, "b": b, "a_is_white": True})
        # Second half: a=Black
        for i in range(games_per_matchup - half):
            game_id += 1
            all_game_args.append((game_id, compete, dir_b, dir_a,
                                  args.time, engine, args.max_moves, b, a))
            all_game_meta.append({"a": a, "b": b, "a_is_white": False})

    # Progress tracking
    tournament_start = time.time()
    completed = 0
    lock = threading.Lock()

    def print_progress():
        pct = completed / total_games * 100
        bar_w = 30
        filled = int(bar_w * completed / total_games)
        bar = '█' * filled + '░' * (bar_w - filled)
        elapsed = format_duration(time.time() - tournament_start)
        if completed > 0:
            avg = (time.time() - tournament_start) / completed
            eta = format_duration(avg * (total_games - completed))
        else:
            eta = "..."
        sys.stdout.write(
            f"\r  [{bar}] {pct:5.1f}% | {completed}/{total_games} done | "
            f"Elapsed: {elapsed} | ETA: {eta}   "
        )
        sys.stdout.flush()

    print_progress()

    # Run all games
    all_results = [None] * total_games

    with ProcessPoolExecutor(max_workers=num_workers) as pool:
        future_to_idx = {
            pool.submit(_run_single_game, all_game_args[i]): i
            for i in range(total_games)
        }

        for future in as_completed(future_to_idx):
            idx = future_to_idx[future]
            try:
                result = future.result()
            except Exception as e:
                result = {
                    "game_id": all_game_meta[idx].get("a", "?"),
                    "winner": None, "reason": f"Error: {e}",
                    "wall_time": 0, "white_time_left": 0, "black_time_left": 0,
                    "white": "", "black": "",
                }
            all_results[idx] = result

            with lock:
                completed += 1
                print_progress()

    print()

    # Tally results
    # Per-agent stats
    stats = {name: {"wins": 0, "losses": 0, "draws": 0, "points": 0.0,
                     "wins_as_white": 0, "wins_as_black": 0,
                     "time_remaining": 0.0, "games": 0}
             for name in agent_names}

    # Per-matchup stats
    matchup_results = {}

    for idx, result in enumerate(all_results):
        meta = all_game_meta[idx]
        a, b = meta["a"], meta["b"]
        a_is_white = meta["a_is_white"]
        key = (a, b) if a < b else (b, a)

        if key not in matchup_results:
            matchup_results[key] = {"a_wins": 0, "b_wins": 0, "draws": 0}

        winner = result["winner"]

        if winner == "draw":
            stats[a]["draws"] += 1
            stats[b]["draws"] += 1
            stats[a]["points"] += 0.5
            stats[b]["points"] += 0.5
            matchup_results[key]["draws"] += 1
        elif winner == "white":
            w_name = a if a_is_white else b
            l_name = b if a_is_white else a
            stats[w_name]["wins"] += 1
            stats[w_name]["wins_as_white"] += 1
            stats[w_name]["points"] += 1.0
            stats[l_name]["losses"] += 1
            if key[0] == w_name:
                matchup_results[key]["a_wins"] += 1
            else:
                matchup_results[key]["b_wins"] += 1
        elif winner == "black":
            b_name = b if a_is_white else a
            l_name = a if a_is_white else b
            stats[b_name]["wins"] += 1
            stats[b_name]["wins_as_black"] += 1
            stats[b_name]["points"] += 1.0
            stats[l_name]["losses"] += 1
            if key[0] == b_name:
                matchup_results[key]["a_wins"] += 1
            else:
                matchup_results[key]["b_wins"] += 1

        # Time tracking
        if a_is_white:
            stats[a]["time_remaining"] += result.get("white_time_left", 0)
            stats[b]["time_remaining"] += result.get("black_time_left", 0)
        else:
            stats[a]["time_remaining"] += result.get("black_time_left", 0)
            stats[b]["time_remaining"] += result.get("white_time_left", 0)
        stats[a]["games"] += 1
        stats[b]["games"] += 1

    # Leaderboard
    leaderboard = sorted(agent_names, key=lambda n: (stats[n]["points"], stats[n]["wins"]), reverse=True)

    print(f"\n{'='*70}")
    print(f"  ROUND-ROBIN LEADERBOARD")
    print(f"{'='*70}")
    print(f"  {'Rank':<5} {'Agent':<20} {'Pts':>6} {'W':>4} {'L':>4} {'D':>4} {'W%':>7} {'AvgTime':>8}")
    print(f"  {'─'*60}")

    for rank, name in enumerate(leaderboard, 1):
        s = stats[name]
        g = s["games"]
        win_pct = s["wins"] / g * 100 if g > 0 else 0
        avg_time = s["time_remaining"] / g if g > 0 else 0
        print(f"  {rank:<5} {name:<20} {s['points']:>6.1f} {s['wins']:>4} {s['losses']:>4} {s['draws']:>4} {win_pct:>6.1f}% {avg_time:>7.1f}s")

    print(f"  {'─'*60}")

    # Head-to-head matrix
    print(f"\n  HEAD-TO-HEAD (wins-losses from row perspective):")
    print(f"  {'':>20}", end="")
    for name in leaderboard:
        short = name[:8]
        print(f" {short:>10}", end="")
    print()

    for a in leaderboard:
        print(f"  {a:>20}", end="")
        for b in leaderboard:
            if a == b:
                print(f" {'---':>10}", end="")
            else:
                key = (a, b) if a < b else (b, a)
                mr = matchup_results.get(key, {"a_wins": 0, "b_wins": 0, "draws": 0})
                if key[0] == a:
                    w, l = mr["a_wins"], mr["b_wins"]
                else:
                    w, l = mr["b_wins"], mr["a_wins"]
                print(f" {f'{w}-{l}':>10}", end="")
        print()

    # Winner
    winner = leaderboard[0]
    print(f"\n{'='*70}")
    print(f"  WINNER: {winner} ({stats[winner]['points']:.1f} pts, "
          f"{stats[winner]['wins']}W-{stats[winner]['losses']}L-{stats[winner]['draws']}D)")
    print(f"{'='*70}")

    # Save results
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    json_path = f"round_robin_{timestamp}.json"
    output = {
        "leaderboard": leaderboard,
        "stats": stats,
        "matchup_results": {f"{k[0]}_vs_{k[1]}": v for k, v in matchup_results.items()},
        "games": all_results,
    }
    tmp_path = json_path + ".tmp"
    json_data = json.dumps(output, indent=2)
    with open(tmp_path, "w") as f:
        f.write(json_data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp_path, json_path)
    print(f"\nResults saved to: {json_path} ({len(json_data)} bytes)")


if __name__ == "__main__":
    main()