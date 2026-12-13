#pragma once

// Chess rules and a small computer opponent for the Games applet.
// Plain C++ with no hardware or drawing dependencies.
// Squares are 0..63, a1 = 0, h1 = 7, a8 = 56. Pieces: + white, - black; 1 pawn, 2 knight, 3 bishop, 4 rook, 5 queen, 6 king

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <new>

namespace NicheGraphics::InkHUD::Games::Chess
{
enum Piece : int8_t { EMPTY = 0, PAWN = 1, KNIGHT = 2, BISHOP = 3, ROOK = 4, QUEEN = 5, KING = 6 };
enum Castle : uint8_t { WK = 1, WQ = 2, BK = 4, BQ = 8 };

constexpr int MAX_MOVES = 192; // More than any real position has (the record is 218, in a composed puzzle)

struct Move {
    uint8_t from = 0, to = 0;
    int8_t promo = 0; // Piece type a pawn becomes (always a queen from the board UI)
    bool operator==(const Move &o) const { return from == o.from && to == o.to && promo == o.promo; }
};

struct Position {
    int8_t sq[64] = {};
    int8_t side = 1;     // 1 white to move, -1 black
    uint8_t castle = 0;  // Castle bits still allowed
    int8_t ep = -1;      // En passant target square, or -1
    uint8_t quiet = 0;   // Half-moves since a capture or pawn move (fifty-move rule)
    uint16_t ply = 0;

    void reset()
    {
        static const int8_t back[8] = {ROOK, KNIGHT, BISHOP, QUEEN, KING, BISHOP, KNIGHT, ROOK};
        memset(sq, 0, sizeof(sq));
        for (uint8_t f = 0; f < 8; f++) {
            sq[f] = back[f];
            sq[8 + f] = PAWN;
            sq[48 + f] = -PAWN;
            sq[56 + f] = -back[f];
        }
        side = 1;
        castle = WK | WQ | BK | BQ;
        ep = -1;
        quiet = 0;
        ply = 0;
    }
};

inline int fileOf(int s)
{
    return s & 7;
}
inline int rankOf(int s)
{
    return s >> 3;
}

// Is square s attacked by side `by`?
inline bool attacked(const Position &p, int s, int8_t by)
{
    const int f = fileOf(s), r = rankOf(s);
    // Pawns
    const int pr = r - by; // A pawn of `by` attacks from one rank behind (from its point of view)
    if (pr >= 0 && pr < 8) {
        if (f > 0 && p.sq[pr * 8 + f - 1] == by * PAWN)
            return true;
        if (f < 7 && p.sq[pr * 8 + f + 1] == by * PAWN)
            return true;
    }
    static const int kn[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
    for (auto &d : kn) {
        const int x = f + d[0], y = r + d[1];
        if (x >= 0 && x < 8 && y >= 0 && y < 8 && p.sq[y * 8 + x] == by * KNIGHT)
            return true;
    }
    for (int dx = -1; dx <= 1; dx++)
        for (int dy = -1; dy <= 1; dy++) {
            if (!dx && !dy)
                continue;
            const bool diag = dx && dy;
            for (int x = f + dx, y = r + dy, n = 1; x >= 0 && x < 8 && y >= 0 && y < 8; x += dx, y += dy, n++) {
                const int8_t q = p.sq[y * 8 + x];
                if (!q)
                    continue;
                if (q * by > 0) {
                    const int t = q * by;
                    if (t == QUEEN || (diag && t == BISHOP) || (!diag && t == ROOK) || (n == 1 && t == KING))
                        return true;
                }
                break;
            }
        }
    return false;
}

inline int kingSquare(const Position &p, int8_t side)
{
    for (int s = 0; s < 64; s++)
        if (p.sq[s] == side * KING)
            return s;
    return -1;
}

inline bool inCheck(const Position &p, int8_t side)
{
    const int k = kingSquare(p, side);
    return k >= 0 && attacked(p, k, -side);
}

// Apply a move (assumed pseudo-legal for p.side)
inline void make(Position &p, const Move &m)
{
    const int8_t pc = p.sq[m.from], t = pc * p.side, cap = p.sq[m.to];
    p.sq[m.to] = pc;
    p.sq[m.from] = EMPTY;
    p.quiet = (t == PAWN || cap) ? 0 : p.quiet + 1;
    if (t == PAWN && m.to == p.ep) // En passant: the captured pawn sits behind the target
        p.sq[m.to - 8 * p.side] = EMPTY;
    p.ep = -1;
    if (t == PAWN && abs(m.to - m.from) == 16)
        p.ep = (m.to + m.from) / 2;
    if (t == PAWN && (rankOf(m.to) == 0 || rankOf(m.to) == 7))
        p.sq[m.to] = p.side * (m.promo ? m.promo : (int8_t)QUEEN);
    if (t == KING && abs(m.to - m.from) == 2) { // Castling: move the rook too
        const int rookFrom = m.to > m.from ? m.from + 3 : m.from - 4, rookTo = (m.from + m.to) / 2;
        p.sq[rookTo] = p.sq[rookFrom];
        p.sq[rookFrom] = EMPTY;
    }
    // Castling rights go when the king or a rook moves, or a rook is captured
    auto clear = [&](int s) {
        if (s == 4)
            p.castle &= ~(WK | WQ);
        if (s == 60)
            p.castle &= ~(BK | BQ);
        if (s == 0)
            p.castle &= ~WQ;
        if (s == 7)
            p.castle &= ~WK;
        if (s == 56)
            p.castle &= ~BQ;
        if (s == 63)
            p.castle &= ~BK;
    };
    clear(m.from);
    clear(m.to);
    p.side = -p.side;
    p.ply++;
}

// All legal moves for the side to move, into `out` (room for MAX_MOVES). Returns the count
inline int generate(const Position &p, Move *out)
{
    Move *tmp = out;
    int n = 0;
    const int8_t me = p.side;
    auto add = [&](int from, int to) {
        const int t = p.sq[from] * me;
        if (n > MAX_MOVES - 4)
            return;
        if (t == PAWN && (rankOf(to) == 0 || rankOf(to) == 7)) {
            for (int8_t pr : {QUEEN, ROOK, BISHOP, KNIGHT})
                tmp[n++] = Move{(uint8_t)from, (uint8_t)to, pr};
        } else
            tmp[n++] = Move{(uint8_t)from, (uint8_t)to, 0};
    };
    for (int s = 0; s < 64; s++) {
        const int8_t pc = p.sq[s];
        if (pc * me <= 0)
            continue;
        const int t = pc * me, f = fileOf(s), r = rankOf(s);
        if (t == PAWN) {
            const int fwd = s + 8 * me;
            if (fwd >= 0 && fwd < 64 && !p.sq[fwd]) {
                add(s, fwd);
                const int start = me > 0 ? 1 : 6;
                if (r == start && !p.sq[fwd + 8 * me])
                    add(s, fwd + 8 * me);
            }
            for (int dx : {-1, 1}) {
                const int x = f + dx, y = r + me;
                if (x < 0 || x > 7 || y < 0 || y > 7)
                    continue;
                const int to = y * 8 + x;
                if (p.sq[to] * me < 0 || to == p.ep)
                    add(s, to);
            }
        } else if (t == KNIGHT || t == KING) {
            static const int kn[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
            static const int kg[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
            const int(*d)[2] = t == KNIGHT ? kn : kg;
            for (int i = 0; i < 8; i++) {
                const int x = f + d[i][0], y = r + d[i][1];
                if (x >= 0 && x < 8 && y >= 0 && y < 8 && p.sq[y * 8 + x] * me <= 0)
                    add(s, y * 8 + x);
            }
            if (t == KING && !attacked(p, s, -me)) {
                const uint8_t kSide = me > 0 ? WK : BK, qSide = me > 0 ? WQ : BQ;
                if ((p.castle & kSide) && !p.sq[s + 1] && !p.sq[s + 2] && p.sq[s + 3] == me * ROOK &&
                    !attacked(p, s + 1, -me) && !attacked(p, s + 2, -me))
                    add(s, s + 2);
                if ((p.castle & qSide) && !p.sq[s - 1] && !p.sq[s - 2] && !p.sq[s - 3] && p.sq[s - 4] == me * ROOK &&
                    !attacked(p, s - 1, -me) && !attacked(p, s - 2, -me))
                    add(s, s - 2);
            }
        } else {
            for (int dx = -1; dx <= 1; dx++)
                for (int dy = -1; dy <= 1; dy++) {
                    if ((!dx && !dy) || (t == BISHOP && !(dx && dy)) || (t == ROOK && dx && dy))
                        continue;
                    for (int x = f + dx, y = r + dy; x >= 0 && x < 8 && y >= 0 && y < 8; x += dx, y += dy) {
                        const int8_t q = p.sq[y * 8 + x];
                        if (q * me > 0)
                            break;
                        add(s, y * 8 + x);
                        if (q)
                            break;
                    }
                }
        }
    }
    // Keep the moves that don't leave our own king in check
    int legal = 0;
    for (int i = 0; i < n; i++) {
        Position q = p;
        make(q, tmp[i]);
        if (!inCheck(q, me))
            out[legal++] = tmp[i];
    }
    return legal;
}

inline bool isLegal(const Position &p, const Move &m)
{
    Move moves[MAX_MOVES];
    const int n = generate(p, moves);
    for (int i = 0; i < n; i++)
        if (moves[i] == m)
            return true;
    return false;
}

enum Result : uint8_t { PLAYING, WHITE_MATES, BLACK_MATES, STALEMATE, DRAW_MATERIAL, DRAW_FIFTY };

inline Result result(const Position &p)
{
    Move moves[MAX_MOVES];
    if (!generate(p, moves))
        return inCheck(p, p.side) ? (p.side > 0 ? BLACK_MATES : WHITE_MATES) : STALEMATE;
    if (p.quiet >= 100)
        return DRAW_FIFTY;
    // Bare kings, or a lone knight or bishop
    int minor = 0;
    for (int s = 0; s < 64; s++) {
        const int t = abs(p.sq[s]);
        if (t == PAWN || t == ROOK || t == QUEEN)
            return PLAYING;
        if (t == KNIGHT || t == BISHOP)
            minor++;
    }
    return minor <= 1 ? DRAW_MATERIAL : PLAYING;
}

// ------------------------------------------------------------------ Computer opponent

constexpr int VALUE[7] = {0, 100, 320, 330, 500, 900, 0};

// Material, plus small bonuses: pieces toward the center, pawns advancing
inline int evaluate(const Position &p)
{
    int score = 0;
    for (int s = 0; s < 64; s++) {
        const int8_t pc = p.sq[s];
        if (!pc)
            continue;
        const int t = abs(pc), side = pc > 0 ? 1 : -1, f = fileOf(s), r = rankOf(s);
        const int center = 6 - (abs(2 * f - 7) + abs(2 * r - 7)) / 2; // 0 at the corners, 6 in the middle
        int v = VALUE[t];
        if (t == KNIGHT || t == BISHOP)
            v += center * 4;
        else if (t == PAWN)
            v += (side > 0 ? r - 1 : 6 - r) * 6 + (f >= 2 && f <= 5 ? center * 2 : 0);
        else if (t == QUEEN)
            v += center;
        else if (t == KING && p.ply < 60)
            v -= center * 5; // Early on, the king is safer at the edge
        score += side * v;
    }
    return score * p.side; // From the point of view of the side to move
}

// Move lists for each ply of a search, from the heap (the main task's stack is small)
constexpr int MAX_PLY = 16;
struct Search {
    uint32_t nodes = 0;
    uint32_t budget = 0;
    bool stopped = false;
    Move (*buf)[MAX_MOVES] = nullptr;
    int16_t key[MAX_MOVES];
};

inline int quiesce(const Position &p, int alpha, int beta, Search &s, int depth, int ply)
{
    if (++s.nodes > s.budget)
        s.stopped = true;
    const int stand = evaluate(p);
    if (stand >= beta || depth <= 0 || s.stopped || ply >= MAX_PLY)
        return stand;
    if (stand > alpha)
        alpha = stand;
    Move *moves = s.buf[ply];
    const int n = generate(p, moves);
    for (int i = 0; i < n; i++) {
        if (!p.sq[moves[i].to])
            continue; // Captures only
        Position q = p;
        make(q, moves[i]);
        const int v = -quiesce(q, -beta, -alpha, s, depth - 1, ply + 1);
        if (v >= beta)
            return v;
        if (v > alpha)
            alpha = v;
    }
    return alpha;
}

inline void order(const Position &p, Move *moves, int n, int16_t *key)
{
    // Captures first, the most valuable victim by the cheapest attacker
    for (int i = 0; i < n; i++) {
        const int victim = abs(p.sq[moves[i].to]), attacker = abs(p.sq[moves[i].from]);
        key[i] = victim ? victim * 10 - attacker + 100 : (moves[i].promo ? 90 : 0);
    }
    for (int i = 1; i < n; i++) {
        const Move m = moves[i];
        const int16_t k = key[i];
        int j = i - 1;
        while (j >= 0 && key[j] < k) {
            moves[j + 1] = moves[j];
            key[j + 1] = key[j];
            j--;
        }
        moves[j + 1] = m;
        key[j + 1] = k;
    }
}

inline int negamax(const Position &p, int depth, int alpha, int beta, Search &s, int ply)
{
    if (depth <= 0 || ply >= MAX_PLY)
        return quiesce(p, alpha, beta, s, 4, ply);
    if (++s.nodes > s.budget)
        s.stopped = true;
    Move *moves = s.buf[ply];
    const int n = generate(p, moves);
    if (!n)
        return inCheck(p, p.side) ? -30000 + p.ply : 0;
    if (p.quiet >= 100)
        return 0;
    order(p, moves, n, s.key);
    int best = -32000;
    for (int i = 0; i < n && !s.stopped; i++) {
        Position q = p;
        make(q, moves[i]);
        const int v = -negamax(q, depth - 1, -beta, -alpha, s, ply + 1);
        if (v > best)
            best = v;
        if (v > alpha)
            alpha = v;
        if (alpha >= beta)
            break;
    }
    return best;
}

// Pick a move for the side to move. Deeper searches for harder levels; `budget` caps the work.
// `noise` (0..) adds a little randomness so games differ. Returns false if there is no legal move
template <typename RngT> inline bool think(const Position &p, int depth, uint32_t budget, int noise, RngT &rng, Move &best)
{
    Search s;
    s.buf = new (std::nothrow) Move[MAX_PLY + 1][MAX_MOVES];
    if (!s.buf)
        return false;
    Move *moves = s.buf[MAX_PLY]; // The root list has its own row
    const int n = generate(p, moves);
    if (!n) {
        delete[] s.buf;
        return false;
    }
    order(p, moves, n, s.key);
    best = moves[0];
    for (int d = 1; d <= depth; d++) { // Iterative deepening: keep the last fully searched answer
        s.nodes = 0;
        s.stopped = false;
        s.budget = budget;
        int bestScore = -32001;
        Move bestHere = moves[0];
        for (int i = 0; i < n && !s.stopped; i++) {
            Position q = p;
            make(q, moves[i]);
            int v = -negamax(q, d - 1, -32000, 32000, s, 1);
            if (noise)
                v += (int)rng.below(noise * 2 + 1) - noise;
            if (v > bestScore) {
                bestScore = v;
                bestHere = moves[i];
            }
        }
        if (s.stopped && d > 1)
            break;
        best = bestHere;
    }
    delete[] s.buf;
    return true;
}

// Count leaf positions (move generator check)
inline uint64_t perft(const Position &p, int depth)
{
    Move moves[MAX_MOVES];
    const int n = generate(p, moves);
    if (depth == 1)
        return n;
    uint64_t total = 0;
    for (int i = 0; i < n; i++) {
        Position q = p;
        make(q, moves[i]);
        total += perft(q, depth - 1);
    }
    return total;
}

} // namespace NicheGraphics::InkHUD::Games::Chess
