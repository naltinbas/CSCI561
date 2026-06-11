// homework.cpp - Heirs AI agent (C++ port of v6 Python agent)
// Compile: g++ -O2 -std=c++17 -o homework homework.cpp
//
// Features: iterative deepening, PVS, LMR, NMP, check extensions,
// futility pruning, aspiration windows, TT with Zobrist hashing,
// killer/counter/history heuristics, quiescence search,
// calibration, repetition avoidance via playdata.txt

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <ctime>
#include <unistd.h>
#include <algorithm>
#include <vector>
#include <string>
#include <unordered_map>
#include <fstream>
#include <sstream>
#include <cassert>
#include <random>
#include <unordered_set>

// ═══════════════════════════════════════════════════════════════
// Constants
// ═══════════════════════════════════════════════════════════════

static const int BOARD_N = 12;
static const int BOARD_SIZE = BOARD_N * BOARD_N;
static const char EMPTY_SQ = '.';
static const long long INF_VAL = 1000000000000LL;
static const long long MATE_VAL = 1000000000LL;

// Piece encoding: 0=empty, 1-8=white pieces, 9-16=black pieces
// B=1,P=2,X=3,Y=4,G=5,T=6,S=7,N=8
// b=9,p=10,x=11,y=12,g=13,t=14,s=15,n=16
static const int EMPTY = 0;
static const int WB = 1, WP = 2, WX = 3, WY = 4, WG = 5, WT = 6, WS = 7, WN = 8;
static const int BB = 9, BP = 10, BX = 11, BY = 12, BG = 13, BT = 14, BS = 15, BN = 16;
static const int NUM_PIECE_TYPES = 17; // 0..16

static inline bool is_white(int p) { return p >= 1 && p <= 8; }
static inline bool is_black(int p) { return p >= 9 && p <= 16; }
static inline bool same_side(int p, bool white_to_move) {
    return white_to_move ? is_white(p) : is_black(p);
}
static inline bool opp_side(int p, bool white_to_move) {
    return white_to_move ? is_black(p) : is_white(p);
}
// Get lowercase piece type (1-8 range)
static inline int piece_type(int p) { return p <= 8 ? p : p - 8; }

static char piece_to_char(int p) {
    static const char tbl[] = ".BPXYGTSNbpxygtsn";
    return tbl[p];
}
static int char_to_piece(char c) {
    static const char tbl[] = ".BPXYGTSNbpxygtsn";
    for (int i = 0; i < 17; i++) if (tbl[i] == c) return i;
    return 0;
}

static std::mt19937 g_rng(std::random_device{}() ^ (unsigned)getpid() ^ (unsigned)time(nullptr));

static const char* COLS = "abcdefghjkmn";  // skips i and l
static int col_to_x(char c) {
    for (int i = 0; i < 12; i++) if (COLS[i] == c) return i;
    return -1;
}

static inline int idx(int r, int c) { return r * BOARD_N + c; }
static inline int row_of(int i) { return i / BOARD_N; }
static inline int col_of(int i) { return i % BOARD_N; }
static inline bool in_bounds(int r, int c) { return r >= 0 && r < BOARD_N && c >= 0 && c < BOARD_N; }

// Directions
static const int DIR8[8][2] = { {-1,-1},{-1,0},{-1,1},{0,-1},{0,1},{1,-1},{1,0},{1,1} };
static const int DIAG4[4][2] = { {-1,-1},{-1,1},{1,-1},{1,1} };
static const int ORTH4[4][2] = { {-1,0},{1,0},{0,-1},{0,1} };

// ── Tuned material values (strategic analysis) ──
// Princess is the primary assassin - very high value
// TUNABLE:val_X
static int VAL_X = 700;
// Scouts can jump - very dangerous, key for prince capture
// TUNABLE:val_S
static int VAL_S = 380;
// TUNABLE:val_G
static int VAL_G = 280;
// TUNABLE:val_T
static int VAL_T = 220;
// TUNABLE:val_N
static int VAL_N = 160;
// TUNABLE:val_Y
static int VAL_Y = 150;
// TUNABLE:val_B
static int VAL_B = 100;

// piece_val defined after PIECE_VAL initialization below
static inline int piece_val(int p);

// ═══════════════════════════════════════════════════════════════
// Board state
// ═══════════════════════════════════════════════════════════════

static int board[BOARD_SIZE];
static bool white_to_move_global;
static double t_me, t_opp;
static int ply_since_action = 0; // tracks 50-move rule counter

// ── Piece list for fast iteration ──
static int piece_list[BOARD_SIZE]; // squares that have pieces
static int piece_count = 0;
static int white_prince_sq = -1;  // cached prince positions
static int black_prince_sq = -1;

// Precomputed piece values (indexed by piece code 0-16)
static int PIECE_VAL[17] = {0};

static void init_piece_val() {
    PIECE_VAL[WB] = VAL_B; PIECE_VAL[BB] = VAL_B;
    PIECE_VAL[WP] = 100000; PIECE_VAL[BP] = 100000;
    PIECE_VAL[WX] = VAL_X; PIECE_VAL[BX] = VAL_X;
    PIECE_VAL[WY] = VAL_Y; PIECE_VAL[BY] = VAL_Y;
    PIECE_VAL[WG] = VAL_G; PIECE_VAL[BG] = VAL_G;
    PIECE_VAL[WT] = VAL_T; PIECE_VAL[BT] = VAL_T;
    PIECE_VAL[WS] = VAL_S; PIECE_VAL[BS] = VAL_S;
    PIECE_VAL[WN] = VAL_N; PIECE_VAL[BN] = VAL_N;
}

static inline int piece_val(int p) {
    return PIECE_VAL[p];
}

static void rebuild_piece_list() {
    piece_count = 0;
    white_prince_sq = -1;
    black_prince_sq = -1;
    for (int i = 0; i < BOARD_SIZE; i++) {
        if (board[i] != EMPTY) {
            piece_list[piece_count++] = i;
            if (board[i] == WP) white_prince_sq = i;
            else if (board[i] == BP) black_prince_sq = i;
        }
    }
}

// ═══════════════════════════════════════════════════════════════
// Zobrist hashing
// ═══════════════════════════════════════════════════════════════

static unsigned long long Z_PIECE[17][BOARD_SIZE];
static unsigned long long Z_SIDE;

static unsigned long long xorshift64(unsigned long long& state) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

static void init_zobrist() {
    // Random seed each game for non-deterministic play
    unsigned long long state = ((unsigned long long)g_rng() << 32) | g_rng();
    if (state == 0) state = 1;
    for (int p = 0; p < 17; p++) {
        for (int sq = 0; sq < BOARD_SIZE; sq++) {
            Z_PIECE[p][sq] = xorshift64(state);
        }
    }
    Z_SIDE = xorshift64(state);
}

static unsigned long long compute_hash() {
    unsigned long long h = 0;
    for (int i = 0; i < BOARD_SIZE; i++) {
        if (board[i] != EMPTY) h ^= Z_PIECE[board[i]][i];
    }
    if (white_to_move_global) h ^= Z_SIDE;
    return h;
}

// ═══════════════════════════════════════════════════════════════
// Move representation
// ═══════════════════════════════════════════════════════════════

struct Move {
    short src, dst;
    int captured; // piece at dst before move (0=empty)
    bool operator==(const Move& o) const { return src == o.src && dst == o.dst; }
    bool operator!=(const Move& o) const { return !(*this == o); }
};

static const Move NULL_MOVE = { -1, -1, 0 };

// ═══════════════════════════════════════════════════════════════
// Move generation
// ═══════════════════════════════════════════════════════════════

static int gen_moves(Move* moves, bool wtm) {
    int count = 0;
    for (int i = 0; i < BOARD_SIZE; i++) {
        int p = board[i];
        if (p == EMPTY || !same_side(p, wtm)) continue;
        int r = row_of(i), c = col_of(i);
        int pt = piece_type(p);

        if (pt == 1) { // Baby
            int dirr = wtm ? -1 : 1;
            for (int dist = 1; dist <= 2; dist++) {
                int rr = r + dirr * dist;
                if (rr < 0 || rr >= BOARD_N) continue;
                if (dist == 2) {
                    int rmid = r + dirr;
                    if (board[idx(rmid, c)] != EMPTY) continue;
                }
                int j = idx(rr, c);
                int tgt = board[j];
                if (tgt == EMPTY || opp_side(tgt, wtm))
                    moves[count++] = { (short)i, (short)j, tgt };
            }
        }
        else if (pt == 2) { // Prince
            for (int d = 0; d < 8; d++) {
                int rr = r + DIR8[d][0], cc = c + DIR8[d][1];
                if (!in_bounds(rr, cc)) continue;
                int j = idx(rr, cc);
                int tgt = board[j];
                if (tgt == EMPTY || opp_side(tgt, wtm))
                    moves[count++] = { (short)i, (short)j, tgt };
            }
        }
        else if (pt == 3) { // Princess, up to 3 any dir
            for (int d = 0; d < 8; d++) {
                int rr = r, cc = c;
                for (int step = 0; step < 3; step++) {
                    rr += DIR8[d][0]; cc += DIR8[d][1];
                    if (!in_bounds(rr, cc)) break;
                    int j = idx(rr, cc);
                    int tgt = board[j];
                    if (tgt == EMPTY) {
                        moves[count++] = { (short)i, (short)j, EMPTY };
                    }
                    else {
                        if (opp_side(tgt, wtm))
                            moves[count++] = { (short)i, (short)j, tgt };
                        break;
                    }
                }
            }
        }
        else if (pt == 4) { // Pony, exactly 1 diagonal
            for (int d = 0; d < 4; d++) {
                int rr = r + DIAG4[d][0], cc = c + DIAG4[d][1];
                if (!in_bounds(rr, cc)) continue;
                int j = idx(rr, cc);
                int tgt = board[j];
                if (tgt == EMPTY || opp_side(tgt, wtm))
                    moves[count++] = { (short)i, (short)j, tgt };
            }
        }
        else if (pt == 5) { // Guard, up to 2 orthogonal
            for (int d = 0; d < 4; d++) {
                int rr = r, cc = c;
                for (int step = 0; step < 2; step++) {
                    rr += ORTH4[d][0]; cc += ORTH4[d][1];
                    if (!in_bounds(rr, cc)) break;
                    int j = idx(rr, cc);
                    int tgt = board[j];
                    if (tgt == EMPTY) {
                        moves[count++] = { (short)i, (short)j, EMPTY };
                    }
                    else {
                        if (opp_side(tgt, wtm))
                            moves[count++] = { (short)i, (short)j, tgt };
                        break;
                    }
                }
            }
        }
        else if (pt == 6) { // Tutor, up to 2 diagonal
            for (int d = 0; d < 4; d++) {
                int rr = r, cc = c;
                for (int step = 0; step < 2; step++) {
                    rr += DIAG4[d][0]; cc += DIAG4[d][1];
                    if (!in_bounds(rr, cc)) break;
                    int j = idx(rr, cc);
                    int tgt = board[j];
                    if (tgt == EMPTY) {
                        moves[count++] = { (short)i, (short)j, EMPTY };
                    }
                    else {
                        if (opp_side(tgt, wtm))
                            moves[count++] = { (short)i, (short)j, tgt };
                        break;
                    }
                }
            }
        }
        else if (pt == 7) { // Scout: forward 1-3, side -1/0/+1, can jump
            int dirr = wtm ? -1 : 1;
            for (int fwd = 1; fwd <= 3; fwd++) {
                int rr = r + dirr * fwd;
                if (rr < 0 || rr >= BOARD_N) continue;
                for (int side = -1; side <= 1; side++) {
                    int cc = c + side;
                    if (cc < 0 || cc >= BOARD_N) continue;
                    int j = idx(rr, cc);
                    int tgt = board[j];
                    if (tgt == EMPTY || opp_side(tgt, wtm))
                        moves[count++] = { (short)i, (short)j, tgt };
                }
            }
        }
        else if (pt == 8) { // Sibling: 1 step any dir, must end adjacent to friendly
            for (int d = 0; d < 8; d++) {
                int rr = r + DIR8[d][0], cc = c + DIR8[d][1];
                if (!in_bounds(rr, cc)) continue;
                int j = idx(rr, cc);
                int tgt = board[j];
                if (tgt != EMPTY && !opp_side(tgt, wtm)) continue; // can't land on friendly
                bool ok = false;
                for (int ad = 0; ad < 8; ad++) {
                    int ar = rr + DIR8[ad][0], ac = cc + DIR8[ad][1];
                    if (!in_bounds(ar, ac)) continue;
                    int k = idx(ar, ac);
                    if (k == i) continue; // skip origin
                    if (board[k] != EMPTY && same_side(board[k], wtm)) {
                        ok = true;
                        break;
                    }
                }
                if (ok) moves[count++] = { (short)i, (short)j, tgt };
            }
        }
    }
    return count;
}

// ═══════════════════════════════════════════════════════════════
// Attack detection
// ═══════════════════════════════════════════════════════════════

static int find_prince(bool white_prince) {
    return white_prince ? white_prince_sq : black_prince_sq;
}

static int min_dist_to_enemy_prince(bool attacker_white) {
    int target = find_prince(!attacker_white);
    if (target == -1) return 0;
    int tr = row_of(target), tc = col_of(target);
    int best = 99;
    for (int i = 0; i < BOARD_SIZE; i++) {
        int p = board[i];
        if (p == EMPTY) continue;
        if (attacker_white ? !is_white(p) : !is_black(p)) continue;
        if (piece_type(p) == 1) continue; // babies are poor chasers
        int d = abs(row_of(i) - tr) + abs(col_of(i) - tc);
        if (d < best) best = d;
    }
    return best == 99 ? 0 : best;
}

static bool attacked_by(int sq, bool attacker_white) {
    int tr = row_of(sq), tc = col_of(sq);

    // Baby attacks
    int ab = attacker_white ? WB : BB;
    int dirr = attacker_white ? -1 : 1;
    for (int dist = 1; dist <= 2; dist++) {
        int sr = tr - dirr * dist;
        if (sr < 0 || sr >= BOARD_N) continue;
        if (board[idx(sr, tc)] == ab) {
            if (dist == 2) {
                int midr = tr - dirr;
                if (board[idx(midr, tc)] != EMPTY) continue;
            }
            return true;
        }
    }

    // Prince attacks
    int ap = attacker_white ? WP : BP;
    for (int d = 0; d < 8; d++) {
        int rr = tr + DIR8[d][0], cc = tc + DIR8[d][1];
        if (in_bounds(rr, cc) && board[idx(rr, cc)] == ap) return true;
    }

    // Pony attacks
    int ay = attacker_white ? WY : BY;
    for (int d = 0; d < 4; d++) {
        int rr = tr + DIAG4[d][0], cc = tc + DIAG4[d][1];
        if (in_bounds(rr, cc) && board[idx(rr, cc)] == ay) return true;
    }

    // Guard attacks (up to 2 orthogonal)
    int ag = attacker_white ? WG : BG;
    for (int d = 0; d < 4; d++) {
        int rr = tr, cc = tc;
        for (int step = 0; step < 2; step++) {
            rr += ORTH4[d][0]; cc += ORTH4[d][1];
            if (!in_bounds(rr, cc)) break;
            int k = idx(rr, cc);
            if (board[k] == ag) return true;
            if (board[k] != EMPTY) break;
        }
    }

    // Tutor attacks (up to 2 diagonal)
    int at = attacker_white ? WT : BT;
    for (int d = 0; d < 4; d++) {
        int rr = tr, cc = tc;
        for (int step = 0; step < 2; step++) {
            rr += DIAG4[d][0]; cc += DIAG4[d][1];
            if (!in_bounds(rr, cc)) break;
            int k = idx(rr, cc);
            if (board[k] == at) return true;
            if (board[k] != EMPTY) break;
        }
    }

    // Princess attacks (up to 3 any dir)
    int ax = attacker_white ? WX : BX;
    for (int d = 0; d < 8; d++) {
        int rr = tr, cc = tc;
        for (int step = 0; step < 3; step++) {
            rr += DIR8[d][0]; cc += DIR8[d][1];
            if (!in_bounds(rr, cc)) break;
            int k = idx(rr, cc);
            if (board[k] == ax) return true;
            if (board[k] != EMPTY) break;
        }
    }

    // Scout attacks
    int as_ = attacker_white ? WS : BS;
    int sdirr = attacker_white ? -1 : 1;
    for (int fwd = 1; fwd <= 3; fwd++) {
        int sr = tr - sdirr * fwd;
        if (sr < 0 || sr >= BOARD_N) continue;
        for (int side = -1; side <= 1; side++) {
            int sc = tc - side;
            if (sc < 0 || sc >= BOARD_N) continue;
            if (board[idx(sr, sc)] == as_) return true;
        }
    }

    // Sibling attacks
    int an = attacker_white ? WN : BN;
    for (int d = 0; d < 8; d++) {
        int sr = tr + DIR8[d][0], sc = tc + DIR8[d][1];
        if (!in_bounds(sr, sc)) continue;
        int si = idx(sr, sc);
        if (board[si] != an) continue;
        bool ok = false;
        for (int ad = 0; ad < 8; ad++) {
            int ar = tr + DIR8[ad][0], ac = tc + DIR8[ad][1];
            if (!in_bounds(ar, ac)) continue;
            int k = idx(ar, ac);
            if (k == si) continue;
            if (board[k] != EMPTY && (attacker_white ? is_white(board[k]) : is_black(board[k]))) {
                ok = true; break;
            }
        }
        if (ok) return true;
    }

    return false;
}

static int count_attackers_on(int sq, bool attacker_white) {
    int cnt = 0;
    int tr = row_of(sq), tc = col_of(sq);

    // Baby
    int ab = attacker_white ? WB : BB;
    int dirr = attacker_white ? -1 : 1;
    for (int dist = 1; dist <= 2; dist++) {
        int sr = tr - dirr * dist;
        if (sr < 0 || sr >= BOARD_N) continue;
        if (board[idx(sr, tc)] == ab) {
            if (dist == 2) {
                int midr = tr - dirr;
                if (board[idx(midr, tc)] != EMPTY) continue;
            }
            cnt++;
        }
    }

    // Prince
    int ap = attacker_white ? WP : BP;
    for (int d = 0; d < 8; d++) {
        int rr = tr + DIR8[d][0], cc = tc + DIR8[d][1];
        if (in_bounds(rr, cc) && board[idx(rr, cc)] == ap) cnt++;
    }

    // Pony
    int ay = attacker_white ? WY : BY;
    for (int d = 0; d < 4; d++) {
        int rr = tr + DIAG4[d][0], cc = tc + DIAG4[d][1];
        if (in_bounds(rr, cc) && board[idx(rr, cc)] == ay) cnt++;
    }

    // Guard
    int ag = attacker_white ? WG : BG;
    for (int d = 0; d < 4; d++) {
        int rr = tr, cc = tc;
        for (int step = 0; step < 2; step++) {
            rr += ORTH4[d][0]; cc += ORTH4[d][1];
            if (!in_bounds(rr, cc)) break;
            int k = idx(rr, cc);
            if (board[k] == ag) { cnt++; break; }
            if (board[k] != EMPTY) break;
        }
    }

    // Tutor
    int at = attacker_white ? WT : BT;
    for (int d = 0; d < 4; d++) {
        int rr = tr, cc = tc;
        for (int step = 0; step < 2; step++) {
            rr += DIAG4[d][0]; cc += DIAG4[d][1];
            if (!in_bounds(rr, cc)) break;
            int k = idx(rr, cc);
            if (board[k] == at) { cnt++; break; }
            if (board[k] != EMPTY) break;
        }
    }

    // Princess
    int ax = attacker_white ? WX : BX;
    for (int d = 0; d < 8; d++) {
        int rr = tr, cc = tc;
        for (int step = 0; step < 3; step++) {
            rr += DIR8[d][0]; cc += DIR8[d][1];
            if (!in_bounds(rr, cc)) break;
            int k = idx(rr, cc);
            if (board[k] == ax) { cnt++; break; }
            if (board[k] != EMPTY) break;
        }
    }

    // Scout
    int as_ = attacker_white ? WS : BS;
    int sdirr = attacker_white ? -1 : 1;
    for (int fwd = 1; fwd <= 3; fwd++) {
        int sr = tr - sdirr * fwd;
        if (sr < 0 || sr >= BOARD_N) continue;
        for (int side = -1; side <= 1; side++) {
            int sc = tc - side;
            if (sc < 0 || sc >= BOARD_N) continue;
            if (board[idx(sr, sc)] == as_) cnt++;
        }
    }

    // Sibling
    int an = attacker_white ? WN : BN;
    for (int d = 0; d < 8; d++) {
        int sr = tr + DIR8[d][0], sc = tc + DIR8[d][1];
        if (!in_bounds(sr, sc)) continue;
        int si = idx(sr, sc);
        if (board[si] != an) continue;
        bool ok = false;
        for (int ad = 0; ad < 8; ad++) {
            int ar = tr + DIR8[ad][0], ac = tc + DIR8[ad][1];
            if (!in_bounds(ar, ac)) continue;
            int k = idx(ar, ac);
            if (k == si) continue;
            if (board[k] != EMPTY && (attacker_white ? is_white(board[k]) : is_black(board[k]))) {
                ok = true; break;
            }
        }
        if (ok) cnt++;
    }

    return cnt;
}

// ═══════════════════════════════════════════════════════════════
// Evaluation
// ═══════════════════════════════════════════════════════════════

// Precomputed tables
static int CENTER_BONUS[BOARD_SIZE];
static int BABY_ADV_WHITE[BOARD_N];
static int BABY_ADV_BLACK[BOARD_N];

static void init_eval_tables() {
    for (int i = 0; i < BOARD_SIZE; i++) {
        int r = row_of(i), c = col_of(i);
        CENTER_BONUS[i] = (int)(12 - (abs(r - 5.5) + abs(c - 5.5)));
    }
    for (int r = 0; r < BOARD_N; r++) {
        // TUNABLE:baby_advance
        BABY_ADV_WHITE[r] = (BOARD_N - 1 - r) * 11;
        BABY_ADV_BLACK[r] = r * 11;
    }
}

static int prince_tropism(int prince_sq, bool attacker_white) {
    if (prince_sq == -1) return 0;
    int pr = row_of(prince_sq), pc = col_of(prince_sq);
    int bonus = 0;
    for (int i = 0; i < BOARD_SIZE; i++) {
        int p = board[i];
        if (p == EMPTY) continue;
        if (attacker_white ? !is_white(p) : !is_black(p)) continue;
        int pt = piece_type(p);
        if (pt == 2 || pt == 1) continue; // skip prince/baby
        int r = row_of(i), c = col_of(i);
        int dist = abs(r - pr) + abs(c - pc);
        if (dist <= 4) {
            int pw = 1;
            if (pt == 3) pw = 3;      // Princess
            else if (pt == 5 || pt == 6 || pt == 7) pw = 2; // Guard/Tutor/Scout
            bonus += pw * (5 - dist);
        }
    }
    return bonus;
}

static long long evaluate(bool wtm) {
    long long score = 0;
    int white_count = 0, black_count = 0;
    long long white_mat = 0, black_mat = 0;
    int wp = white_prince_sq;
    int bp = black_prince_sq;
    int bpr = -1, bpc = -1, wpr = -1, wpc = -1;
    if (wp != -1) { wpr = row_of(wp); wpc = col_of(wp); }
    if (bp != -1) { bpr = row_of(bp); bpc = col_of(bp); }

    // Count pieces that can potentially reach opponent's prince (within dist 3)
    int w_near_bp = 0, b_near_wp = 0; // pieces within striking distance

    for (int i = 0; i < BOARD_SIZE; i++) {
        int p = board[i];
        if (p == EMPTY) continue;
        int v = PIECE_VAL[p];
        int r = row_of(i), c = col_of(i);
        int pt = piece_type(p);
        bool pw = is_white(p);
        int sign = pw ? 1 : -1;

        if (pw) { white_count++; if (pt != 2) white_mat += v; }
        else    { black_count++; if (pt != 2) black_mat += v; }

        // 1. Material (dominant term)
        score += sign * v;

        // 2. Positional terms by piece type
        int cb = CENTER_BONUS[i];

        if (pt == 1) { // Baby
            // Advance bonus with diminishing returns past midboard
            // White babies: row 0=top(opp back), row 11=bottom(own back)
            // Advancing means going to lower row numbers for white
            int adv = pw ? (BOARD_N - 1 - r) : r;
            // Good advance: rows 2-6 from start. Past that, diminishing.
            int baby_bonus;
            if (adv <= 6) baby_bonus = adv * 6;
            else baby_bonus = 36 - (adv - 6) * 4; // penalty for over-advance
            score += sign * baby_bonus;
            // Baby captures straight forward - bonus if enemy piece is ahead
            int fwd = pw ? -1 : 1;
            for (int fd = 1; fd <= 2; fd++) {
                int fr = r + fwd * fd;
                if (fr >= 0 && fr < BOARD_N && board[idx(fr, c)] != EMPTY && opp_side(board[idx(fr, c)], pw)) {
                    score += sign * 15; // can potentially capture
                    break;
                }
            }
        } else if (pt == 2) { // Prince
            // Prince safety: stay back, especially early
            int home_row = pw ? BOARD_N - 1 : 0;
            int dist_from_home = abs(r - home_row);
            int pc_total = white_count + black_count;
            if (pc_total > 30) {
                // Opening/early: strong penalty for Prince advancing
                if (dist_from_home > 2) score -= sign * (dist_from_home - 2) * 60;
                else if (dist_from_home > 1) score -= sign * 15;
            } else if (pc_total > 20) {
                // Midgame: moderate penalty
                if (dist_from_home > 3) score -= sign * (dist_from_home - 3) * 30;
            }
            // Small center bonus only in endgame
            if (pc_total <= 20) score += sign * cb;
        } else { // Major pieces
            score += sign * 2 * cb;

            // Tropism: attract pieces toward opponent's prince
            int opp_pr = pw ? bpr : wpr;
            int opp_pc = pw ? bpc : wpc;
            if (opp_pr >= 0) {
                int dist = abs(r - opp_pr) + abs(c - opp_pc);
                if (dist <= 3) {
                    if (pw) w_near_bp++; else b_near_wp++;
                }
                // Piece-specific tropism
                if (pt == 3) { // Princess: primary assassin, 3-sq range
                    int chebyshev = std::max(abs(r - opp_pr), abs(c - opp_pc));
                    if (chebyshev <= 3) score += sign * 40; // in killing range!
                    else if (chebyshev <= 5) score += sign * (6 - chebyshev) * 8;
                } else if (pt == 7) { // Scout: can jump, dangerous from 3 rows
                    int fwd_dist = pw ? (opp_pr - r) : (r - opp_pr);
                    // Fix direction for our black scouts only
                    if (!white_to_move_global && !pw) fwd_dist = opp_pr - r;
                    if (fwd_dist > 0 && fwd_dist <= 3 && abs(c - opp_pc) <= 1)
                        score += sign * 35; // Scout in lethal position
                    else if (dist <= 5)
                        score += sign * (6 - dist) * 5;
                } else { // Guard, Tutor, Pony, Sibling
                    if (dist <= 5)
                        score += sign * (6 - dist) * 3;
                }
            }
        }
    }

    int total_pieces = white_count + black_count;
    long long mat_diff = white_mat - black_mat;

    // 3. Multi-threat bonus: multiple pieces near opponent prince
    // "If you threaten from two directions, only one can be blocked"
    if (w_near_bp >= 3) score += 300;
    else if (w_near_bp >= 2) score += 120;
    if (b_near_wp >= 3) score -= 300;
    else if (b_near_wp >= 2) score -= 120;

    // 4. Prince safety (symmetric, fast)
    auto prince_eval = [&](int psq, bool pw) -> long long {
        if (psq == -1) return 0;
        int pr = row_of(psq), pc = col_of(psq);
        int sign = pw ? 1 : -1;
        long long ps = 0;
        int def = 0, esc = 0, enemy = 0;
        for (int d = 0; d < 8; d++) {
            int rr = pr + DIR8[d][0], cc = pc + DIR8[d][1];
            if (!in_bounds(rr, cc)) continue;
            int q = board[idx(rr, cc)];
            if (q == EMPTY) esc++;
            else if (is_white(q) == pw) def++;
            else enemy++;
        }
        if (def >= 3) ps += 100;
        else if (def >= 2) ps += 50;
        else if (def == 1) ps -= 30;
        else ps -= 120;

        if (enemy >= 2) ps -= 4000;
        else if (enemy == 1) ps -= 2000;

        if (esc == 0 && enemy > 0) ps -= 3000;
        if (esc <= 1 && enemy >= 2) ps -= 4000;
        if (esc == 0 && def == 0) ps -= 1500;

        if (pr == 0 || pr == BOARD_N-1 || pc == 0 || pc == BOARD_N-1) ps -= 150;
        if ((pr == 0 || pr == BOARD_N-1) && (pc == 0 || pc == BOARD_N-1)) ps -= 350;

        // Ranged threats: scouts and princesses can attack from distance
        int ranged = 0;
        int enemy_scout = pw ? BS : WS;
        int enemy_fwd = pw ? 1 : -1;
        for (int fwd = 1; fwd <= 3; fwd++) {
            int sr = pr + enemy_fwd * fwd;
            if (sr < 0 || sr >= BOARD_N) continue;
            for (int side = -1; side <= 1; side++) {
                int sc = pc + side;
                if (sc < 0 || sc >= BOARD_N) continue;
                if (board[idx(sr, sc)] == enemy_scout) ranged++;
            }
        }
        int enemy_princess = pw ? BX : WX;
        for (int d = 0; d < 8; d++) {
            int rr = pr, cc = pc;
            for (int step = 0; step < 3; step++) {
                rr += DIR8[d][0]; cc += DIR8[d][1];
                if (!in_bounds(rr, cc)) break;
                int q = board[idx(rr, cc)];
                if (q == enemy_princess) { ranged++; break; }
                if (q != EMPTY) break;
            }
        }
        if (ranged >= 2) ps -= 1500;
        else if (ranged >= 1) ps -= 500;

        return sign * ps;
    };

    score += prince_eval(wp, true);
    score += prince_eval(bp, false);

    // 5. Attack bonus on opponent's prince
    auto attack_eval = [&](int opsq, bool aw) -> long long {
        if (opsq == -1) return 0;
        int opr = row_of(opsq), opc = col_of(opsq);
        int sign = aw ? 1 : -1;
        long long ab = 0;
        int nearby = 0, esc = 0;
        for (int d = 0; d < 8; d++) {
            int rr = opr + DIR8[d][0], cc = opc + DIR8[d][1];
            if (!in_bounds(rr, cc)) continue;
            int q = board[idx(rr, cc)];
            if (q == EMPTY) esc++;
            else if (is_white(q) == aw) nearby++;
        }
        if (nearby >= 2) ab += 4500;
        else if (nearby >= 1) ab += 1800;
        if (esc <= 2 && nearby > 0) ab += 1000;
        if (esc == 0) ab += 500;
        if (opr == 0 || opr == BOARD_N-1 || opc == 0 || opc == BOARD_N-1) ab += 200;
        if ((opr == 0 || opr == BOARD_N-1) && (opc == 0 || opc == BOARD_N-1)) ab += 400;
        return sign * ab;
    };

    score += attack_eval(bp, true);
    score += attack_eval(wp, false);

    // 6. Material advantage exploitation - push to trade when ahead
    int non_prince = white_count + black_count - 2;
    if (mat_diff > 200) {
        score += (24 - non_prince) * 10; // stronger trade incentive
        // When ahead in material, push pieces toward opponent prince
        score += mat_diff / 10;
    }
    else if (mat_diff < -200) {
        score -= (24 - non_prince) * 10;
        score += mat_diff / 10;
    }

    // 7. Draw awareness - avoid repetitions when winning
    if (ply_since_action >= 30) {
        if (mat_diff > 100) score += 100;      // we're winning, avoid draw
        else if (mat_diff < -100) score -= 100; // losing, draw is OK
    }

    // 8. Endgame prince restriction - corner the opponent's prince
    if (total_pieces <= 16) {
        auto mobility_bonus = [&](int psq) -> int {
            if (psq == -1) return 0;
            int pr = row_of(psq), pc = col_of(psq);
            int esc = 0;
            for (int d = 0; d < 8; d++) {
                int rr = pr + DIR8[d][0], cc = pc + DIR8[d][1];
                if (in_bounds(rr, cc) && board[idx(rr, cc)] == EMPTY) esc++;
            }
            return (8 - esc) * 25;
        };
        score += mobility_bonus(bp);
        score -= mobility_bonus(wp);
    }

    return wtm ? score : -score;
}

// ═══════════════════════════════════════════════════════════════
// Transposition Table
// ═══════════════════════════════════════════════════════════════

static const int TT_BUCKETS = 1 << 21; // 2M buckets
static const int TT_ENTRIES = TT_BUCKETS * 2; // 2-way set-associative, 4M total

struct TTEntry {
    unsigned long long key;
    long long value;
    Move best_move;
    short depth;
    char flag; // 0=exact, 1=lower, 2=upper
    char age;
};

static TTEntry TT[(1 << 21) * 2];
static char tt_age = 0;

static void tt_store(unsigned long long h, int depth, long long value, int flag, Move best) {
    int base = (int)(h & (TT_BUCKETS - 1)) * 2;
    TTEntry& e0 = TT[base];
    TTEntry& e1 = TT[base + 1];

    // Same position - always update
    if (e0.key == h) { e0 = {h, value, best, (short)depth, (char)flag, tt_age}; return; }
    if (e1.key == h) { e1 = {h, value, best, (short)depth, (char)flag, tt_age}; return; }

    // Replace stale entry first
    if (e0.age != tt_age) { e0 = {h, value, best, (short)depth, (char)flag, tt_age}; return; }
    if (e1.age != tt_age) { e1 = {h, value, best, (short)depth, (char)flag, tt_age}; return; }

    // Both current - replace the shallower one
    if (e0.depth <= e1.depth)
        e0 = {h, value, best, (short)depth, (char)flag, tt_age};
    else
        e1 = {h, value, best, (short)depth, (char)flag, tt_age};
}

static TTEntry* tt_probe(unsigned long long h) {
    int base = (int)(h & (TT_BUCKETS - 1)) * 2;
    if (TT[base].key == h) return &TT[base];
    if (TT[base + 1].key == h) return &TT[base + 1];
    return nullptr;
}

// ═══════════════════════════════════════════════════════════════
// Search infrastructure
// ═══════════════════════════════════════════════════════════════

// Killer moves
static Move killers[64][2];
// Counter moves
static std::unordered_map<int, Move> counter_moves;
static int pack_move(Move m) { return (m.src << 16) | m.dst; }

// History heuristic
static int history[2][BOARD_SIZE][BOARD_SIZE]; // [side][from][to]

static Move last_move;
static long long node_count;
static double deadline;
static bool timed_out;

static inline void check_time() {
    if ((node_count & 2047) == 0) {
        double now = (double)clock() / CLOCKS_PER_SEC;
        if (now >= deadline) timed_out = true;
    }
}

// Move ordering score
static int move_score(Move mv, int mover, bool wtm) {
    int sc = 0;
    if (mv.captured != EMPTY) {
        // MVV-LVA
        sc = 100000 + piece_val(mv.captured) * 10 - piece_val(mover);
        // Prince capture = absolute priority
        if (piece_type(mv.captured) == 2) sc += 900000;
        // Boost captures when approaching 50-move draw
        if (ply_since_action >= 30) sc += 50000;
        // Mild preference for capturing pieces near our prince
        int my_prince = wtm ? white_prince_sq : black_prince_sq;
        if (my_prince >= 0) {
            int dist = abs(row_of(mv.dst) - row_of(my_prince)) + abs(col_of(mv.dst) - col_of(my_prince));
            if (dist <= 1) sc += 200;
        }
    }
    // Boost baby moves when approaching draw (resets 50-move counter)
    if (piece_type(mover) == 1 && ply_since_action >= 30) sc += 30000;

    // Bonus for moves that attack the opponent's prince
    int opp_prince = wtm ? black_prince_sq : white_prince_sq;
    if (opp_prince >= 0) {
        int dr = row_of(mv.dst), dc = col_of(mv.dst);
        int pr = row_of(opp_prince), pc = col_of(opp_prince);
        int dist = abs(dr - pr) + abs(dc - pc);
        if (dist <= 2) sc += 5000;
        else if (dist <= 4) sc += 2000;
    }

    int side = wtm ? 0 : 1;
    sc += history[side][mv.src][mv.dst];
    return sc;
}

struct ScoredMove {
    int score;
    Move mv;
    bool operator>(const ScoredMove& o) const { return score > o.score; }
};

static int order_moves(Move* moves, int n, bool wtm, int ply, Move tt_move, ScoredMove* scored) {
    Move k1 = killers[std::min(ply, 63)][0];
    Move k2 = killers[std::min(ply, 63)][1];

    Move cm = NULL_MOVE;
    if (last_move.src >= 0) {
        auto it = counter_moves.find(pack_move(last_move));
        if (it != counter_moves.end()) cm = it->second;
    }

    for (int i = 0; i < n; i++) {
        Move mv = moves[i];
        int mover = board[mv.src];
        int sc = move_score(mv, mover, wtm);

        if (tt_move.src >= 0 && mv == tt_move) sc += 500000;
        if (k1.src >= 0 && mv.src == k1.src && mv.dst == k1.dst) sc += 90000;
        else if (k2.src >= 0 && mv.src == k2.src && mv.dst == k2.dst) sc += 80000;
        else if (cm.src >= 0 && mv.src == cm.src && mv.dst == cm.dst) sc += 70000;

        // Forward movement bias (mild)
        if (mv.captured == EMPTY) {
            int sr = row_of(mv.src), dr = row_of(mv.dst);
            if (wtm) sc += (sr - dr) * 5;
            else sc += (dr - sr) * 5;
        }

        scored[i] = { sc, mv };
    }
    std::sort(scored, scored + n, [](const ScoredMove& a, const ScoredMove& b) {
        return a.score > b.score;
        });
    return n;
}

// Make/undo move
static unsigned long long make_move(unsigned long long h, Move mv, bool wtm) {
    int mover = board[mv.src];
    int cap = board[mv.dst];
    h ^= Z_PIECE[mover][mv.src];
    if (cap != EMPTY) h ^= Z_PIECE[cap][mv.dst];
    h ^= Z_PIECE[mover][mv.dst];
    h ^= Z_SIDE;
    board[mv.src] = EMPTY;
    board[mv.dst] = mover;
    // Update prince cache
    if (mover == WP) white_prince_sq = mv.dst;
    else if (mover == BP) black_prince_sq = mv.dst;
    if (cap == WP) white_prince_sq = -1;
    else if (cap == BP) black_prince_sq = -1;
    return h;
}

static unsigned long long undo_move(unsigned long long h, Move mv, int mover, int cap) {
    h ^= Z_PIECE[mover][mv.dst];
    if (cap != EMPTY) h ^= Z_PIECE[cap][mv.dst];
    h ^= Z_PIECE[mover][mv.src];
    h ^= Z_SIDE;
    board[mv.src] = mover;
    board[mv.dst] = cap;
    // Restore prince cache
    if (mover == WP) white_prince_sq = mv.src;
    else if (mover == BP) black_prince_sq = mv.src;
    if (cap == WP) white_prince_sq = mv.dst;
    else if (cap == BP) black_prince_sq = mv.dst;
    return h;
}

// ═══════════════════════════════════════════════════════════════
// Quiescence search
// ═══════════════════════════════════════════════════════════════

static long long quiescence(unsigned long long h, long long alpha, long long beta,
    bool wtm, int depth) {
    if (timed_out) return 0;
    node_count++;
    check_time();
    if (timed_out) return 0;

    long long stand = evaluate(wtm);
    if (stand >= beta) return beta;

    // Delta pruning (use higher margin to not miss important captures)
    if (stand + 1200 < alpha) return alpha;
    if (stand > alpha) alpha = stand;
    if (depth >= 6) return alpha;

    Move moves[512];
    int n = gen_moves(moves, wtm);

    // Only captures
    ScoredMove scored[512];
    int nc = 0;
    for (int i = 0; i < n; i++) {
        if (moves[i].captured != EMPTY) {
            int mover = board[moves[i].src];
            scored[nc++] = { move_score(moves[i], mover, wtm), moves[i] };
        }
    }
    std::sort(scored, scored + nc, [](const ScoredMove& a, const ScoredMove& b) {
        return a.score > b.score;
        });

    for (int i = 0; i < nc; i++) {
        Move mv = scored[i].mv;
        int cap = mv.captured;

        // Is it a prince capture?
        if (piece_type(cap) == 2) return MATE_VAL - 1;

        // Skip losing captures
        int cap_val = piece_val(cap);
        int mover_val = piece_val(board[mv.src]);
        if (cap_val < mover_val - 300 && stand + cap_val + 200 < alpha)
            continue;

        int mover = board[mv.src];
        unsigned long long hh = make_move(h, mv, wtm);
        long long val = -quiescence(hh, -beta, -alpha, !wtm, depth + 1);
        undo_move(hh, mv, mover, cap);

        if (timed_out) return 0;
        if (val >= beta) return beta;
        if (val > alpha) alpha = val;
    }

    return alpha;
}

// ═══════════════════════════════════════════════════════════════
// Negamax with PVS, LMR, NMP
// ═══════════════════════════════════════════════════════════════

static long long negamax(unsigned long long h, int depth, long long alpha, long long beta,
    bool wtm, int ply, bool allow_null) {
    node_count++;
    check_time();
    if (timed_out) return 0;

    // Terminal
    int wp = find_prince(true);
    int bp = find_prince(false);
    if (wp == -1) return wtm ? (-MATE_VAL + ply) : (MATE_VAL - ply);
    if (bp == -1) return wtm ? (MATE_VAL - ply) : (-MATE_VAL + ply);

    // TT probe
    Move tt_move = NULL_MOVE;
    TTEntry* ent = tt_probe(h);
    if (ent) {
        tt_move = ent->best_move;
        if (ent->depth >= depth) {
            if (ent->flag == 0) return ent->value;
            if (ent->flag == 1 && ent->value > alpha) alpha = ent->value;
            if (ent->flag == 2 && ent->value < beta) beta = ent->value;
            if (alpha >= beta) return ent->value;
        }
    }

    // Check detection
    int my_prince = find_prince(wtm);
    bool in_check = (my_prince != -1 && attacked_by(my_prince, !wtm));

    // Check extension: only in opening (many pieces) to avoid time waste in endgame
    if (in_check && depth > 0) {
        int pcnt = 0;
        for (int sq = 0; sq < BOARD_SIZE; sq++) if (board[sq] != EMPTY) pcnt++;
        if (pcnt > 30) depth += 1;
    }

    if (depth <= 0) {
        if (in_check) depth = 1;
        else return quiescence(h, alpha, beta, wtm, 0);
    }

    // Internal Iterative Deepening: find a good move to search first
    if (depth >= 5 && tt_move.src < 0 && !in_check) {
        negamax(h, depth - 3, alpha, beta, wtm, ply, false);
        if (timed_out) return 0;
        TTEntry* ent2 = tt_probe(h);
        if (ent2) tt_move = ent2->best_move;
    }

    // Null Move Pruning
    if (allow_null && depth >= 3 && ply > 0 && !in_check) {
        int R = 3;
        unsigned long long h_null = h ^ Z_SIDE;
        long long null_val = -negamax(h_null, depth - R, -beta, -beta + 1, !wtm, ply + 1, false);
        if (timed_out) return 0;
        if (null_val >= beta) return beta;
    }

    Move moves[512];
    int n = gen_moves(moves, wtm);
    if (n == 0) return -50000;

    ScoredMove scored[512];
    order_moves(moves, n, wtm, ply, tt_move, scored);

    // Futility pruning
    bool futility_ok = false;
    if (depth <= 2 && !in_check) {
        long long static_eval = evaluate(wtm);
        long long futility_margin = 300 * depth;
        if (static_eval + futility_margin < alpha) futility_ok = true;
    }

    long long best = -INF_VAL;
    long long orig_alpha = alpha;
    Move best_mv = scored[0].mv;
    int moves_searched = 0;
    Move prev_last = last_move;

    for (int i = 0; i < n; i++) {
        Move mv = scored[i].mv;
        int cap = mv.captured;

        // Prince capture
        if (piece_type(cap) == 2) return MATE_VAL - ply;

        // Futility pruning: skip quiet moves
        if (futility_ok && cap == EMPTY && moves_searched > 0) continue;

        int mover = board[mv.src];
        last_move = mv;
        unsigned long long hh = make_move(h, mv, wtm);

        long long val;
        if (moves_searched == 0) {
            val = -negamax(hh, depth - 1, -beta, -alpha, !wtm, ply + 1, true);
        }
        else {
            // LMR
            int reduction = 0;
            if (!in_check && depth >= 3 && moves_searched >= 4 && cap == EMPTY) {
                bool is_killer = false;
                Move k1 = killers[std::min(ply, 63)][0];
                Move k2 = killers[std::min(ply, 63)][1];
                if ((k1.src >= 0 && mv.src == k1.src && mv.dst == k1.dst) ||
                    (k2.src >= 0 && mv.src == k2.src && mv.dst == k2.dst))
                    is_killer = true;
                if (!is_killer) {
                    reduction = 1;
                    if (moves_searched >= 8) reduction = 2;
                }
            }

            // Null-window search
            val = -negamax(hh, depth - 1 - reduction, -alpha - 1, -alpha, !wtm, ply + 1, true);
            if (!timed_out && val > alpha && (reduction > 0 || val < beta)) {
                val = -negamax(hh, depth - 1, -beta, -alpha, !wtm, ply + 1, true);
            }
        }
        moves_searched++;

        undo_move(hh, mv, mover, cap);
        last_move = prev_last;

        if (timed_out) return 0;

        if (val > best) {
            best = val;
            best_mv = mv;
        }
        if (val > alpha) {
            alpha = val;
            int side = wtm ? 0 : 1;
            if (cap == EMPTY)
                history[side][mv.src][mv.dst] += depth * depth;
        }
        if (alpha >= beta) {
            if (cap == EMPTY) {
                int kp = std::min(ply, 63);
                if (!(killers[kp][0] == mv)) {
                    killers[kp][1] = killers[kp][0];
                    killers[kp][0] = mv;
                }
                if (prev_last.src >= 0) {
                    counter_moves[pack_move(prev_last)] = mv;
                }
            }
            break;
        }
    }

    // TT store
    int flag = 0;
    if (best <= orig_alpha) flag = 2;
    else if (best >= beta) flag = 1;
    tt_store(h, depth, best, flag, best_mv);

    return best;
}

// ═══════════════════════════════════════════════════════════════
// Time management
// ═══════════════════════════════════════════════════════════════

static int moves_made = 0;

static double choose_time_budget(double t_me_val, double t_opp_val) {
    int pieces = 0;
    for (int i = 0; i < BOARD_SIZE; i++) if (board[i] != EMPTY) pieces++;

    if (t_me_val <= 0.1) return 0.001;
    if (t_me_val < 1.0) return std::max(0.01, t_me_val * 0.10);
    if (t_me_val < 5.0) return std::max(0.05, t_me_val * 0.05);
    if (t_me_val < 15.0) return std::min(0.8, t_me_val * 0.04);

    // Safety: guarantee time for at least 100 more moves
    double safe_per_move = t_me_val / 100.0;

    // Phase-based ideal budget
    int est_remaining;
    if (pieces > 20) est_remaining = std::max(50, pieces * 2);
    else if (pieces > 12) est_remaining = std::max(40, (int)(pieces * 2));
    else est_remaining = std::max(30, pieces * 2);

    double base = t_me_val / est_remaining;

    // Phase adjustments
    if (pieces <= 12) base *= 1.3;
    else if (pieces <= 20) base *= 1.5;
    else if (pieces <= 32) base *= (white_to_move_global ? 1.2 : 1.4);
    else {
        base *= white_to_move_global ? 0.8 : 1.2;
    }

    // Time pressure
    if (t_me_val < t_opp_val * 0.5) base *= 0.5;
    else if (t_me_val < t_opp_val * 0.7) base *= 0.7;

    // Take the minimum of ideal budget and safety budget
    double budget = std::min(base, safe_per_move);

    // After move 30 as white, conserve time for potential long games
    if (white_to_move_global && moves_made > 30 && pieces > 16) {
        budget = std::min(budget, t_me_val / 200.0);
    }

    return std::min(budget, 4.0);
}

// ═══════════════════════════════════════════════════════════════
// Calibration + Playdata
// ═══════════════════════════════════════════════════════════════

// Position key for repetition detection
static std::string board_to_key(bool wtm) {
    std::string key;
    key.reserve(BOARD_SIZE + 1);
    for (int i = 0; i < BOARD_SIZE; i++)
        key += piece_to_char(board[i]);
    key += wtm ? 'W' : 'B';
    return key;
}

static std::unordered_map<std::string, int> position_counts;

static void load_playdata() {
    position_counts.clear();
    FILE* f = fopen("playdata.txt", "r");
    if (!f) return;
    char buf[65536];
    std::string content;
    while (fgets(buf, sizeof(buf), f))
        content += buf;
    fclose(f);

    // Simple JSON parsing for {"positions": {"key": count, ...}, "moves_made": N}
    size_t pos_start = content.find("\"positions\"");
    if (pos_start == std::string::npos) return;
    size_t brace = content.find('{', pos_start + 11);
    if (brace == std::string::npos) return;
    size_t end_brace = content.find('}', brace);
    if (end_brace == std::string::npos) return;

    std::string inner = content.substr(brace + 1, end_brace - brace - 1);
    // Parse "key": value pairs
    size_t p = 0;
    while (p < inner.size()) {
        size_t q1 = inner.find('"', p);
        if (q1 == std::string::npos) break;
        size_t q2 = inner.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        std::string key = inner.substr(q1 + 1, q2 - q1 - 1);
        size_t colon = inner.find(':', q2);
        if (colon == std::string::npos) break;
        int val = atoi(inner.c_str() + colon + 1);
        position_counts[key] = val;
        p = inner.find(',', colon);
        if (p == std::string::npos) break;
        p++;
    }

    // Parse moves_made
    size_t mm = content.find("\"moves_made\"");
    if (mm != std::string::npos) {
        size_t colon = content.find(':', mm);
        if (colon != std::string::npos)
            moves_made = atoi(content.c_str() + colon + 1);
    }

    // Parse ply_since_action
    size_t psa = content.find("\"ply_since_action\"");
    if (psa != std::string::npos) {
        size_t colon = content.find(':', psa);
        if (colon != std::string::npos)
            ply_since_action = atoi(content.c_str() + colon + 1);
    }
}

static void save_playdata() {
    FILE* f = fopen("playdata.txt", "w");
    if (!f) return;
    fprintf(f, "{\"positions\": {");
    bool first = true;
    for (auto& [key, val] : position_counts) {
        if (!first) fprintf(f, ", ");
        fprintf(f, "\"%s\": %d", key.c_str(), val);
        first = false;
    }
    fprintf(f, "}, \"moves_made\": %d, \"ply_since_action\": %d}", moves_made, ply_since_action);
    fclose(f);
}

// ═══════════════════════════════════════════════════════════════
// Root search
// ═══════════════════════════════════════════════════════════════

static Move pick_best_move(bool wtm, double t_me_val, double t_opp_val) {
    Move moves[512];
    int n = gen_moves(moves, wtm);
    if (n == 0) return NULL_MOVE;

    // Instant prince capture
    for (int i = 0; i < n; i++) {
        if (piece_type(moves[i].captured) == 2) return moves[i];
    }
    if (n == 1) return moves[0];

    // Decay history
    for (int s = 0; s < 2; s++)
        for (int i = 0; i < BOARD_SIZE; i++)
            for (int j = 0; j < BOARD_SIZE; j++)
                history[s][i][j] /= 4;

    double budget = choose_time_budget(t_me_val, t_opp_val);
    double start = (double)clock() / CLOCKS_PER_SEC;
    double safety = 0.20;
    deadline = start + std::max(0.002, std::min(budget, std::max(0.002, t_me_val - safety)));

    unsigned long long h0 = compute_hash();
    if (wtm) h0 ^= Z_SIDE; // make sure side is in hash

    int pieces_now = 0;
    for (int i = 0; i < BOARD_SIZE; i++) if (board[i] != EMPTY) pieces_now++;
    int pre_chase_dist = (pieces_now <= 10) ? min_dist_to_enemy_prince(wtm) : 0;

    // Repetition penalties
    std::unordered_map<int, long long> rep_penalties;
    for (int i = 0; i < n; i++) {
        Move mv = moves[i];
        int mover = board[mv.src];
        board[mv.src] = EMPTY;
        board[mv.dst] = mover;
        std::string result_key = board_to_key(!wtm);
        board[mv.src] = mover;
        board[mv.dst] = mv.captured;

        int cnt = 0;
        auto it = position_counts.find(result_key);
        if (it != position_counts.end()) cnt = it->second;

        if (cnt >= 2) rep_penalties[pack_move(mv)] = -MATE_VAL;
        else if (cnt >= 1) rep_penalties[pack_move(mv)] = -5000;
    }

    Move best_move = moves[0];
    long long best_val = -INF_VAL;
    long long prev_val = 0;
    timed_out = false;

    tt_age++;

    int completed_depth = 0;
    for (int depth = 1; depth <= 20; depth++) {
        double now = (double)clock() / CLOCKS_PER_SEC;
        if (now >= deadline) break;

        node_count = 0;

        // Aspiration windows
        long long asp_alpha, asp_beta;
        if (depth >= 4 && abs(prev_val) < MATE_VAL / 2) {
            asp_alpha = prev_val - 50;
            asp_beta = prev_val + 50;
        }
        else {
            asp_alpha = -INF_VAL;
            asp_beta = INF_VAL;
        }

        // Order moves
        ScoredMove scored[512];
        Move tt_mv = NULL_MOVE;
        TTEntry* ent = tt_probe(h0);
        if (ent) tt_mv = ent->best_move;
        order_moves(moves, n, wtm, 0, tt_mv, scored);

        // Put best from previous iteration first
        for (int i = 0; i < n; i++) {
            if (scored[i].mv == best_move && i > 0) {
                std::swap(scored[0], scored[i]);
                break;
            }
        }

        long long alpha = asp_alpha, beta = asp_beta;

        for (int asp_try = 0; asp_try < 3; asp_try++) {
            long long local_best_val = -INF_VAL;
            Move local_best = scored[0].mv;
            long long alpha_curr = alpha;
            int ms = 0;

            for (int i = 0; i < n; i++) {
                Move mv = scored[i].mv;
                double now2 = (double)clock() / CLOCKS_PER_SEC;
                if (now2 >= deadline) { timed_out = true; break; }

                if (piece_type(mv.captured) == 2) {
                    local_best = mv;
                    local_best_val = MATE_VAL;
                    break;
                }

                int cap = mv.captured;
                int mover = board[mv.src];
                last_move = mv;
                unsigned long long hh = make_move(h0, mv, wtm);

                long long val;
                if (ms == 0) {
                    val = -negamax(hh, depth - 1, -beta, -alpha_curr, !wtm, 1, true);
                }
                else {
                    val = -negamax(hh, depth - 1, -alpha_curr - 1, -alpha_curr, !wtm, 1, true);
                    if (!timed_out && val > alpha_curr && val < beta)
                        val = -negamax(hh, depth - 1, -beta, -alpha_curr, !wtm, 1, true);
                }
                ms++;

                undo_move(hh, mv, mover, cap);

                if (timed_out) break;

                // Apply repetition penalty
                auto rp = rep_penalties.find(pack_move(mv));
                if (rp != rep_penalties.end()) val += rp->second;

                // Endgame prince chase bonus (root only, no penalty)
                if (pieces_now <= 10 && pre_chase_dist > 0) {
                    int after_dist = min_dist_to_enemy_prince(wtm);
                    int delta = pre_chase_dist - after_dist;
                    if (delta > 0) val += (long long)delta * 100;
                }

                if (val > local_best_val) {
                    local_best_val = val;
                    local_best = mv;
                }
                if (val > alpha_curr) alpha_curr = val;
            }

            if (timed_out) break;

            if (local_best_val <= alpha) { alpha = -INF_VAL; continue; }
            if (local_best_val >= beta) { beta = INF_VAL; continue; }

            best_move = local_best;
            best_val = local_best_val;
            prev_val = local_best_val;
            break;
        }

        if (timed_out) break;
        completed_depth = depth;
    }

    return best_move;
}

// ═══════════════════════════════════════════════════════════════
// I/O
// ═══════════════════════════════════════════════════════════════

static void parse_input() {
    FILE* f = fopen("input.txt", "r");
    if (!f) { fprintf(stderr, "Cannot open input.txt\n"); exit(1); }

    char color[16];
    if (fscanf(f, "%s", color) != 1) { fclose(f); exit(1); }
    white_to_move_global = (strcmp(color, "WHITE") == 0);

    if (fscanf(f, "%lf %lf", &t_me, &t_opp) != 2) { fclose(f); exit(1); }

    for (int r = 0; r < BOARD_N; r++) {
        char row[16];
        if (fscanf(f, "%s", row) != 1) { fclose(f); exit(1); }
        for (int c = 0; c < BOARD_N; c++) {
            board[idx(r, c)] = char_to_piece(row[c]);
        }
    }
    fclose(f);
}

static void write_output(Move mv) {
    int sr = row_of(mv.src), sc = col_of(mv.src);
    int dr = row_of(mv.dst), dc = col_of(mv.dst);
    // Convert: row 0 = row 12 in output (top), row 11 = row 1 (bottom)
    int src_row = BOARD_N - sr;
    int dst_row = BOARD_N - dr;

    FILE* f = fopen("output.txt", "w");
    fprintf(f, "%c%d %c%d\n", COLS[sc], src_row, COLS[dc], dst_row);
    fclose(f);
}

// ═══════════════════════════════════════════════════════════════
// Main
// ═══════════════════════════════════════════════════════════════

int main() {
    init_zobrist();
    init_eval_tables();
    memset(killers, -1, sizeof(killers));
    memset(history, 0, sizeof(history));
    memset(TT, 0, sizeof(TT));
    last_move = NULL_MOVE;

    load_playdata();
    parse_input();
    init_piece_val();
    rebuild_piece_list();

    // Record current position
    std::string cur_key = board_to_key(white_to_move_global);
    position_counts[cur_key]++;
    moves_made++;

    Move best = pick_best_move(white_to_move_global, t_me, t_opp);

    if (best.src < 0) {
        // No moves — output something
        Move moves[512];
        int n = gen_moves(moves, white_to_move_global);
        if (n > 0) best = moves[0];
        else {
            // Truly no moves, output dummy
            best = { 0, 1, EMPTY };
        }
    }

    // Record resulting position
    int mover = board[best.src];
    // Update 50-move counter: reset on capture or baby move
    bool is_action = (best.captured != EMPTY) || (piece_type(mover) == 1); // capture or baby
    if (is_action) {
        ply_since_action = 0;
    } else {
        ply_since_action++; // our ply only; opponent's ply is unknown
    }

    board[best.src] = EMPTY;
    board[best.dst] = mover;
    std::string result_key = board_to_key(!white_to_move_global);
    position_counts[result_key]++;
    board[best.src] = mover;
    board[best.dst] = best.captured;

    write_output(best);
    save_playdata();

    return 0;
}