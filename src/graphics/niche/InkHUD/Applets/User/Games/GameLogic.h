#pragma once

// Game rules for the Games applet: Minesweeper, the five-letter word game and Battleship (chess: Chess.h).
// Plain C++ with no hardware or drawing dependencies, so it can be checked on its own.

#include <cstdint>
#include <cstring>

namespace NicheGraphics::InkHUD::Games
{

// Small, fast random numbers (xorshift32). Seeded from the hardware RNG by the applet
struct Rng {
    uint32_t s = 2463534242u;
    void seed(uint32_t v) { s = v ? v : 2463534242u; }
    uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    uint32_t below(uint32_t n) { return n ? next() % n : 0; }
};

// ------------------------------------------------------------------ Minesweeper

namespace Mines
{
constexpr uint8_t MAX_CELLS = 160;
enum : uint8_t { MINE = 1, OPEN = 2, FLAG = 4 };

struct Board {
    uint8_t cols = 0, rows = 0, mines = 0;
    bool placed = false; // Mines go down on the first dig, never under it
    bool lost = false;
    bool won = false;
    int16_t boom = -1; // The mine that was dug
    uint8_t cell[MAX_CELLS] = {};

    uint16_t count() const { return cols * rows; }

    void reset(uint8_t c, uint8_t r, uint8_t m)
    {
        cols = c;
        rows = r;
        mines = m;
        placed = lost = won = false;
        boom = -1;
        memset(cell, 0, sizeof(cell));
    }

    template <typename F> void forNeighbors(uint16_t i, F f) const
    {
        const int cx = i % cols, cy = i / cols;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                const int x = cx + dx, y = cy + dy;
                if ((dx || dy) && x >= 0 && y >= 0 && x < cols && y < rows)
                    f((uint16_t)(y * cols + x));
            }
    }

    uint8_t around(uint16_t i) const
    {
        uint8_t n = 0;
        forNeighbors(i, [&](uint16_t j) { n += (cell[j] & MINE) ? 1 : 0; });
        return n;
    }

    uint8_t flagsAround(uint16_t i) const
    {
        uint8_t n = 0;
        forNeighbors(i, [&](uint16_t j) { n += (cell[j] & FLAG) ? 1 : 0; });
        return n;
    }

    uint8_t flagCount() const
    {
        uint8_t n = 0;
        for (uint16_t i = 0; i < count(); i++)
            n += (cell[i] & FLAG) ? 1 : 0;
        return n;
    }

    void place(uint16_t safe, Rng &rng)
    {
        uint8_t put = 0;
        while (put < mines) {
            const uint16_t i = rng.below(count());
            const int dx = (int)(i % cols) - (int)(safe % cols), dy = (int)(i / cols) - (int)(safe / cols);
            if ((cell[i] & MINE) || (dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1))
                continue; // Keep the first dig and its neighbors clear, so the game opens up
            cell[i] |= MINE;
            put++;
        }
        placed = true;
    }

    // Open a cell; zeros spread to their neighbors. Returns false if it was a mine
    bool dig(uint16_t i, Rng &rng)
    {
        if (lost || won || i >= count() || (cell[i] & (OPEN | FLAG)))
            return true;
        if (!placed)
            place(i, rng);
        if (cell[i] & MINE) {
            lost = true;
            boom = i;
            return false;
        }
        uint16_t stack[MAX_CELLS];
        uint16_t top = 0;
        stack[top++] = i;
        cell[i] |= OPEN;
        while (top) {
            const uint16_t c = stack[--top];
            if (around(c))
                continue;
            forNeighbors(c, [&](uint16_t j) {
                if (!(cell[j] & (OPEN | FLAG | MINE))) {
                    cell[j] |= OPEN;
                    stack[top++] = j;
                }
            });
        }
        checkWin();
        return true;
    }

    // Tap an open number whose flags are all placed: open the rest of its neighbors
    bool chord(uint16_t i, Rng &rng)
    {
        if (!(cell[i] & OPEN) || flagsAround(i) != around(i))
            return true;
        bool ok = true;
        forNeighbors(i, [&](uint16_t j) {
            if (ok && !(cell[j] & (OPEN | FLAG)))
                ok = dig(j, rng);
        });
        return ok;
    }

    void toggleFlag(uint16_t i)
    {
        if (!lost && !won && i < count() && !(cell[i] & OPEN))
            cell[i] ^= FLAG;
    }

    void checkWin()
    {
        for (uint16_t i = 0; i < count(); i++)
            if (!(cell[i] & MINE) && !(cell[i] & OPEN))
                return;
        won = true;
    }
};
} // namespace Mines

// ------------------------------------------------------------------ Battleship

namespace Battle
{
constexpr uint8_t N = 10;   // 10 x 10 waters
constexpr uint8_t SHIPS = 5;
constexpr uint8_t LENGTH[SHIPS] = {5, 4, 3, 3, 2};
inline const char *shipName(uint8_t id)
{
    static const char *const names[SHIPS] = {"Carrier", "Battleship", "Cruiser", "Submarine", "Destroyer"};
    return id < SHIPS ? names[id] : "ship";
}

// Where each ship lies: bow square and direction (0 across, 1 down)
struct Placement {
    uint8_t x = 0, y = 0, down = 0;
};

struct Fleet {
    Placement ship[SHIPS];
    uint8_t cell[N * N] = {}; // 0 = water, 1..5 = ship id + 1
    uint8_t hits[N * N] = {}; // Squares the other side has fired at
    uint64_t salt = 0;        // Keeps the fingerprint from giving the layout away

    bool fits(uint8_t id, const Placement &p) const
    {
        for (uint8_t i = 0; i < LENGTH[id]; i++) {
            const uint8_t x = p.x + (p.down ? 0 : i), y = p.y + (p.down ? i : 0);
            if (x >= N || y >= N || cell[y * N + x])
                return false;
        }
        return true;
    }

    void put(uint8_t id, const Placement &p)
    {
        ship[id] = p;
        for (uint8_t i = 0; i < LENGTH[id]; i++)
            cell[(p.y + (p.down ? i : 0)) * N + p.x + (p.down ? 0 : i)] = id + 1;
    }

    void randomize(Rng &rng)
    {
        memset(cell, 0, sizeof(cell));
        memset(hits, 0, sizeof(hits));
        for (uint8_t id = 0; id < SHIPS; id++) {
            Placement p;
            do {
                p.down = rng.below(2);
                p.x = rng.below(N);
                p.y = rng.below(N);
            } while (!fits(id, p));
            put(id, p);
        }
        salt = ((uint64_t)rng.next() << 32) | rng.next();
    }

    // Rebuild from placements (a revealed layout). False if they overlap or run off the board
    bool rebuild(const Placement *ps)
    {
        memset(cell, 0, sizeof(cell));
        for (uint8_t id = 0; id < SHIPS; id++) {
            if (!fits(id, ps[id]))
                return false;
            put(id, ps[id]);
        }
        return true;
    }

    bool sunk(uint8_t id) const
    {
        const Placement &p = ship[id];
        for (uint8_t i = 0; i < LENGTH[id]; i++)
            if (!hits[(p.y + (p.down ? i : 0)) * N + p.x + (p.down ? 0 : i)])
                return false;
        return true;
    }

    bool allSunk() const
    {
        for (uint8_t id = 0; id < SHIPS; id++)
            if (!sunk(id))
                return false;
        return true;
    }

    // FNV-1a over the layout and the salt: sent at the start, checked against the layout revealed at the end
    uint64_t fingerprint() const
    {
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](uint8_t b) {
            h ^= b;
            h *= 1099511628211ull;
        };
        for (uint8_t id = 0; id < SHIPS; id++) {
            mix(ship[id].x);
            mix(ship[id].y);
            mix(ship[id].down);
        }
        for (uint8_t i = 0; i < 8; i++)
            mix((uint8_t)(salt >> (8 * i)));
        return h;
    }
};

enum Outcome : uint8_t { NO_SHOT = 0, MISS = 1, HIT = 2, SUNK = 3 };

struct ShotResult {
    Outcome outcome = NO_SHOT;
    uint8_t ship = 0; // Which ship, when sunk
    Placement where;  // Where it lay, when sunk
    bool lastShip = false;
};

// Take a shot at this fleet
inline ShotResult receive(Fleet &f, uint8_t square)
{
    ShotResult r;
    if (square >= N * N)
        return r;
    f.hits[square] = 1;
    const uint8_t id = f.cell[square];
    if (!id) {
        r.outcome = MISS;
        return r;
    }
    r.ship = id - 1;
    if (f.sunk(r.ship)) {
        r.outcome = SUNK;
        r.where = f.ship[r.ship];
        r.lastShip = f.allSunk();
    } else
        r.outcome = HIT;
    return r;
}

// What we know about the other side's waters
enum Mark : uint8_t { UNKNOWN = 0, SPLASH = 1, STRUCK = 2, WRECK = 3 };

struct Chart {
    uint8_t mark[N * N] = {};
    uint8_t sunkMask = 0; // Ships known sunk

    void record(uint8_t square, const ShotResult &r)
    {
        if (square >= N * N)
            return;
        mark[square] = r.outcome == MISS ? SPLASH : STRUCK;
        if (r.outcome == SUNK) {
            sunkMask |= 1 << r.ship;
            for (uint8_t i = 0; i < LENGTH[r.ship]; i++) {
                const uint8_t x = r.where.x + (r.where.down ? 0 : i), y = r.where.y + (r.where.down ? i : 0);
                if (x < N && y < N)
                    mark[y * N + x] = WRECK;
            }
        }
    }

    uint8_t shipsLeft() const
    {
        uint8_t n = 0;
        for (uint8_t id = 0; id < SHIPS; id++)
            n += (sunkMask >> id) & 1 ? 0 : 1;
        return n;
    }
};

// The computer's next shot: count every way the remaining ships could lie; ways through a hit we haven't
// finished off count for much more. Fire at the busiest square
inline uint8_t aim(const Chart &c, Rng &rng)
{
    uint16_t score[N * N] = {};
    for (uint8_t id = 0; id < SHIPS; id++) {
        if ((c.sunkMask >> id) & 1)
            continue;
        for (uint8_t down = 0; down < 2; down++)
            for (uint8_t y = 0; y < N; y++)
                for (uint8_t x = 0; x < N; x++) {
                    uint8_t struck = 0;
                    bool ok = true;
                    for (uint8_t i = 0; i < LENGTH[id] && ok; i++) {
                        const uint8_t cx = x + (down ? 0 : i), cy = y + (down ? i : 0);
                        if (cx >= N || cy >= N) {
                            ok = false;
                            break;
                        }
                        const uint8_t m = c.mark[cy * N + cx];
                        if (m == SPLASH || m == WRECK)
                            ok = false;
                        else if (m == STRUCK)
                            struck++;
                    }
                    if (!ok)
                        continue;
                    const uint16_t w = struck ? 40 * struck : 1;
                    for (uint8_t i = 0; i < LENGTH[id]; i++) {
                        const uint8_t sq = (y + (down ? i : 0)) * N + x + (down ? 0 : i);
                        if (c.mark[sq] == UNKNOWN)
                            score[sq] += w;
                    }
                }
    }
    uint16_t best = 0, ties = 0;
    uint8_t pickSq = 0;
    for (uint8_t sq = 0; sq < N * N; sq++) {
        if (c.mark[sq] != UNKNOWN)
            continue;
        if (score[sq] > best) {
            best = score[sq];
            pickSq = sq;
            ties = 1;
        } else if (score[sq] == best && rng.below(++ties) == 0)
            pickSq = sq;
    }
    if (!best) // Nothing scores (shouldn't happen): any open square
        for (uint8_t sq = 0; sq < N * N; sq++)
            if (c.mark[sq] == UNKNOWN)
                return sq;
    return pickSq;
}
} // namespace Battle

// ------------------------------------------------------------------ Word game

namespace Words
{
constexpr uint8_t LEN = 5;
constexpr uint8_t TRIES = 6;
enum Mark : uint8_t { NONE = 0, ABSENT = 1, PRESENT = 2, CORRECT = 3 };

// Five lowercase letters packed 5 bits each; packed order is alphabetical order
inline uint32_t pack(const char *w)
{
    uint32_t v = 0;
    for (uint8_t i = 0; i < LEN; i++)
        v = (v << 5) | (uint32_t)(w[i] - 'a');
    return v;
}

inline void unpack(uint32_t v, char *out)
{
    for (int i = LEN - 1; i >= 0; i--) {
        out[i] = 'a' + (v & 31);
        v >>= 5;
    }
    out[LEN] = 0;
}

inline bool contains(const uint32_t *sorted, uint16_t n, uint32_t v)
{
    uint16_t lo = 0, hi = n;
    while (lo < hi) {
        const uint16_t mid = (lo + hi) / 2;
        if (sorted[mid] < v)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < n && sorted[lo] == v;
}

// Score a guess the usual way: exact letters first, then the rest, each answer letter used once
inline void score(const char *guess, const char *answer, Mark *out)
{
    uint8_t left[26] = {};
    for (uint8_t i = 0; i < LEN; i++) {
        if (guess[i] == answer[i])
            out[i] = CORRECT;
        else {
            out[i] = ABSENT;
            left[answer[i] - 'a']++;
        }
    }
    for (uint8_t i = 0; i < LEN; i++) {
        if (out[i] == CORRECT)
            continue;
        uint8_t &n = left[guess[i] - 'a'];
        if (n) {
            out[i] = PRESENT;
            n--;
        }
    }
}
} // namespace Words

} // namespace NicheGraphics::InkHUD::Games
