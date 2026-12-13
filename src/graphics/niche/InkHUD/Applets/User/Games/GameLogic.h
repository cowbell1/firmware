#pragma once

// Game rules for the Games applet: Sudoku, Minesweeper and the five-letter word game.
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

// ------------------------------------------------------------------ Sudoku

namespace Sudoku
{
// Cells are 0..80, row-major. Values 0 = empty, 1..9
inline bool canPlace(const uint8_t *g, uint8_t cell, uint8_t v)
{
    const uint8_t r = cell / 9, c = cell % 9, br = r / 3 * 3, bc = c / 3 * 3;
    for (uint8_t i = 0; i < 9; i++) {
        if (g[r * 9 + i] == v || g[i * 9 + c] == v)
            return false;
        if (g[(br + i / 3) * 9 + bc + i % 3] == v)
            return false;
    }
    return true;
}

// Fill the empty cells. Shuffled digit order gives a random full grid from an empty one
inline bool fill(uint8_t *g, Rng &rng)
{
    for (uint8_t cell = 0; cell < 81; cell++) {
        if (g[cell])
            continue;
        uint8_t order[9];
        for (uint8_t i = 0; i < 9; i++)
            order[i] = i + 1;
        for (uint8_t i = 8; i > 0; i--) {
            const uint8_t j = rng.below(i + 1), t = order[i];
            order[i] = order[j];
            order[j] = t;
        }
        for (uint8_t v : order) {
            if (canPlace(g, cell, v)) {
                g[cell] = v;
                if (fill(g, rng))
                    return true;
                g[cell] = 0;
            }
        }
        return false;
    }
    return true;
}

// Number of solutions, stopping at `limit`. Tries the most constrained cell first, so it stays quick
inline uint8_t countSolutions(uint8_t *g, uint8_t limit)
{
    int best = -1, bestCount = 10;
    for (uint8_t cell = 0; cell < 81; cell++) {
        if (g[cell])
            continue;
        int n = 0;
        for (uint8_t v = 1; v <= 9; v++)
            n += canPlace(g, cell, v);
        if (n < bestCount) {
            bestCount = n;
            best = cell;
            if (n == 0)
                return 0;
        }
    }
    if (best < 0)
        return 1;
    uint8_t total = 0;
    for (uint8_t v = 1; v <= 9 && total < limit; v++) {
        if (canPlace(g, best, v)) {
            g[best] = v;
            total += countSolutions(g, limit - total);
            g[best] = 0;
        }
    }
    return total;
}

// A puzzle with exactly one solution, keeping about `givens` clues (fewer clues = harder)
inline void generate(uint8_t *puzzle, uint8_t *solution, uint8_t givens, Rng &rng)
{
    memset(solution, 0, 81);
    fill(solution, rng);
    memcpy(puzzle, solution, 81);
    uint8_t order[81];
    for (uint8_t i = 0; i < 81; i++)
        order[i] = i;
    for (uint8_t i = 80; i > 0; i--) {
        const uint8_t j = rng.below(i + 1), t = order[i];
        order[i] = order[j];
        order[j] = t;
    }
    uint8_t left = 81;
    for (uint8_t i = 0; i < 81 && left > givens; i++) {
        const uint8_t cell = order[i], keep = puzzle[cell];
        puzzle[cell] = 0;
        uint8_t work[81];
        memcpy(work, puzzle, 81);
        if (countSolutions(work, 2) != 1)
            puzzle[cell] = keep; // Removing it would allow a second answer
        else
            left--;
    }
}

// Does this filled-in value clash with another cell in its row, column or box?
inline bool conflicts(const uint8_t *g, uint8_t cell)
{
    const uint8_t v = g[cell];
    if (!v)
        return false;
    uint8_t copy[81];
    memcpy(copy, g, 81);
    copy[cell] = 0;
    return !canPlace(copy, cell, v);
}
} // namespace Sudoku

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
