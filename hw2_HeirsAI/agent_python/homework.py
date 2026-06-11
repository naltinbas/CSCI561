# homework.py
# Heirs AI agent (fast iterative-deepening alpha-beta with TT, quiescence, and robust time control)
#
# Output format: "<srcCol><srcRow> <dstCol><dstRow>"
# Columns: a b c d e f g h j k m n  (skips i and l)
# Rows: 1..12 with 1 at WHITE's home row (bottom), 12 at top.
#
# Notes:
# - No check/checkmate rules in Heirs.
# - Game ends when a Prince is captured.
# - Must never exceed remaining CPU time budget in input.txt.

import time
import random
from typing import List, Tuple, Dict, Optional

BOARD_N = 12
BOARD_SIZE = BOARD_N * BOARD_N
EMPTY = '.'

# Column letters: skip 'i' and 'l'
COLS = ['a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'j', 'k', 'm', 'n']
COL_TO_X = {c: i for i, c in enumerate(COLS)}

# Piece codes (white uppercase, black lowercase)
# B/b Baby, P/p Prince, X/x Princess, Y/y Pony, G/g Guard, T/t Tutor, S/s Scout, N/n Sibling
PIECE_TYPES = ['B', 'P', 'X', 'Y', 'G', 'T', 'S', 'N',
               'b', 'p', 'x', 'y', 'g', 't', 's', 'n']

# Material values (tunable)
VAL = {
    'P': 100000, 'p': 100000,
    'X': 900, 'x': 900,
    'S': 520, 's': 520,
    'G': 360, 'g': 360,
    'T': 350, 't': 350,
    'N': 260, 'n': 260,
    'Y': 210, 'y': 210,
    'B': 110, 'b': 110,
    '.': 0
}

# Directions
DIR8 = [(-1, -1), (-1, 0), (-1, 1),
        (0, -1),          (0, 1),
        (1, -1),  (1, 0), (1, 1)]
DIAG4 = [(-1, -1), (-1, 1), (1, -1), (1, 1)]
ORTH4 = [(-1, 0), (1, 0), (0, -1), (0, 1)]

INF = 10**18
MATE = 10**15  # bigger than any eval magnitude

# Move type: (src_index, dst_index, captured_char)
Move = Tuple[int, int, str]

# Zobrist hashing
_rng = random.Random(0xC0FFEE1234)
Z_PIECE = {p: [_rng.getrandbits(64) for _ in range(BOARD_SIZE)] for p in PIECE_TYPES if p != EMPTY}
Z_SIDE = _rng.getrandbits(64)


def idx(r: int, c: int) -> int:
    return r * BOARD_N + c


def rc(i: int) -> Tuple[int, int]:
    return divmod(i, BOARD_N)


def in_bounds(r: int, c: int) -> bool:
    return 0 <= r < BOARD_N and 0 <= c < BOARD_N


def is_white(piece: str) -> bool:
    return 'A' <= piece <= 'Z'


def is_black(piece: str) -> bool:
    return 'a' <= piece <= 'z'


def same_side(piece: str, white_to_move: bool) -> bool:
    return is_white(piece) if white_to_move else is_black(piece)


def opp_side(piece: str, white_to_move: bool) -> bool:
    return is_black(piece) if white_to_move else is_white(piece)


def board_hash(board: List[str], white_to_move: bool) -> int:
    h = 0
    for i, p in enumerate(board):
        if p != EMPTY:
            h ^= Z_PIECE[p][i]
    if white_to_move:
        h ^= Z_SIDE
    return h


def coord_from_index(i: int) -> str:
    r, c = rc(i)
    # Rows: 1 at bottom => internal r=11 maps to row 1, internal r=0 maps to row 12
    row_num = BOARD_N - r
    return f"{COLS[c]}{row_num}"


def parse_input(path: str = "input.txt") -> Tuple[bool, float, float, List[str]]:
    with open(path, "r") as f:
        lines = [ln.rstrip("\n") for ln in f]
    player = lines[0].strip()
    white_to_move = (player == "WHITE")
    t_me, t_opp = lines[1].split()
    t_me = float(t_me)
    t_opp = float(t_opp)
    grid = lines[2:2 + BOARD_N]
    board = []
    for row in grid:
        board.extend(list(row.strip()))
    return white_to_move, t_me, t_opp, board


def write_output(mv: Move, path: str = "output.txt") -> None:
    s, d, _cap = mv
    with open(path, "w") as f:
        f.write(f"{coord_from_index(s)} {coord_from_index(d)}")


# ---------- Move generation ----------

def gen_moves(board: List[str], white_to_move: bool) -> List[Move]:
    moves: List[Move] = []
    for i, p in enumerate(board):
        if p == EMPTY or not same_side(p, white_to_move):
            continue
        r, c = rc(i)
        pl = p.lower()

        if pl == 'b':  # Baby
            dirr = -1 if white_to_move else 1
            for dist in (1, 2):
                rr = r + dirr * dist
                if not (0 <= rr < BOARD_N):
                    continue
                inter_ok = True
                if dist == 2:
                    rmid = r + dirr
                    if board[idx(rmid, c)] != EMPTY:
                        inter_ok = False
                if not inter_ok:
                    continue
                j = idx(rr, c)
                tgt = board[j]
                if tgt == EMPTY:
                    moves.append((i, j, EMPTY))
                else:
                    if opp_side(tgt, white_to_move):
                        moves.append((i, j, tgt))

        elif pl == 'p':  # Prince
            for dr, dc in DIR8:
                rr, cc = r + dr, c + dc
                if not in_bounds(rr, cc):
                    continue
                j = idx(rr, cc)
                tgt = board[j]
                if tgt == EMPTY or opp_side(tgt, white_to_move):
                    moves.append((i, j, tgt))

        elif pl == 'x':  # Princess, up to 3 any dir (no jump)
            for dr, dc in DIR8:
                rr, cc = r, c
                for step in (1, 2, 3):
                    rr += dr
                    cc += dc
                    if not in_bounds(rr, cc):
                        break
                    j = idx(rr, cc)
                    tgt = board[j]
                    if tgt == EMPTY:
                        moves.append((i, j, EMPTY))
                    else:
                        if opp_side(tgt, white_to_move):
                            moves.append((i, j, tgt))
                        break

        elif pl == 'y':  # Pony, exactly 1 diagonal
            for dr, dc in DIAG4:
                rr, cc = r + dr, c + dc
                if not in_bounds(rr, cc):
                    continue
                j = idx(rr, cc)
                tgt = board[j]
                if tgt == EMPTY or opp_side(tgt, white_to_move):
                    moves.append((i, j, tgt))

        elif pl == 'g':  # Guard, up to 2 orthogonal (no jump)
            for dr, dc in ORTH4:
                rr, cc = r, c
                for step in (1, 2):
                    rr += dr
                    cc += dc
                    if not in_bounds(rr, cc):
                        break
                    j = idx(rr, cc)
                    tgt = board[j]
                    if tgt == EMPTY:
                        moves.append((i, j, EMPTY))
                    else:
                        if opp_side(tgt, white_to_move):
                            moves.append((i, j, tgt))
                        break

        elif pl == 't':  # Tutor, up to 2 diagonal (no jump)
            for dr, dc in DIAG4:
                rr, cc = r, c
                for step in (1, 2):
                    rr += dr
                    cc += dc
                    if not in_bounds(rr, cc):
                        break
                    j = idx(rr, cc)
                    tgt = board[j]
                    if tgt == EMPTY:
                        moves.append((i, j, EMPTY))
                    else:
                        if opp_side(tgt, white_to_move):
                            moves.append((i, j, tgt))
                        break

        elif pl == 's':  # Scout
            dirr = -1 if white_to_move else 1
            for fwd in (1, 2, 3):
                rr = r + dirr * fwd
                if not (0 <= rr < BOARD_N):
                    continue
                for side in (-1, 0, 1):
                    cc = c + side
                    if not (0 <= cc < BOARD_N):
                        continue
                    j = idx(rr, cc)
                    tgt = board[j]
                    if tgt == EMPTY or opp_side(tgt, white_to_move):
                        moves.append((i, j, tgt))

        elif pl == 'n':  # Sibling: 1 step any dir, must end adjacent to >=1 friendly piece
            for dr, dc in DIR8:
                rr, cc = r + dr, c + dc
                if not in_bounds(rr, cc):
                    continue
                j = idx(rr, cc)
                tgt = board[j]
                if tgt != EMPTY and not opp_side(tgt, white_to_move):
                    continue  # can't land on friendly
                # adjacency check around destination (excluding the moving sibling itself)
                ok = False
                for adr, adc in DIR8:
                    ar, ac = rr + adr, cc + adc
                    if not in_bounds(ar, ac):
                        continue
                    k = idx(ar, ac)
                    if k == i:
                        continue  # origin becomes empty
                    q = board[k]
                    if q != EMPTY and same_side(q, white_to_move):
                        ok = True
                        break
                if ok:
                    moves.append((i, j, tgt))

    return moves


# ---------- Fast prince-attack test (used in eval) ----------

def find_prince(board: List[str], white_prince: bool) -> int:
    target = 'P' if white_prince else 'p'
    for i, p in enumerate(board):
        if p == target:
            return i
    return -1


def attacked_by(board: List[str], sq: int, attacker_white: bool) -> bool:
    """Return True if square sq is capturable by attacker side next move (using capture rules)."""
    tr, tc = rc(sq)

    # 1) Baby attacks: forward 1 or 2 straight (with empty inter square for dist 2)
    dirr = -1 if attacker_white else 1
    # attacker baby at (tr - dirr*dist)?? Actually baby moves dirr, so source is behind target by -dirr*dist
    for dist in (1, 2):
        sr = tr - dirr * dist
        if 0 <= sr < BOARD_N:
            si = idx(sr, tc)
            p = board[si]
            if p == ('B' if attacker_white else 'b'):
                if dist == 2:
                    midr = tr - dirr * 1
                    if board[idx(midr, tc)] != EMPTY:
                        continue
                return True

    # 2) Prince attacks (adjacent)
    ap = 'P' if attacker_white else 'p'
    for dr, dc in DIR8:
        rr, cc = tr + dr, tc + dc
        if in_bounds(rr, cc) and board[idx(rr, cc)] == ap:
            return True

    # 3) Pony attacks (adjacent diagonal)
    ay = 'Y' if attacker_white else 'y'
    for dr, dc in DIAG4:
        rr, cc = tr + dr, tc + dc
        if in_bounds(rr, cc) and board[idx(rr, cc)] == ay:
            return True

    # 4) Guard attacks (1-2 orth, no jump)
    ag = 'G' if attacker_white else 'g'
    for dr, dc in ORTH4:
        rr, cc = tr, tc
        for step in (1, 2):
            rr += dr
            cc += dc
            if not in_bounds(rr, cc):
                break
            k = idx(rr, cc)
            if board[k] == ag:
                return True
            if board[k] != EMPTY:
                break

    # 5) Tutor attacks (1-2 diag, no jump)
    at = 'T' if attacker_white else 't'
    for dr, dc in DIAG4:
        rr, cc = tr, tc
        for step in (1, 2):
            rr += dr
            cc += dc
            if not in_bounds(rr, cc):
                break
            k = idx(rr, cc)
            if board[k] == at:
                return True
            if board[k] != EMPTY:
                break

    # 6) Princess attacks (1-3 any dir, no jump)
    ax = 'X' if attacker_white else 'x'
    for dr, dc in DIR8:
        rr, cc = tr, tc
        for step in (1, 2, 3):
            rr += dr
            cc += dc
            if not in_bounds(rr, cc):
                break
            k = idx(rr, cc)
            if board[k] == ax:
                return True
            if board[k] != EMPTY:
                break

    # 7) Scout attacks (reverse displacement; jumps allowed)
    aS = 'S' if attacker_white else 's'
    dirr = -1 if attacker_white else 1
    for fwd in (1, 2, 3):
        sr = tr - dirr * fwd
        if not (0 <= sr < BOARD_N):
            continue
        for side in (-1, 0, 1):
            sc = tc - side
            if not (0 <= sc < BOARD_N):
                continue
            if board[idx(sr, sc)] == aS:
                return True

    # 8) Sibling attacks: needs adjacency-to-friendly at destination.
    aN = 'N' if attacker_white else 'n'
    for dr, dc in DIR8:
        sr, sc = tr + dr, tc + dc
        if not in_bounds(sr, sc):
            continue
        si = idx(sr, sc)
        if board[si] != aN:
            continue
        # would sibling capturing on sq have friendly neighbor (other than itself) after move?
        # Equivalent: sq must be adjacent to at least one attacker piece other than this sibling.
        ok = False
        for adr, adc in DIR8:
            ar, ac = tr + adr, tc + adc
            if not in_bounds(ar, ac):
                continue
            k = idx(ar, ac)
            if k == si:
                continue
            q = board[k]
            if q != EMPTY and (is_white(q) if attacker_white else is_black(q)):
                ok = True
                break
        if ok:
            return True

    return False


# ---------- Evaluation ----------

def center_bonus(i: int) -> int:
    r, c = rc(i)
    # Manhattan distance to center (5.5, 5.5) approximated
    dr = abs(r - 5.5)
    dc = abs(c - 5.5)
    # closer => bigger bonus
    return int(12 - (dr + dc))


def evaluate(board: List[str], white_to_move: bool) -> int:
    # Material + light positional + formation + prince safety
    score = 0
    white_count = 0
    black_count = 0

    # Material + centralization
    for i, p in enumerate(board):
        if p == EMPTY:
            continue
        v = VAL[p]
        cb = center_bonus(i)
        if is_white(p):
            white_count += 1
            score += v
            if p.upper() in ('X', 'G', 'T', 'S', 'N', 'Y'):  # non-babies get more center love
                score += 4 * cb
            else:
                score += 2 * cb
        else:
            black_count += 1
            score -= v
            if p.lower() in ('x', 'g', 't', 's', 'n', 'y'):
                score -= 4 * cb
            else:
                score -= 2 * cb

    # Formation: reward adjacency clusters a bit (helps siblings/defense)
    for i, p in enumerate(board):
        if p == EMPTY:
            continue
        r, c = rc(i)
        adj = 0
        for dr, dc in DIR8:
            rr, cc = r + dr, c + dc
            if in_bounds(rr, cc):
                q = board[idx(rr, cc)]
                if q != EMPTY and (is_white(q) == is_white(p)):
                    adj += 1
        if is_white(p):
            score += 2 * adj
        else:
            score -= 2 * adj

    # Prince safety: penalize being capturable next ply (very important in Heirs)
    wp = find_prince(board, True)
    bp = find_prince(board, False)
    if wp != -1 and attacked_by(board, wp, attacker_white=False):
        score -= 1200
    if bp != -1 and attacked_by(board, bp, attacker_white=True):
        score += 1200

    # Mobility (small): helps avoid zugzwang-like stalls
    # Keep it light: only compute current side mobility
    m = len(gen_moves(board, True)) if white_to_move else len(gen_moves(board, False))
    if white_to_move:
        score += 2 * m
    else:
        score -= 2 * m

    # Return from side-to-move perspective for negamax convenience:
    return score if white_to_move else -score


# ---------- Search (negamax alpha-beta + TT + quiescence) ----------

# TT entry: (depth, value, flag)
# flag: 0 exact, 1 lowerbound, 2 upperbound
TT: Dict[int, Tuple[int, int, int]] = {}

KILLERS: List[List[Optional[Tuple[int, int]]]] = [[None, None] for _ in range(64)]
HISTORY: Dict[Tuple[int, int], int] = {}

def move_score(mv: Move, mover: str) -> int:
    s, d, cap = mv
    if cap != EMPTY:
        # MVV-LVA style
        return 100000 + 10 * VAL[cap] - VAL[mover]
    # History heuristic
    return HISTORY.get((s, d), 0)

def order_moves(board: List[str], moves: List[Move], white_to_move: bool, ply: int) -> List[Move]:
    if not moves:
        return moves
    k1 = KILLERS[ply][0]
    k2 = KILLERS[ply][1]
    scored = []
    for mv in moves:
        s, d, cap = mv
        mover = board[s]
        sc = move_score(mv, mover)
        if k1 is not None and (s, d) == k1:
            sc += 90000
        elif k2 is not None and (s, d) == k2:
            sc += 80000
        # mild "towards enemy prince" bias
        if cap == EMPTY and mover.lower() in ('x', 'g', 't', 's', 'n', 'y', 'b'):
            # approximate: prefer forward movement
            sr, _ = rc(s)
            dr, _ = rc(d)
            if white_to_move:
                sc += (sr - dr) * 10
            else:
                sc += (dr - sr) * 10
        scored.append((sc, mv))
    scored.sort(key=lambda x: x[0], reverse=True)
    return [mv for _, mv in scored]

def make_move(board: List[str], h: int, mv: Move, white_to_move: bool) -> Tuple[int, str]:
    s, d, cap = mv
    mover = board[s]
    # update hash
    h ^= Z_PIECE[mover][s]
    if cap != EMPTY:
        h ^= Z_PIECE[cap][d]
    h ^= Z_PIECE[mover][d]
    h ^= Z_SIDE  # flip side
    # update board
    board[s] = EMPTY
    board[d] = mover
    return h, mover

def undo_move(board: List[str], h: int, mv: Move, mover: str, cap: str) -> int:
    s, d, _oldcap = mv
    # undo board
    board[s] = mover
    board[d] = cap
    # undo hash: applying same toggles in reverse is same as forward toggles
    h ^= Z_SIDE
    h ^= Z_PIECE[mover][d]
    if cap != EMPTY:
        h ^= Z_PIECE[cap][d]
    h ^= Z_PIECE[mover][s]
    return h

def quiescence(board: List[str], h: int, alpha: int, beta: int, white_to_move: bool,
              deadline: float) -> int:
    if time.process_time() >= deadline:
        raise TimeoutError

    stand = evaluate(board, white_to_move)
    if stand >= beta:
        return beta
    if stand > alpha:
        alpha = stand

    moves = gen_moves(board, white_to_move)
    # only captures in quiescence
    caps = [mv for mv in moves if mv[2] != EMPTY]
    caps = order_moves(board, caps, white_to_move, ply=0)

    for mv in caps:
        # Immediate win if capturing prince
        if mv[2] in ('P', 'p'):
            return MATE - 1

        cap = mv[2]
        hh, mover = make_move(board, h, mv, white_to_move)
        try:
            val = -quiescence(board, hh, -beta, -alpha, not white_to_move, deadline)
        finally:
            hh = undo_move(board, hh, mv, mover, cap)

        if val >= beta:
            return beta
        if val > alpha:
            alpha = val
    return alpha

def negamax(board: List[str], h: int, depth: int, alpha: int, beta: int,
            white_to_move: bool, ply: int, deadline: float) -> int:
    if time.process_time() >= deadline:
        raise TimeoutError

    # Terminal: prince missing (should only happen after capture)
    wp = find_prince(board, True)
    bp = find_prince(board, False)
    if wp == -1:
        return -MATE + ply
    if bp == -1:
        return MATE - ply

    # TT probe
    ent = TT.get(h)
    if ent is not None:
        d0, v0, flag = ent
        if d0 >= depth:
            if flag == 0:
                return v0
            elif flag == 1:  # lower
                if v0 > alpha:
                    alpha = v0
            else:  # upper
                if v0 < beta:
                    beta = v0
            if alpha >= beta:
                return v0

    if depth == 0:
        return quiescence(board, h, alpha, beta, white_to_move, deadline)

    moves = gen_moves(board, white_to_move)
    if not moves:
        # Engine handles draw; but for search treat as very bad for side to move
        return -50000

    moves = order_moves(board, moves, white_to_move, ply)

    best = -INF
    orig_alpha = alpha

    for mv in moves:
        # If move captures opponent prince, it's instantly winning
        if mv[2] in ('P', 'p'):
            return MATE - ply

        cap = mv[2]
        hh, mover = make_move(board, h, mv, white_to_move)
        try:
            val = -negamax(board, hh, depth - 1, -beta, -alpha, not white_to_move, ply + 1, deadline)
        finally:
            hh = undo_move(board, hh, mv, mover, cap)

        if val > best:
            best = val
        if val > alpha:
            alpha = val
            # record history (quiet moves only)
            if cap == EMPTY:
                HISTORY[(mv[0], mv[1])] = HISTORY.get((mv[0], mv[1]), 0) + depth * depth
        if alpha >= beta:
            # killer move
            if cap == EMPTY:
                k1 = KILLERS[ply][0]
                if k1 != (mv[0], mv[1]):
                    KILLERS[ply][1] = KILLERS[ply][0]
                    KILLERS[ply][0] = (mv[0], mv[1])
            break

    # store TT
    flag = 0
    if best <= orig_alpha:
        flag = 2  # upper
    elif best >= beta:
        flag = 1  # lower
    TT[h] = (depth, best, flag)
    return best


# ---------- Root search + time management ----------

def choose_time_budget(t_me: float, board: List[str]) -> float:
    # conservative: reserve some time for the endgame
    # allocate more when we have lots of time; less when low.
    pieces = sum(1 for p in board if p != EMPTY)
    # fewer pieces -> tactics sharper; allow slightly more if time permits
    phase_boost = 1.15 if pieces <= 20 else (1.05 if pieces <= 32 else 1.0)

    if t_me <= 0.05:
        return max(0.001, t_me * 0.5)

    if t_me < 2.0:
        return max(0.01, t_me * 0.18)

    if t_me < 10.0:
        return min(0.45, t_me * 0.08) * phase_boost

    # normal
    return min(1.6, t_me * 0.05) * phase_boost


def pick_best_move(board: List[str], white_to_move: bool, t_me: float) -> Move:
    moves = gen_moves(board, white_to_move)
    if not moves:
        # Should not happen per spec; but return dummy safe
        return (0, 0, EMPTY)

    # Quick win check: capture prince now?
    for mv in moves:
        if mv[2] in ('P', 'p'):
            return mv

    # If only one legal move, play it instantly
    if len(moves) == 1:
        return moves[0]

    # Reset shallow search state per move (keep TT across moves for strength/speed)
    # but keep HISTORY/KILLERS since they help ordering through the game
    budget = choose_time_budget(t_me, board)
    start = time.process_time()
    deadline = start + max(0.002, min(budget, max(0.002, t_me - 0.002)))

    h0 = board_hash(board, white_to_move)

    best_move = moves[0]
    best_val = -INF

    depth = 1
    # We keep the last completed depth's best
    while True:
        if time.process_time() >= deadline:
            break
        try:
            # Root ordering: use latest best_move as PV bias
            ordered = order_moves(board, moves, white_to_move, ply=0)
            if best_move in ordered:
                ordered.remove(best_move)
                ordered.insert(0, best_move)

            local_best = ordered[0]
            local_best_val = -INF

            alpha, beta = -INF, INF
            for mv in ordered:
                if time.process_time() >= deadline:
                    raise TimeoutError
                if mv[2] in ('P', 'p'):
                    local_best = mv
                    local_best_val = MATE
                    break

                cap = mv[2]
                hh, mover = make_move(board, h0, mv, white_to_move)
                try:
                    val = -negamax(board, hh, depth - 1, -beta, -alpha, not white_to_move, 1, deadline)
                finally:
                    hh = undo_move(board, hh, mv, mover, cap)

                if val > local_best_val:
                    local_best_val = val
                    local_best = mv
                if val > alpha:
                    alpha = val

            # Depth finished successfully
            best_move = local_best
            best_val = local_best_val
            depth += 1
            if depth >= 10:  # hard cap
                break

        except TimeoutError:
            break

    return best_move


def main():
    white_to_move, t_me, _t_opp, board = parse_input("input.txt")
    mv = pick_best_move(board, white_to_move, t_me)
    write_output(mv, "output.txt")


if __name__ == "__main__":
    main()