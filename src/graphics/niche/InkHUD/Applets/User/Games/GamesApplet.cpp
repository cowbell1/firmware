#ifdef MESHTASTIC_INCLUDE_INKHUD

#include "./GamesApplet.h"

#include "./WordList.h"
#include "graphics/niche/InkHUD/Tile.h"
#include "graphics/niche/Utils/FlashData.h"

#ifdef ARCH_ESP32
#include <esp_random.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>

using namespace NicheGraphics;
using namespace NicheGraphics::InkHUD::Games;

namespace
{
constexpr uint8_t SUDOKU_GIVENS[3] = {38, 32, 27};
constexpr uint8_t MINES_PERCENT[3] = {11, 15, 19};
const char *const LEVEL_NAMES[3] = {"Easy", "Medium", "Hard"};

// The T-Deck keyboard prints digits on letters: W E R = 1 2 3, S D F = 4 5 6, Z X C = 7 8 9
int8_t digitForKey(char c)
{
    if (c >= '1' && c <= '9')
        return c - '0';
    switch (tolower((unsigned char)c)) {
    case 'w':
        return 1;
    case 'e':
        return 2;
    case 'r':
        return 3;
    case 's':
        return 4;
    case 'd':
        return 5;
    case 'f':
        return 6;
    case 'z':
        return 7;
    case 'x':
        return 8;
    case 'c':
        return 9;
    default:
        return -1;
    }
}

std::string clockText(uint32_t secs)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    return buf;
}
} // namespace

// ------------------------------------------------------------------ Lifecycle

void InkHUD::GamesApplet::load()
{
    if (loaded)
        return;
    loaded = true;
    FlashData<Saved>::load(&s, "games");
    if (s.screen > WORDS || s.sLevel > 2 || s.mLevel > 2 || s.wAnswer >= Words::ANSWER_COUNT || s.wCount > Words::TRIES ||
        s.mBoard.count() > Mines::MAX_CELLS)
        s = Saved(); // Saved by something else, or damaged: start over
#ifdef ARCH_ESP32
    rng.seed(esp_random());
#else
    rng.seed(millis() * 2654435761u + 1);
#endif
}

void InkHUD::GamesApplet::save()
{
    if (!dirty)
        return;
    FlashData<Saved>::save(&s, "games");
    dirty = false;
}

// Time only counts while a game is on screen
void InkHUD::GamesApplet::addPlayTime()
{
    const uint32_t now = millis();
    const uint32_t secs = (now - foregroundSince) / 1000;
    foregroundSince = now;
    if (!shown || !secs)
        return;
    if (s.screen == SUDOKU && s.sActive && !s.sDone)
        s.sSeconds += secs;
    else if (s.screen == MINES && s.mActive && !s.mBoard.won && !s.mBoard.lost && s.mBoard.placed)
        s.mSeconds += secs;
    else
        return;
    dirty = true;
}

void InkHUD::GamesApplet::onActivate()
{
    load();
}

void InkHUD::GamesApplet::onForeground()
{
    load();
    foregroundSince = millis();
    shown = true;
    choosingLevel = false;
    notice = nullptr;
    requestUpdate(Drivers::EInk::UpdateTypes::FULL);
}

void InkHUD::GamesApplet::onBackground()
{
    addPlayTime();
    shown = false;
    save();
}

void InkHUD::GamesApplet::onShutdown()
{
    addPlayTime();
    save();
}

void InkHUD::GamesApplet::redraw(bool full)
{
    requestUpdate(full ? Drivers::EInk::UpdateTypes::FULL : Drivers::EInk::UpdateTypes::FAST);
}

void InkHUD::GamesApplet::onRender(bool full)
{
    (void)full;
    switch (s.screen) {
    case SUDOKU:
        renderSudoku();
        break;
    case MINES:
        renderMines();
        break;
    case WORDS:
        renderWords();
        break;
    default:
        renderList();
        break;
    }
}

bool InkHUD::GamesApplet::onTouchPoint(uint16_t x, uint16_t y, bool longPress)
{
    Tile *t = getTile();
    if (!t)
        return false;
    const int16_t lx = (int16_t)x - t->getLeft(), ly = (int16_t)y - t->getTop();
    if (lx < 0 || ly < 0 || lx >= width() || ly >= height())
        return false;
    if (longPress && s.screen != MINES)
        return false; // Long-press keeps its usual meaning (menu); Minesweeper uses it to flag
    switch (s.screen) {
    case SUDOKU:
        return touchSudoku(lx, ly);
    case MINES:
        return touchMines(lx, ly, longPress);
    case WORDS:
        return touchWords(lx, ly);
    default:
        return touchList(lx, ly);
    }
}

bool InkHUD::GamesApplet::onKeyChar(char c)
{
    switch (s.screen) {
    case SUDOKU: {
        if (s.sDone || choosingLevel)
            return false;
        const int8_t d = digitForKey(c);
        if (d > 0) {
            sudokuPut(d);
            return true;
        }
        if (c == '\b' || c == ' ' || c == '0') {
            if (sSel < 0 || s.sPuzzle[sSel] || !s.sGrid[sSel])
                return c != '\b'; // Nothing to clear: backspace goes back as usual
            sudokuPut(0);
            return true;
        }
        // I J K L move the selection
        const char l = tolower((unsigned char)c);
        if (l == 'i' || l == 'j' || l == 'k' || l == 'l') {
            if (sSel < 0)
                sSel = 40;
            else if (l == 'i' && sSel >= 9)
                sSel -= 9;
            else if (l == 'k' && sSel < 72)
                sSel += 9;
            else if (l == 'j' && sSel % 9)
                sSel--;
            else if (l == 'l' && sSel % 9 < 8)
                sSel++;
            redraw();
            return true;
        }
        return false;
    }
    case MINES:
        if (tolower((unsigned char)c) == 'f' || c == ' ') {
            mFlagMode = !mFlagMode;
            redraw();
            return true;
        }
        return false;
    case WORDS:
        if (s.wDone) {
            if (c == '\r' || c == '\n') {
                newWords();
                redraw(true);
                return true;
            }
            return false;
        }
        if (c == '\b') {
            if (!wLen)
                return false;
            wTyped[--wLen] = 0;
            notice = nullptr;
            redraw();
            return true;
        }
        if (c == '\r' || c == '\n') {
            wordsSubmit();
            return true;
        }
        if (isalpha((unsigned char)c)) {
            wordsKey(c);
            return true;
        }
        return false;
    default:
        return false;
    }
}

// ------------------------------------------------------------------ Shared drawing

uint16_t InkHUD::GamesApplet::headerH()
{
    return fontSmall.lineHeight() + 10;
}

void InkHUD::GamesApplet::drawGameHeader(const char *title)
{
    const int16_t w = width(), hh = headerH();
    setFont(fontSmall);
    drawRoundRect(1, 1, 50, hh - 4, 4, BLACK);
    printAt(26, hh / 2 - 1, "< Back", CENTER, MIDDLE);
    drawRoundRect(w - 46, 1, 45, hh - 4, 4, BLACK);
    printAt(w - 23, hh / 2 - 1, "New", CENTER, MIDDLE);
    const bool flagOn = s.screen == MINES && mFlagMode && !notice;
    if (flagOn) {
        fillRoundRect(54, 1, w - 103, hh - 4, 4, BLACK);
        setTextColor(WHITE);
    } else if (s.screen == MINES && !notice)
        drawRoundRect(54, 1, w - 103, hh - 4, 4, BLACK); // The middle is the dig / flag switch
    printAt(w / 2 + 2, hh / 2 - 1, notice ? notice : title, CENTER, MIDDLE);
    setTextColor(BLACK);
    drawLine(0, hh - 1, w - 1, hh - 1, BLACK);
}

int8_t InkHUD::GamesApplet::headerZone(int16_t x, int16_t y)
{
    if (y >= headerH())
        return -1;
    if (x < 52)
        return 0;
    if (x >= width() - 47)
        return 2;
    return 1;
}

void InkHUD::GamesApplet::drawLevelChooser()
{
    const int16_t w = width(), h = height(), boxT = h / 2 - 44, boxH = 88;
    fillRect(6, boxT, w - 12, boxH, WHITE);
    drawRect(6, boxT, w - 12, boxH, BLACK);
    drawRect(7, boxT + 1, w - 14, boxH - 2, BLACK);
    setFont(fontSmall);
    printAt(w / 2, boxT + 6, "New game", CENTER, TOP);
    const int16_t bw = (w - 32) / 3, by = boxT + 12 + fontSmall.lineHeight();
    for (uint8_t i = 0; i < 3; i++) {
        const int16_t bx = 12 + i * (bw + 4);
        drawRoundRect(bx, by, bw, 40, 5, BLACK);
        drawRoundRect(bx + 1, by + 1, bw - 2, 38, 4, BLACK);
        printAt(bx + bw / 2, by + 20, LEVEL_NAMES[i], CENTER, MIDDLE);
    }
}

int8_t InkHUD::GamesApplet::levelAt(int16_t x, int16_t y)
{
    const int16_t w = width(), boxT = height() / 2 - 44, bw = (w - 32) / 3, by = boxT + 12 + fontSmall.lineHeight();
    if (y < by || y >= by + 40)
        return -1;
    for (uint8_t i = 0; i < 3; i++) {
        const int16_t bx = 12 + i * (bw + 4);
        if (x >= bx && x < bx + bw)
            return i;
    }
    return -1;
}

void InkHUD::GamesApplet::drawBanner(const std::string &line1, const std::string &line2)
{
    const int16_t w = width(), boxH = fontMedium.lineHeight() + fontSmall.lineHeight() + 18;
    const int16_t boxT = height() / 2 - boxH / 2;
    fillRect(10, boxT, w - 20, boxH, WHITE);
    drawRect(10, boxT, w - 20, boxH, BLACK);
    drawRect(11, boxT + 1, w - 22, boxH - 2, BLACK);
    setFont(fontMedium);
    printAt(w / 2, boxT + 6, line1, CENTER, TOP);
    setFont(fontSmall);
    printAt(w / 2, boxT + 10 + fontMedium.lineHeight(), line2, CENTER, TOP);
}

// ------------------------------------------------------------------ List

void InkHUD::GamesApplet::renderList()
{
    drawHeader("Games");
    const int16_t w = width(), top = getHeaderHeight() + 6, gap = 6;
    const int16_t bh = std::min<int16_t>((height() - top - gap * 3) / 3, 72);
    std::string sub[3];
    if (s.sActive && !s.sDone)
        sub[0] = std::string("Resume - ") + LEVEL_NAMES[s.sLevel] + " - " + clockText(s.sSeconds);
    else
        sub[0] = s.sSolved ? "Solved " + std::to_string(s.sSolved) : "Fill the grid with 1 to 9";
    if (s.mActive && !s.mBoard.won && !s.mBoard.lost)
        sub[1] = std::string("Resume - ") + LEVEL_NAMES[s.mLevel];
    else
        sub[1] = s.mWins ? "Cleared " + std::to_string(s.mWins) : "Dig, flag, don't go boom";
    if (s.wActive && !s.wDone)
        sub[2] = "Resume - guess " + std::to_string(s.wCount + 1) + " of 6";
    else if (s.wPlayed)
        sub[2] = "Won " + std::to_string(s.wWon) + " of " + std::to_string(s.wPlayed) + " - streak " +
                 std::to_string(s.wStreak);
    else
        sub[2] = "Guess the 5-letter word";
    const char *titles[3] = {"Sudoku", "Minesweeper", "Words"};
    for (uint8_t i = 0; i < 3; i++) {
        const int16_t by = top + i * (bh + gap);
        drawRoundRect(4, by, w - 8, bh, 6, BLACK);
        drawRoundRect(5, by + 1, w - 10, bh - 2, 5, BLACK);
        setFont(fontMedium);
        printAt(14, by + bh / 2 - 2, titles[i], LEFT, BOTTOM);
        setFont(fontSmall);
        printAt(14, by + bh / 2 + 2, sub[i], LEFT, TOP);
    }
}

bool InkHUD::GamesApplet::touchList(int16_t x, int16_t y)
{
    (void)x;
    const int16_t top = getHeaderHeight() + 6, gap = 6;
    const int16_t bh = std::min<int16_t>((height() - top - gap * 3) / 3, 72);
    if (y < top)
        return true;
    const int16_t i = (y - top) / (bh + gap);
    if (i > 2 || (y - top) % (bh + gap) >= bh)
        return true;
    open(i == 0 ? SUDOKU : i == 1 ? MINES : WORDS);
    return true;
}

void InkHUD::GamesApplet::open(Screen screen)
{
    addPlayTime();
    s.screen = screen;
    dirty = true;
    choosingLevel = false;
    notice = nullptr;
    if (screen == SUDOKU && !s.sActive)
        newSudoku(s.sLevel);
    else if (screen == MINES && !s.mActive)
        newMines(s.mLevel);
    else if (screen == WORDS && !s.wActive)
        newWords();
    redraw(true);
}

// ------------------------------------------------------------------ Sudoku

void InkHUD::GamesApplet::newSudoku(uint8_t level)
{
    s.sLevel = level < 3 ? level : 1;
    Sudoku::generate(s.sPuzzle, s.sSolution, SUDOKU_GIVENS[s.sLevel], rng);
    memcpy(s.sGrid, s.sPuzzle, 81);
    s.sActive = true;
    s.sDone = false;
    s.sSeconds = 0;
    sSel = -1;
    foregroundSince = millis();
    dirty = true;
    save();
}

void InkHUD::GamesApplet::sudokuLayout(int16_t &x0, int16_t &y0, int16_t &cell, int16_t &padY, int16_t &padW)
{
    const int16_t hh = headerH(), padH = 30;
    const int16_t avail = height() - hh - padH - 10;
    cell = std::min<int16_t>((width() - 4) / 9, avail / 9);
    x0 = (width() - cell * 9) / 2;
    y0 = hh + 4;
    padY = y0 + cell * 9 + 6;
    padW = width() / 10;
}

void InkHUD::GamesApplet::renderSudoku()
{
    drawGameHeader(s.sDone ? "Solved!" : LEVEL_NAMES[s.sLevel]);
    int16_t x0, y0, cell, padY, padW;
    sudokuLayout(x0, y0, cell, padY, padW);
    const uint8_t selValue = sSel >= 0 ? s.sGrid[sSel] : 0;
    setFont(fontMedium);
    for (uint8_t i = 0; i < 81; i++) {
        const int16_t x = x0 + (i % 9) * cell, y = y0 + (i / 9) * cell;
        const uint8_t v = s.sGrid[i];
        const bool sel = i == sSel;
        if (sel)
            fillRect(x + 2, y + 2, cell - 3, cell - 3, BLACK);
        if (!v)
            continue;
        setTextColor(sel ? WHITE : BLACK);
        const std::string t(1, (char)('0' + v));
        if (s.sPuzzle[i])
            printThick(x + cell / 2 + 1, y + cell / 2 + 1, t, 2, 1); // Given clues: bold
        else
            printAt(x + cell / 2 + 1, y + cell / 2 + 1, t, CENTER, MIDDLE);
        if (!sel && v == selValue)
            fillRect(x + cell / 2 - 4, y + cell - 5, 9, 2, BLACK); // Same digit as the selected cell
        if (!s.sPuzzle[i] && Sudoku::conflicts(s.sGrid, i))
            fillTriangle(x + cell - 8, y + 2, x + cell - 2, y + 2, x + cell - 2, y + 8, sel ? WHITE : BLACK);
    }
    setTextColor(BLACK);
    const int16_t g = cell * 9;
    for (uint8_t i = 0; i <= 9; i++) {
        const int16_t X = x0 + i * cell, Y = y0 + i * cell;
        if (i % 3 == 0) {
            fillRect(X - 1, y0 - 1, 3, g + 3, BLACK);
            fillRect(x0 - 1, Y - 1, g + 3, 3, BLACK);
        } else {
            drawLine(X, y0, X, y0 + g, BLACK);
            drawLine(x0, Y, x0 + g, Y, BLACK);
        }
    }
    // Number pad, for entering digits by touch
    for (uint8_t i = 0; i < 10; i++) {
        const int16_t bx = i * padW + (width() - padW * 10) / 2;
        uint8_t placed = 0;
        for (uint8_t c = 0; c < 81; c++)
            placed += s.sGrid[c] == i + 1;
        drawRoundRect(bx + 1, padY, padW - 2, 26, 4, BLACK);
        if (i < 9 && placed >= 9)
            hatchRegion(bx + 3, padY + 2, padW - 6, 22, 3, BLACK); // All nine placed
        printAt(bx + padW / 2, padY + 13, i < 9 ? std::string(1, (char)('1' + i)) : std::string("X"), CENTER, MIDDLE);
    }
    if (s.sDone)
        drawBanner("Solved!", clockText(s.sSeconds) + " - tap New for another");
    if (choosingLevel)
        drawLevelChooser();
}

bool InkHUD::GamesApplet::touchSudoku(int16_t x, int16_t y)
{
    if (choosingLevel) {
        const int8_t lv = levelAt(x, y);
        choosingLevel = false;
        if (lv >= 0)
            newSudoku(lv);
        redraw(true);
        return true;
    }
    const int8_t zone = headerZone(x, y);
    if (zone == 0) {
        open(LIST);
        return true;
    }
    if (zone == 2) {
        choosingLevel = true;
        redraw();
        return true;
    }
    if (zone >= 0 || s.sDone)
        return true;
    int16_t x0, y0, cell, padY, padW;
    sudokuLayout(x0, y0, cell, padY, padW);
    if (x >= x0 && y >= y0 && x < x0 + cell * 9 && y < y0 + cell * 9) {
        sSel = ((y - y0) / cell) * 9 + (x - x0) / cell;
        redraw();
        return true;
    }
    if (y >= padY && y < padY + 26) {
        const int16_t i = (x - (width() - padW * 10) / 2) / padW;
        if (i >= 0 && i < 10)
            sudokuPut(i < 9 ? i + 1 : 0);
    }
    return true;
}

void InkHUD::GamesApplet::sudokuPut(uint8_t v)
{
    if (sSel < 0 || s.sPuzzle[sSel] || s.sDone)
        return;
    s.sGrid[sSel] = v;
    dirty = true;
    if (memcmp(s.sGrid, s.sSolution, 81) == 0) {
        addPlayTime();
        s.sDone = true;
        s.sSolved++;
        sSel = -1;
        save();
        redraw(true);
        return;
    }
    redraw();
}

// ------------------------------------------------------------------ Minesweeper

void InkHUD::GamesApplet::newMines(uint8_t level)
{
    s.mLevel = level < 3 ? level : 1;
    const uint8_t cols = 9;
    const int16_t cell = (width() - 2) / cols;
    const uint8_t rows = std::min<int16_t>((height() - headerH() - 4) / cell, Mines::MAX_CELLS / cols);
    s.mBoard.reset(cols, rows, cols * rows * MINES_PERCENT[s.mLevel] / 100);
    s.mActive = true;
    s.mSeconds = 0;
    mFlagMode = false;
    foregroundSince = millis();
    dirty = true;
    save();
}

void InkHUD::GamesApplet::minesLayout(int16_t &x0, int16_t &y0, int16_t &cell)
{
    const Mines::Board &b = s.mBoard;
    cell = std::min<int16_t>((width() - 2) / b.cols, (height() - headerH() - 4) / b.rows);
    x0 = (width() - cell * b.cols) / 2;
    y0 = headerH() + 3;
}

void InkHUD::GamesApplet::renderMines()
{
    const Mines::Board &b = s.mBoard;
    std::string title;
    if (b.won)
        title = "Cleared! " + clockText(s.mSeconds);
    else if (b.lost)
        title = "Boom!";
    else
        title = std::string(mFlagMode ? "Flag: " : "Dig: ") + std::to_string(std::max(0, b.mines - b.flagCount())) + " left";
    drawGameHeader(title.c_str());
    int16_t x0, y0, cell;
    minesLayout(x0, y0, cell);
    setFont(cell >= (int16_t)fontMedium.lineHeight() + 4 ? fontMedium : fontSmall);
    for (uint16_t i = 0; i < b.count(); i++) {
        const int16_t x = x0 + (i % b.cols) * cell, y = y0 + (i / b.cols) * cell;
        const uint8_t c = b.cell[i];
        drawRect(x, y, cell + 1, cell + 1, BLACK);
        if (c & Mines::OPEN) {
            const uint8_t n = b.around(i);
            if (n)
                printThick(x + cell / 2 + 1, y + cell / 2 + 1, std::string(1, (char)('0' + n)), 1, 1);
            continue;
        }
        const bool showMine = (b.lost || b.won) && (c & Mines::MINE);
        if (b.lost && (int16_t)i == b.boom) {
            fillRect(x + 1, y + 1, cell - 1, cell - 1, BLACK);
            fillCircle(x + cell / 2, y + cell / 2, cell / 4, WHITE);
            continue;
        }
        if (c & Mines::FLAG) {
            const int16_t px = x + cell / 2 - 3;
            drawLine(px, y + 4, px, y + cell - 4, BLACK);
            drawLine(px + 1, y + 4, px + 1, y + cell - 4, BLACK);
            fillTriangle(px + 1, y + 4, px + 1, y + cell / 2, px + cell / 2, y + cell / 4 + 2, BLACK);
            if (b.lost && !(c & Mines::MINE)) { // A flag in the wrong place
                drawLine(x + 3, y + 3, x + cell - 3, y + cell - 3, BLACK);
                drawLine(x + cell - 3, y + 3, x + 3, y + cell - 3, BLACK);
            }
            continue;
        }
        if (showMine) {
            fillCircle(x + cell / 2, y + cell / 2, cell / 4, BLACK);
            continue;
        }
        hatchRegion(x + 2, y + 2, cell - 3, cell - 3, 3, BLACK); // Not dug yet
    }
    if (choosingLevel)
        drawLevelChooser();
}

bool InkHUD::GamesApplet::touchMines(int16_t x, int16_t y, bool longPress)
{
    if (choosingLevel) {
        const int8_t lv = levelAt(x, y);
        choosingLevel = false;
        if (lv >= 0)
            newMines(lv);
        redraw(true);
        return true;
    }
    const int8_t zone = headerZone(x, y);
    if (zone >= 0 && longPress)
        return false;
    if (zone == 0) {
        open(LIST);
        return true;
    }
    if (zone == 2) {
        choosingLevel = true;
        redraw();
        return true;
    }
    Mines::Board &b = s.mBoard;
    if (zone == 1) {
        if (!b.won && !b.lost) {
            mFlagMode = !mFlagMode;
            redraw();
        }
        return true;
    }
    if (b.won || b.lost)
        return true;
    int16_t x0, y0, cell;
    minesLayout(x0, y0, cell);
    if (x < x0 || y < y0 || x >= x0 + cell * b.cols || y >= y0 + cell * b.rows)
        return true;
    const uint16_t i = ((y - y0) / cell) * b.cols + (x - x0) / cell;
    if (!b.placed)
        foregroundSince = millis(); // The clock starts with the first dig
    if (longPress || mFlagMode)
        b.toggleFlag(i);
    else if (b.cell[i] & Mines::OPEN)
        b.chord(i, rng);
    else
        b.dig(i, rng);
    dirty = true;
    if (b.won || b.lost) {
        minesFinished();
        redraw(true);
    } else
        redraw();
    return true;
}

void InkHUD::GamesApplet::minesFinished()
{
    addPlayTime();
    if (s.mBoard.won)
        s.mWins++;
    mFlagMode = false;
    dirty = true;
    save();
}

// ------------------------------------------------------------------ Word game

void InkHUD::GamesApplet::newWords()
{
    if (s.wActive && !s.wDone && s.wCount > 0) { // Giving up on a started game counts as a loss
        s.wPlayed++;
        s.wStreak = 0;
    }
    uint16_t pickIt = rng.below(Words::ANSWER_COUNT);
    if (pickIt == s.wAnswer)
        pickIt = (pickIt + 1) % Words::ANSWER_COUNT;
    s.wAnswer = pickIt;
    s.wCount = 0;
    memset(s.wGuess, 0, sizeof(s.wGuess));
    s.wActive = true;
    s.wDone = false;
    wLen = 0;
    memset(wTyped, 0, sizeof(wTyped));
    notice = nullptr;
    dirty = true;
    save();
}

void InkHUD::GamesApplet::wordsAnswer(char *out)
{
    Words::unpack(Words::WORDS_ANSWERS[s.wAnswer], out);
}

void InkHUD::GamesApplet::wordsLayout(int16_t &x0, int16_t &y0, int16_t &tile, int16_t &stripY)
{
    const int16_t hh = headerH(), gap = 4, stripH = 2 * (fontSmall.lineHeight() + 6);
    tile = std::min<int16_t>((width() - 4 * gap - 4) / 5, (height() - hh - stripH - 6 * gap - 6) / 6);
    x0 = (width() - (5 * tile + 4 * gap)) / 2;
    y0 = hh + gap;
    stripY = y0 + 6 * tile + 5 * gap + 6;
}

void InkHUD::GamesApplet::renderWords()
{
    char answer[Words::LEN + 1];
    wordsAnswer(answer);
    std::string title;
    const bool won = s.wDone && s.wCount && memcmp(s.wGuess[s.wCount - 1], answer, Words::LEN) == 0;
    if (s.wDone && won)
        title = "Got it in " + std::to_string(s.wCount) + "!";
    else if (s.wDone) {
        title = "It was ";
        for (uint8_t i = 0; i < Words::LEN; i++)
            title += (char)toupper((unsigned char)answer[i]);
    } else
        title = "Guess " + std::to_string(s.wCount + 1) + " of 6";
    drawGameHeader(title.c_str());

    int16_t x0, y0, tile, stripY;
    wordsLayout(x0, y0, tile, stripY);
    const int16_t gap = 4;
    setFont((int16_t)fontLarge.lineHeight() <= tile - 6 ? fontLarge : fontMedium);
    uint8_t best[26] = {};
    for (uint8_t r = 0; r < Words::TRIES; r++) {
        Words::Mark marks[Words::LEN] = {};
        if (r < s.wCount)
            Words::score(s.wGuess[r], answer, marks);
        for (uint8_t c = 0; c < Words::LEN; c++) {
            const int16_t x = x0 + c * (tile + gap), y = y0 + r * (tile + gap);
            char ch = 0;
            if (r < s.wCount) {
                ch = s.wGuess[r][c];
                uint8_t &b = best[ch - 'a'];
                b = std::max<uint8_t>(b, marks[c]);
            } else if (r == s.wCount && !s.wDone && c < wLen)
                ch = wTyped[c];
            if (r < s.wCount && marks[c] == Words::CORRECT) {
                fillRect(x, y, tile, tile, BLACK); // Right letter, right place: solid
                setTextColor(WHITE);
            } else if (r < s.wCount && marks[c] == Words::PRESENT) {
                drawRect(x, y, tile, tile, BLACK); // In the word, wrong place: shaded
                hatchRegion(x + 1, y + 1, tile - 2, tile - 2, 3, BLACK);
                fillRect(x + tile / 4, y + tile / 5, tile / 2, tile * 3 / 5, WHITE);
            } else {
                drawRect(x, y, tile, tile, BLACK);
                if (r == s.wCount && !s.wDone)
                    drawRect(x + 1, y + 1, tile - 2, tile - 2, BLACK); // The row being typed
            }
            if (ch)
                printAt(x + tile / 2 + 1, y + tile / 2 + 1, std::string(1, (char)toupper((unsigned char)ch)), CENTER, MIDDLE);
            setTextColor(BLACK);
            if (r == s.wCount && !s.wDone && c == wLen)
                fillRect(x + tile / 4, y + tile - 6, tile / 2, 2, BLACK); // Cursor
        }
    }
    // Letters: tap to type. Solid = placed, boxed = in the word, struck = not in it
    setFont(fontSmall);
    const int16_t cw = width() / 13, rowH = fontSmall.lineHeight() + 6, sx0 = (width() - cw * 13) / 2;
    for (uint8_t i = 0; i < 26; i++) {
        const int16_t x = sx0 + (i % 13) * cw, y = stripY + (i / 13) * rowH;
        const std::string t(1, (char)('A' + i));
        if (best[i] == Words::CORRECT) {
            fillRoundRect(x + 1, y, cw - 2, rowH - 2, 3, BLACK);
            setTextColor(WHITE);
        } else if (best[i] == Words::PRESENT)
            drawRoundRect(x + 1, y, cw - 2, rowH - 2, 3, BLACK);
        printAt(x + cw / 2, y + rowH / 2 - 1, t, CENTER, MIDDLE);
        setTextColor(BLACK);
        if (best[i] == Words::ABSENT)
            drawLine(x + 2, y + rowH / 2 - 1, x + cw - 3, y + rowH / 2 - 1, BLACK);
    }
}

bool InkHUD::GamesApplet::touchWords(int16_t x, int16_t y)
{
    const int8_t zone = headerZone(x, y);
    if (zone == 0) {
        open(LIST);
        return true;
    }
    if (zone == 2) {
        newWords();
        redraw(true);
        return true;
    }
    if (zone >= 0 || s.wDone)
        return true;
    int16_t x0, y0, tile, stripY;
    wordsLayout(x0, y0, tile, stripY);
    // The row being typed: tap it to submit
    const int16_t rowY = y0 + s.wCount * (tile + 4);
    if (y >= rowY && y < rowY + tile) {
        wordsSubmit();
        return true;
    }
    const int16_t cw = width() / 13, rowH = fontSmall.lineHeight() + 6, sx0 = (width() - cw * 13) / 2;
    if (y >= stripY && y < stripY + 2 * rowH && x >= sx0 && x < sx0 + cw * 13) {
        const uint8_t i = ((y - stripY) / rowH) * 13 + (x - sx0) / cw;
        if (i < 26)
            wordsKey('a' + i);
    }
    return true;
}

void InkHUD::GamesApplet::wordsKey(char c)
{
    notice = nullptr;
    if (wLen < Words::LEN) {
        wTyped[wLen++] = (char)tolower((unsigned char)c);
        wTyped[wLen] = 0;
    }
    redraw();
}

void InkHUD::GamesApplet::wordsSubmit()
{
    if (s.wDone)
        return;
    if (wLen < Words::LEN) {
        notice = "Needs 5 letters";
        redraw();
        return;
    }
    if (!Words::contains(Words::WORDS_VALID, Words::VALID_COUNT, Words::pack(wTyped))) {
        notice = "Not in word list";
        redraw();
        return;
    }
    notice = nullptr;
    memcpy(s.wGuess[s.wCount++], wTyped, Words::LEN);
    wLen = 0;
    memset(wTyped, 0, sizeof(wTyped));
    char answer[Words::LEN + 1];
    wordsAnswer(answer);
    dirty = true;
    if (memcmp(s.wGuess[s.wCount - 1], answer, Words::LEN) == 0) {
        s.wDone = true;
        s.wPlayed++;
        s.wWon++;
        s.wStreak++;
    } else if (s.wCount >= Words::TRIES) {
        s.wDone = true;
        s.wPlayed++;
        s.wStreak = 0;
    }
    if (s.wDone) {
        save();
        redraw(true);
    } else
        redraw();
}

#endif
