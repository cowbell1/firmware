#ifdef MESHTASTIC_INCLUDE_INKHUD

/*

Games: Sudoku, Minesweeper and a five-letter word game, behind one list.
Turn-based puzzles only: every move is one e-paper refresh. Games in progress are kept in flash.

*/

#pragma once

#include "configuration.h"

#include "./GameLogic.h"
#include "graphics/niche/InkHUD/Applet.h"

namespace NicheGraphics::InkHUD
{

class GamesApplet : public Applet
{
  public:
    void onActivate() override;
    void onForeground() override;
    void onBackground() override;
    void onShutdown() override;
    void onRender(bool full) override;
    bool onTouchPoint(uint16_t x, uint16_t y, bool longPress) override;
    bool onKeyChar(char c) override;

  private:
    enum Screen : uint8_t { LIST, SUDOKU, MINES, WORDS };

    // Everything kept between sessions (FlashData "games")
    struct Saved {
        uint8_t screen = LIST;
        // Sudoku
        bool sActive = false;
        bool sDone = false;
        uint8_t sLevel = 1;
        uint8_t sPuzzle[81] = {};
        uint8_t sGrid[81] = {};
        uint8_t sSolution[81] = {};
        uint32_t sSeconds = 0;
        uint16_t sSolved = 0;
        // Minesweeper
        bool mActive = false;
        uint8_t mLevel = 1;
        uint32_t mSeconds = 0;
        uint16_t mWins = 0;
        Games::Mines::Board mBoard;
        // Word game
        bool wActive = false;
        bool wDone = false;
        uint16_t wAnswer = 0;
        uint8_t wCount = 0;
        char wGuess[Games::Words::TRIES][Games::Words::LEN] = {};
        uint16_t wPlayed = 0;
        uint16_t wWon = 0;
        uint16_t wStreak = 0;
    };
    Saved s;
    bool loaded = false;
    bool dirty = false;

    Games::Rng rng;
    uint32_t foregroundSince = 0;
    bool shown = false; // On screen (isForeground() is already false by the time onBackground runs)

    // Per-session UI state
    int16_t sSel = -1;            // Selected Sudoku cell
    bool mFlagMode = false;       // Taps place flags instead of digging
    char wTyped[Games::Words::LEN + 1] = {};
    uint8_t wLen = 0;
    const char *notice = nullptr; // Brief message in the header ("Not a word")
    bool choosingLevel = false;   // "New" was tapped: Easy / Medium / Hard

    void load();
    void save();
    void addPlayTime();
    void redraw(bool full = false);

    // Layout
    uint16_t headerH();
    void drawGameHeader(const char *title);
    int8_t headerZone(int16_t x, int16_t y); // 0 back, 1 middle, 2 new, -1 not in header
    void drawLevelChooser();
    int8_t levelAt(int16_t x, int16_t y);
    void drawBanner(const std::string &line1, const std::string &line2);

    // List
    void renderList();
    bool touchList(int16_t x, int16_t y);
    void open(Screen screen);

    // Sudoku
    void newSudoku(uint8_t level);
    void renderSudoku();
    bool touchSudoku(int16_t x, int16_t y);
    void sudokuPut(uint8_t v);
    void sudokuLayout(int16_t &x0, int16_t &y0, int16_t &cell, int16_t &padY, int16_t &padW);

    // Minesweeper
    void newMines(uint8_t level);
    void renderMines();
    bool touchMines(int16_t x, int16_t y, bool longPress);
    void minesLayout(int16_t &x0, int16_t &y0, int16_t &cell);
    void minesFinished();

    // Word game
    void newWords();
    void renderWords();
    bool touchWords(int16_t x, int16_t y);
    void wordsKey(char c);
    void wordsSubmit();
    void wordsAnswer(char *out);
    void wordsLayout(int16_t &x0, int16_t &y0, int16_t &tile, int16_t &stripY);
};

} // namespace NicheGraphics::InkHUD

#endif
