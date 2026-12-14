#ifdef MESHTASTIC_INCLUDE_INKHUD

/*

Games: Minesweeper, a five-letter word game, Battleship and Chess. Battleship and Chess also against a friend over
the mesh: invites and moves are small direct packets on the private app port, each acknowledged and resent until it
is, so a game survives being out of range. Turn-based only: every move is one e-paper refresh.

GamesApplet.cpp: lists, Minesweeper, Words. GamesBoards.cpp: Battleship and Chess screens. GamesMesh.cpp: packets.

*/

#pragma once

#include "configuration.h"

#include "./Chess.h"
#include "./GameLogic.h"
#include "concurrency/OSThread.h"
#include "graphics/niche/InkHUD/Applet.h"
#include "mesh/SinglePortModule.h"

#include <string>

namespace NicheGraphics::InkHUD
{

class GamesApplet : public Applet, public SinglePortModule, public concurrency::OSThread
{
  public:
    GamesApplet();

    void onActivate() override;
    void onForeground() override;
    void onBackground() override;
    void onShutdown() override;
    void onRender(bool full) override;
    bool onTouchPoint(uint16_t x, uint16_t y, bool longPress) override;
    bool onKeyChar(char c) override;
    bool approveNotification(Notification &n) override;

  protected:
    ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;
    int32_t runOnce() override;

  private:
    enum Screen : uint8_t { MAIN, SOLO, FRIEND, PICK, INVITE, SETUP, BATTLE, CHESS, MINES, WORDS, RULES };
    enum Kind : uint8_t { NO_GAME = 0, BATTLESHIP = 1, CHESS_GAME = 2 };

    // A game with a friend
    struct MeshGame {
        enum State : uint8_t { FREE, INVITE_OUT, INVITE_IN, PLAYING, OVER };
        enum Outcome : uint8_t { NONE, WON, LOST, DRAW, DECLINED, THEY_RESIGNED, I_RESIGNED, CANCELLED };
        uint8_t state = FREE;
        uint8_t kind = NO_GAME;
        uint8_t outcome = NONE;
        bool iInvited = false;
        bool myTurn = false;
        bool unread = false; // Something new since it was last on screen
        uint32_t id = 0;
        uint32_t peer = 0;
        uint16_t seqOut = 0; // Last packet number we sent
        uint16_t seqIn = 0;  // Last packet number we took from them
        uint8_t out[64] = {}; // Last packet we sent, kept until they acknowledge it
        uint8_t outLen = 0;
        bool outAcked = true;
        uint8_t resends = 0;
        // Battleship
        Games::Battle::Fleet fleet;
        Games::Battle::Chart chart;
        uint64_t peerPrint = 0;
        uint8_t pendingShot = 0xFF;       // Our shot waiting for its result
        Games::Battle::ShotResult owed;   // Result of their last shot, sent with our next one
        uint8_t check = 0;                // Their revealed fleet: 0 not yet, 1 matches, 2 does not
        uint8_t lastMine[2] = {};         // Outcome and ship of our last shot
        uint8_t lastTheirs[2] = {};       // ... and of theirs
        // Chess
        Games::Chess::Position pos;
        int8_t myColor = 1;
        Games::Chess::Move last;
        bool hasLast = false;
    };
    static constexpr uint8_t MAX_MESH = 4;

    // Everything kept between sessions (FlashData "games": solo; "meshgames": with friends)
    struct Saved {
        uint8_t screen = MAIN;
        int8_t slot = -1; // Which game with a friend is open, or -1 for solo
        // Minesweeper
        bool mActive = false;
        uint8_t mLevel = 1;
        uint32_t mSeconds = 0;
        uint16_t mWins = 0;
        Games::Mines::Board mBoard;
        // Words
        bool wActive = false;
        bool wDone = false;
        bool wRulesSeen = false;
        uint16_t wAnswer = 0;
        uint8_t wCount = 0;
        char wGuess[Games::Words::TRIES][Games::Words::LEN] = {};
        uint16_t wPlayed = 0;
        uint16_t wWon = 0;
        uint16_t wStreak = 0;
        // Battleship against the T-Deck
        uint8_t bState = 0; // 0 none, 1 placing ships, 2 playing, 3 won, 4 lost
        uint8_t bLevel = 1;
        uint16_t bWins = 0;
        Games::Battle::Fleet bMine;
        Games::Battle::Fleet bTheirs;
        Games::Battle::Chart bChart;   // What we know of the computer's waters
        Games::Battle::Chart bAiChart; // What it knows of ours
        uint8_t bLastMine[2] = {};
        uint8_t bLastTheirs[2] = {};
        // Chess against the T-Deck
        bool cActive = false;
        uint8_t cLevel = 1;
        int8_t cColor = 1;
        uint16_t cWins = 0;
        Games::Chess::Position cPos;
        Games::Chess::Move cLast;
        bool cHasLast = false;
    };
    Saved s;
    MeshGame mesh[MAX_MESH];
    bool loaded = false;
    bool dirty = false;
    bool meshDirty = false;

    Games::Rng rng;
    uint32_t foregroundSince = 0;
    bool shown = false; // On screen (isForeground() is already false by the time onBackground runs)
    uint32_t nextResend[MAX_MESH] = {};

    // Per-session UI state
    bool mFlagMode = false;
    char wTyped[Games::Words::LEN + 1] = {};
    uint8_t wLen = 0;
    const char *notice = nullptr; // Brief message in the header ("Not a word")
    bool choosingLevel = false;   // "New" was tapped: Easy / Medium / Hard
    bool confirmResign = false;
    uint8_t pickKind = NO_GAME;   // Inviting a friend to this game
    uint8_t setupFor = 0;         // Placing ships: 0 solo, 1 inviting, 2 accepting
    bool showMyFleet = false;     // Battleship: our waters instead of theirs
    int8_t chessSel = -1;         // Selected square
    bool aiPending = false;       // The T-Deck owes a chess move
    uint32_t pickPeer = 0;        // Friend chosen for a new invite
    Games::Battle::Fleet setupFleet;

    void load();
    void save();
    void saveMesh();
    void addPlayTime();
    void redraw(bool full = false);
    void go(Screen screen, int8_t slot = -1);

    // Layout helpers
    uint16_t headerH();
    int16_t edgeL();
    int16_t edgeR();
    std::string fit(const std::string &text, int16_t w);
    void drawButton(int16_t x, int16_t y, int16_t w, int16_t h, const char *label);
    int8_t splash = -1;    // Win or loss screen waiting to be seen (0 Battleship win, 1 loss, 2 Chess win, 3 loss)
    uint32_t splashId = 0; // Which game it belongs to: the mesh game's id, or 0 for the solo game
    void celebrate(uint8_t image, uint32_t id);
    bool splashShowing();
    int16_t hdrBackR = 30, hdrRightL = 30000, hdrRightR = 30000; // Header button edges, from the last draw
    void drawGameHeader(const char *title, const char *right = "New", bool midButton = false, bool midOn = false);
    int8_t headerZone(int16_t x, int16_t y); // 0 back, 1 middle, 2 right, -1 not in header
    void drawLevelChooser();
    int8_t levelAt(int16_t x, int16_t y);
    void drawBanner(const std::string &line1, const std::string &line2);
    struct Item {
        std::string title;
        std::string sub;
        bool flagged = false; // Needs attention: drawn heavier
    };
    void drawList(const char *title, const Item *items, uint8_t n, bool back);
    int8_t listIndexAt(int16_t y, uint8_t n, bool back);

    // Lists
    void renderTop();
    void renderSolo();
    void renderFriend();
    void renderPick();
    void renderInvite();
    void renderRules();
    bool touchTop(int16_t x, int16_t y);
    bool touchSolo(int16_t x, int16_t y);
    bool touchFriend(int16_t x, int16_t y);
    bool touchPick(int16_t x, int16_t y);
    bool touchInvite(int16_t x, int16_t y);
    uint8_t friendList(uint32_t *out, uint8_t max);
    std::string peerName(uint32_t node);
    std::string meshStatus(const MeshGame &g);
    uint8_t yourTurnCount();

    // Minesweeper
    void newMines(uint8_t level);
    void renderMines();
    bool touchMines(int16_t x, int16_t y, bool longPress);
    void minesLayout(int16_t &x0, int16_t &y0, int16_t &cell);

    // Words
    void newWords();
    void renderWords();
    bool touchWords(int16_t x, int16_t y);
    void wordsKey(char c);
    void wordsSubmit();
    void wordsAnswer(char *out);
    void wordsLayout(int16_t &x0, int16_t &y0, int16_t &tile, int16_t &stripY);

    // Battleship (GamesBoards.cpp)
    void newBattle(uint8_t level);
    void renderSetup();
    bool touchSetup(int16_t x, int16_t y);
    void renderBattle();
    bool touchBattle(int16_t x, int16_t y);
    void battleLayout(int16_t &x0, int16_t &y0, int16_t &cell);
    void drawWaters(const Games::Battle::Fleet *fleet, const Games::Battle::Chart *chart, int16_t x0, int16_t y0,
                    int16_t cell);
    void soloFire(uint8_t square);
    std::string shotText(const char *who, const uint8_t *last, bool theirShot);

    // Chess (GamesBoards.cpp)
    void newChess(uint8_t level);
    void renderChess();
    bool touchChess(int16_t x, int16_t y);
    void chessLayout(int16_t &x0, int16_t &y0, int16_t &cell);
    void drawPiece(int16_t x, int16_t y, int16_t cell, int8_t piece);
    Games::Chess::Position &chessPos();
    int8_t chessColor();
    bool chessMyTurn();
    void chessAfterMove();
    std::string chessStatus();
    void chessAiMove();

    // With a friend (GamesMesh.cpp)
    int8_t freeSlot();
    int8_t slotFor(uint32_t id);
    void invite(uint8_t kind, uint32_t peer, const Games::Battle::Fleet *fleet);
    void accept(int8_t slot, const Games::Battle::Fleet *fleet);
    void decline(int8_t slot);
    void resign(int8_t slot);
    void meshFire(int8_t slot, uint8_t square);
    void meshChessMove(int8_t slot, const Games::Chess::Move &m);
    void send(int8_t slot, uint8_t kind, const uint8_t *payload, uint8_t len);
    void sendRaw(uint32_t to, const uint8_t *bytes, uint8_t len);
    void sendAck(uint32_t to, uint8_t kind, uint32_t id, uint16_t seq);
    void tell(const std::string &text, int8_t slot);
    void verifyReveal(MeshGame &g, const uint8_t *reveal);
    void finish(MeshGame &g, uint8_t outcome);
};

} // namespace NicheGraphics::InkHUD

#endif
