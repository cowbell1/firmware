#ifdef MESHTASTIC_INCLUDE_INKHUD

// Battleship and Chess screens of the Games applet (solo and with a friend)

#include "./ChessPieces.h"
#include "./GamesApplet.h"

#include "graphics/niche/InkHUD/Tile.h"

#include <algorithm>

using namespace NicheGraphics;
using namespace NicheGraphics::InkHUD::Games;

namespace
{
const char *const LEVEL_NAMES[3] = {"Easy", "Medium", "Hard"};

std::string squareName(uint8_t sq)
{
    std::string s;
    s += (char)('a' + (sq & 7));
    s += (char)('1' + (sq >> 3));
    return s;
}
} // namespace

// ------------------------------------------------------------------ Battleship

void InkHUD::GamesApplet::newBattle(uint8_t level)
{
    s.bLevel = level < 3 ? level : 1;
    s.bMine.randomize(rng);
    s.bTheirs.randomize(rng);
    s.bChart = Battle::Chart();
    s.bAiChart = Battle::Chart();
    memset(s.bLastMine, 0, sizeof(s.bLastMine));
    memset(s.bLastTheirs, 0, sizeof(s.bLastTheirs));
    s.bState = 1;
    showMyFleet = false;
    dirty = true;
    save();
}

void InkHUD::GamesApplet::battleLayout(int16_t &x0, int16_t &y0, int16_t &cell)
{
    const int16_t hh = headerH(), statusH = 3 * fontSmall.lineHeight() + 6;
    cell = std::min<int16_t>((width() - 2) / Battle::N, (height() - hh - statusH - 6) / Battle::N);
    x0 = (width() - cell * Battle::N) / 2;
    y0 = hh + 3;
}

// Our waters (fleet, with their shots) or theirs (what our shots found)
void InkHUD::GamesApplet::drawWaters(const Battle::Fleet *fleet, const Battle::Chart *chart, int16_t x0, int16_t y0,
                                    int16_t cell)
{
    for (uint8_t sq = 0; sq < Battle::N * Battle::N; sq++) {
        const int16_t x = x0 + (sq % Battle::N) * cell, y = y0 + (sq / Battle::N) * cell;
        drawRect(x, y, cell + 1, cell + 1, BLACK);
        if (fleet) {
            const bool ship = fleet->cell[sq], hit = fleet->hits[sq];
            if (ship && hit)
                fillRect(x + 2, y + 2, cell - 3, cell - 3, BLACK);
            else if (ship)
                hatchRegion(x + 2, y + 2, cell - 3, cell - 3, 3, BLACK);
            else if (hit)
                fillCircle(x + cell / 2, y + cell / 2, 2, BLACK);
        } else if (chart) {
            switch (chart->mark[sq]) {
            case Battle::SPLASH:
                fillCircle(x + cell / 2, y + cell / 2, 2, BLACK);
                break;
            case Battle::STRUCK:
                for (int8_t d = -1; d <= 1; d++) {
                    drawLine(x + 4 + d, y + 4, x + cell - 4 + d, y + cell - 4, BLACK);
                    drawLine(x + cell - 4 + d, y + 4, x + 4 + d, y + cell - 4, BLACK);
                }
                break;
            case Battle::WRECK:
                fillRect(x + 2, y + 2, cell - 3, cell - 3, BLACK);
                break;
            default:
                break;
            }
        }
    }
    // Heavier outline
    drawRect(x0 - 1, y0 - 1, cell * Battle::N + 3, cell * Battle::N + 3, BLACK);
}

std::string InkHUD::GamesApplet::shotText(const char *who, const uint8_t *last, bool theirShot)
{
    switch (last[0]) {
    case Battle::MISS:
        return std::string(who) + ": miss";
    case Battle::HIT:
        return std::string(who) + ": hit!";
    case Battle::SUNK:
        return std::string(who) + (theirShot ? " sank your " : " sank their ") + Battle::shipName(last[1]) + "!";
    default:
        return "";
    }
}

void InkHUD::GamesApplet::renderSetup()
{
    const Battle::Fleet &f = setupFor ? setupFleet : s.bMine;
    drawGameHeader("Place your fleet", nullptr);
    int16_t x0, y0, cell;
    battleLayout(x0, y0, cell);
    drawWaters(&f, nullptr, x0, y0, cell);
    const int16_t by = y0 + cell * Battle::N + 6, bh = height() - by - 4, bw = (width() - 24) / 2;
    const char *go = setupFor == 1 ? "Send invite" : setupFor == 2 ? "Ready" : "Start";
    for (uint8_t i = 0; i < 2; i++) {
        const int16_t bx = 8 + i * (bw + 8);
        drawButton(bx, by, bw, bh, i == 0 ? "Shuffle" : go);
    }
}

bool InkHUD::GamesApplet::touchSetup(int16_t x, int16_t y)
{
    if (headerZone(x, y) == 0) {
        if (setupFor == 1)
            go(PICK);
        else if (setupFor == 2)
            go(INVITE, s.slot);
        else
            go(SOLO);
        return true;
    }
    int16_t x0, y0, cell;
    battleLayout(x0, y0, cell);
    const int16_t by = y0 + cell * Battle::N + 6, bw = (width() - 24) / 2;
    if (y < by)
        return true;
    if (x < 8 + bw) {
        Battle::Fleet &f = setupFor ? setupFleet : s.bMine;
        f.randomize(rng);
        dirty = true;
        redraw();
        return true;
    }
    if (setupFor == 1) {
        invite(BATTLESHIP, pickPeer, &setupFleet);
        go(FRIEND);
    } else if (setupFor == 2) {
        const int8_t slot = s.slot;
        accept(slot, &setupFleet);
        go(BATTLE, slot);
    } else {
        s.bState = 2;
        dirty = true;
        go(BATTLE);
    }
    return true;
}

void InkHUD::GamesApplet::renderBattle()
{
    const bool solo = s.slot < 0;
    MeshGame *g = solo ? nullptr : &mesh[s.slot];
    const Battle::Fleet &mine = solo ? s.bMine : g->fleet;
    const Battle::Chart &theirs = solo ? s.bChart : g->chart;
    const char *right = solo ? "New" : g->state == MeshGame::OVER ? "Close" : confirmResign ? "Sure?" : "Quit";
    drawGameHeader(showMyFleet ? "My fleet" : "Targets", right, true, false);
    int16_t x0, y0, cell;
    battleLayout(x0, y0, cell);
    if (showMyFleet)
        drawWaters(&mine, nullptr, x0, y0, cell);
    else
        drawWaters(nullptr, &theirs, x0, y0, cell);

    // Status: whose turn, then the last shot each way
    std::string line1, line2, line3;
    const std::string them = solo ? std::string("T-Deck") : peerName(g->peer);
    if (solo) {
        line1 = s.bState == 3 ? "You sank their fleet - you win!" : s.bState == 4 ? "Your fleet is sunk - you lose" : "Your shot: tap their waters";
        line2 = shotText("You", s.bLastMine, false);
        line3 = shotText("T-Deck", s.bLastTheirs, true);
    } else {
        if (g->state == MeshGame::OVER)
            line1 = meshStatus(*g);
        else
            line1 = g->myTurn ? "Your shot: tap their waters" : "Waiting for " + them;
        line2 = shotText("You", g->lastMine, false);
        line3 = shotText(them.c_str(), g->lastTheirs, true);
        if (g->state == MeshGame::OVER && g->check)
            line3 = g->check == 1 ? "Fleet check: matches the start" : "Fleet check: FAILED - ships moved?";
    }
    setFont(fontSmall);
    int16_t ly = y0 + cell * Battle::N + 5;
    const int16_t lx = edgeL() + 2, lw = edgeR() - lx - 2;
    printAt(lx, ly, fit(line1, lw), LEFT, TOP);
    ly += fontSmall.lineHeight();
    printAt(lx, ly, fit(line2, lw), LEFT, TOP);
    ly += fontSmall.lineHeight();
    printAt(lx, ly, fit(line3, lw), LEFT, TOP);
    if (choosingLevel)
        drawLevelChooser();
}

bool InkHUD::GamesApplet::touchBattle(int16_t x, int16_t y)
{
    const bool solo = s.slot < 0;
    if (choosingLevel) {
        const int8_t lv = levelAt(x, y);
        choosingLevel = false;
        if (lv >= 0) {
            newBattle(lv);
            setupFor = 0;
            go(SETUP);
        } else
            redraw(true);
        return true;
    }
    const int8_t zone = headerZone(x, y);
    if (zone != 2 && confirmResign) {
        confirmResign = false;
        redraw();
        if (zone < 0)
            return true;
    }
    if (zone == 0) {
        go(solo ? SOLO : FRIEND);
        return true;
    }
    if (zone == 1) {
        showMyFleet = !showMyFleet;
        redraw();
        return true;
    }
    if (zone == 2) {
        if (solo)
            choosingLevel = true;
        else if (mesh[s.slot].state == MeshGame::OVER) {
            mesh[s.slot] = MeshGame(); // Close a finished game
            meshDirty = true;
            saveMesh();
            go(FRIEND);
            return true;
        } else if (!confirmResign)
            confirmResign = true;
        else {
            confirmResign = false;
            resign(s.slot);
        }
        redraw();
        return true;
    }
    if (showMyFleet)
        return true;
    int16_t x0, y0, cell;
    battleLayout(x0, y0, cell);
    if (x < x0 || y < y0 || x >= x0 + cell * Battle::N || y >= y0 + cell * Battle::N)
        return true;
    const uint8_t sq = ((y - y0) / cell) * Battle::N + (x - x0) / cell;
    if (solo) {
        if (s.bState == 2 && s.bChart.mark[sq] == Battle::UNKNOWN)
            soloFire(sq);
    } else {
        MeshGame &g = mesh[s.slot];
        if (g.state == MeshGame::PLAYING && g.myTurn && g.chart.mark[sq] == Battle::UNKNOWN)
            meshFire(s.slot, sq);
    }
    return true;
}

// Our shot, then the T-Deck's
void InkHUD::GamesApplet::soloFire(uint8_t square)
{
    const Battle::ShotResult r = Battle::receive(s.bTheirs, square);
    s.bChart.record(square, r);
    s.bLastMine[0] = r.outcome;
    s.bLastMine[1] = r.ship;
    dirty = true;
    if (r.lastShip) {
        s.bState = 3;
        s.bWins++;
        celebrate(0, 0);
        save();
        redraw(true);
        return;
    }
    // Easy mostly fires at random; Medium finishes off what it hits; Hard reasons about every square
    bool chasing = false;
    for (uint8_t sq = 0; sq < Battle::N * Battle::N; sq++)
        chasing |= s.bAiChart.mark[sq] == Battle::STRUCK;
    bool smart = s.bLevel == 2 || (s.bLevel == 1 && (chasing || rng.below(2))) || (s.bLevel == 0 && chasing && rng.below(3));
    uint8_t shot = 0;
    if (smart)
        shot = Battle::aim(s.bAiChart, rng);
    else {
        do
            shot = rng.below(Battle::N * Battle::N);
        while (s.bAiChart.mark[shot] != Battle::UNKNOWN);
    }
    const Battle::ShotResult t = Battle::receive(s.bMine, shot);
    s.bAiChart.record(shot, t);
    s.bLastTheirs[0] = t.outcome;
    s.bLastTheirs[1] = t.ship;
    if (t.lastShip) {
        s.bState = 4;
        celebrate(1, 0);
        save();
        redraw(true);
        return;
    }
    redraw();
}

// ------------------------------------------------------------------ Chess

void InkHUD::GamesApplet::newChess(uint8_t level)
{
    s.cLevel = level < 3 ? level : 1;
    s.cPos.reset();
    s.cColor = rng.below(2) ? 1 : -1;
    s.cActive = true;
    s.cHasLast = false;
    chessSel = -1;
    aiPending = s.cColor < 0; // The T-Deck has white: it moves first
    if (aiPending)
        OSThread::setIntervalFromNow(300);
    dirty = true;
    save();
}

Chess::Position &InkHUD::GamesApplet::chessPos()
{
    return s.slot < 0 ? s.cPos : mesh[s.slot].pos;
}

int8_t InkHUD::GamesApplet::chessColor()
{
    return s.slot < 0 ? s.cColor : mesh[s.slot].myColor;
}

bool InkHUD::GamesApplet::chessMyTurn()
{
    const Chess::Position &p = chessPos();
    if (p.side != chessColor() || Chess::result(p) != Chess::PLAYING)
        return false;
    if (s.slot < 0)
        return s.cActive && !aiPending;
    const MeshGame &g = mesh[s.slot];
    return g.state == MeshGame::PLAYING && g.myTurn;
}

void InkHUD::GamesApplet::chessLayout(int16_t &x0, int16_t &y0, int16_t &cell)
{
    const int16_t hh = headerH(), statusH = 2 * fontSmall.lineHeight() + 6;
    cell = std::min<int16_t>(width() / 8, (height() - hh - statusH - 4) / 8);
    x0 = (width() - cell * 8) / 2;
    y0 = hh + 3;
}

void InkHUD::GamesApplet::drawPiece(int16_t x, int16_t y, int16_t cell, int8_t piece)
{
    if (!piece)
        return;
    const uint8_t t = abs(piece) - 1;
    const int16_t off = (cell - Chess::PIECE_PX) / 2;
    const uint32_t *halo = Chess::PIECE_HALO[t];
    const uint32_t *ink = piece > 0 ? Chess::PIECE_OUTLINE[t] : Chess::PIECE_SOLID[t];
    for (uint8_t r = 0; r < Chess::PIECE_PX; r++)
        for (uint8_t c = 0; c < Chess::PIECE_PX; c++) {
            const uint32_t bit = 1u << (Chess::PIECE_PX - 1 - c);
            if (ink[r] & bit)
                drawPixel(x + off + c, y + off + r, BLACK);
            else if (halo[r] & bit)
                drawPixel(x + off + c, y + off + r, WHITE);
        }
}

std::string InkHUD::GamesApplet::chessStatus()
{
    const Chess::Position &p = chessPos();
    const int8_t me = chessColor();
    const bool solo = s.slot < 0;
    const std::string them = solo ? std::string("T-Deck") : peerName(mesh[s.slot].peer);
    switch (Chess::result(p)) {
    case Chess::WHITE_MATES:
        return me > 0 ? "Checkmate - you win!" : "Checkmate - " + them + " wins";
    case Chess::BLACK_MATES:
        return me < 0 ? "Checkmate - you win!" : "Checkmate - " + them + " wins";
    case Chess::STALEMATE:
        return "Stalemate - a draw";
    case Chess::DRAW_MATERIAL:
        return "Draw - not enough pieces to mate";
    case Chess::DRAW_FIFTY:
        return "Draw - fifty moves without progress";
    default:
        break;
    }
    if (!solo && mesh[s.slot].state == MeshGame::OVER)
        return meshStatus(mesh[s.slot]);
    if (solo && aiPending)
        return "T-Deck is thinking...";
    if (p.side == me)
        return Chess::inCheck(p, me) ? "Check! Your move" : "Your move";
    return solo ? "T-Deck to move" : "Waiting for " + them;
}

void InkHUD::GamesApplet::renderChess()
{
    const bool solo = s.slot < 0;
    const Chess::Position &p = chessPos();
    const int8_t me = chessColor();
    std::string title = solo ? std::string("Chess: ") + LEVEL_NAMES[s.cLevel] : peerName(mesh[s.slot].peer);
    const char *right = solo ? "New" : mesh[s.slot].state == MeshGame::OVER ? "Close" : confirmResign ? "Sure?" : "Quit";
    drawGameHeader(title.c_str(), right);
    int16_t x0, y0, cell;
    chessLayout(x0, y0, cell);
    const bool hasLast = solo ? s.cHasLast : mesh[s.slot].hasLast;
    const Chess::Move last = solo ? s.cLast : mesh[s.slot].last;
    // Legal moves from the selected square
    Chess::Move moves[Chess::MAX_MOVES];
    int n = 0;
    if (chessSel >= 0 && chessMyTurn())
        n = Chess::generate(p, moves);
    const bool check = Chess::inCheck(p, p.side);
    const int king = check ? Chess::kingSquare(p, p.side) : -1;
    for (uint8_t sq = 0; sq < 64; sq++) {
        const int f = sq & 7, r = sq >> 3;
        const int col = me > 0 ? f : 7 - f, row = me > 0 ? 7 - r : r; // Our side at the bottom
        const int16_t x = x0 + col * cell, y = y0 + row * cell;
        if ((f + r) % 2 == 0)
            hatchRegion(x, y, cell, cell, 4, BLACK); // Dark square
        if (hasLast && (sq == last.from || sq == last.to)) {
            drawRect(x + 1, y + 1, cell - 2, cell - 2, BLACK);
            drawRect(x + 2, y + 2, cell - 4, cell - 4, WHITE);
        }
        drawPiece(x, y, cell, p.sq[sq]);
        if (sq == chessSel || sq == king) {
            for (uint8_t t = 0; t < 3; t++)
                drawRect(x + t, y + t, cell - 2 * t, cell - 2 * t, t == 2 ? WHITE : BLACK);
        }
        for (int i = 0; i < n; i++) {
            if (moves[i].from != chessSel || moves[i].to != sq || (moves[i].promo && moves[i].promo != Chess::QUEEN))
                continue;
            if (p.sq[sq]) { // A capture: corner marks
                fillTriangle(x, y, x + 7, y, x, y + 7, BLACK);
                fillTriangle(x + cell - 1, y + cell - 1, x + cell - 8, y + cell - 1, x + cell - 1, y + cell - 8, BLACK);
            } else {
                fillCircle(x + cell / 2, y + cell / 2, 5, WHITE);
                fillCircle(x + cell / 2, y + cell / 2, 3, BLACK);
            }
        }
    }
    drawRect(x0 - 1, y0 - 1, cell * 8 + 2, cell * 8 + 2, BLACK);
    setFont(fontSmall);
    int16_t ly = y0 + cell * 8 + 4;
    const int16_t lx = edgeL() + 2, lw = edgeR() - lx - 2;
    printAt(lx, ly, fit(chessStatus(), lw), LEFT, TOP);
    ly += fontSmall.lineHeight();
    std::string info = std::string("You play ") + (me > 0 ? "white" : "black");
    if (hasLast)
        info += "  -  last: " + squareName(last.from) + "-" + squareName(last.to);
    printAt(lx, ly, fit(info, lw), LEFT, TOP);
    if (choosingLevel)
        drawLevelChooser();
}

bool InkHUD::GamesApplet::touchChess(int16_t x, int16_t y)
{
    const bool solo = s.slot < 0;
    if (choosingLevel) {
        const int8_t lv = levelAt(x, y);
        choosingLevel = false;
        if (lv >= 0)
            newChess(lv);
        redraw(true);
        return true;
    }
    const int8_t zone = headerZone(x, y);
    if (zone != 2 && confirmResign) {
        confirmResign = false;
        redraw();
        if (zone < 0)
            return true;
    }
    if (zone == 0) {
        go(solo ? SOLO : FRIEND);
        return true;
    }
    if (zone == 2) {
        if (solo)
            choosingLevel = true;
        else if (mesh[s.slot].state == MeshGame::OVER) {
            mesh[s.slot] = MeshGame();
            meshDirty = true;
            saveMesh();
            go(FRIEND);
            return true;
        } else if (!confirmResign)
            confirmResign = true;
        else {
            confirmResign = false;
            resign(s.slot);
        }
        redraw();
        return true;
    }
    if (zone >= 0 || !chessMyTurn())
        return true;
    int16_t x0, y0, cell;
    chessLayout(x0, y0, cell);
    if (x < x0 || y < y0 || x >= x0 + cell * 8 || y >= y0 + cell * 8)
        return true;
    const int8_t me = chessColor();
    const int col = (x - x0) / cell, row = (y - y0) / cell;
    const uint8_t f = me > 0 ? col : 7 - col, r = me > 0 ? 7 - row : row, sq = r * 8 + f;
    Chess::Position &p = chessPos();
    if (chessSel >= 0) {
        Chess::Move m{(uint8_t)chessSel, sq, 0};
        if (abs(p.sq[chessSel]) == Chess::PAWN && (r == 0 || r == 7))
            m.promo = Chess::QUEEN; // Pawns always become queens
        if (Chess::isLegal(p, m)) {
            chessSel = -1;
            if (solo) {
                Chess::make(p, m);
                s.cLast = m;
                s.cHasLast = true;
                dirty = true;
                chessAfterMove();
            } else
                meshChessMove(s.slot, m);
            return true;
        }
    }
    chessSel = (p.sq[sq] * me > 0 && chessSel != sq) ? sq : -1;
    redraw();
    return true;
}

// After a move in a solo game: either it's over, or the T-Deck thinks next
void InkHUD::GamesApplet::chessAfterMove()
{
    const Chess::Result r = Chess::result(s.cPos);
    if (r != Chess::PLAYING) {
        if ((r == Chess::WHITE_MATES && s.cColor > 0) || (r == Chess::BLACK_MATES && s.cColor < 0)) {
            s.cWins++;
            celebrate(2, 0);
        } else if (r == Chess::WHITE_MATES || r == Chess::BLACK_MATES)
            celebrate(3, 0);
        dirty = true;
        save();
        redraw(true);
        return;
    }
    if (s.cPos.side != s.cColor) {
        aiPending = true; // Show our move first, then think (runOnce)
        OSThread::setIntervalFromNow(300);
    }
    redraw();
}

void InkHUD::GamesApplet::chessAiMove()
{
    aiPending = false;
    if (!s.cActive || s.cPos.side == s.cColor || Chess::result(s.cPos) != Chess::PLAYING)
        return;
    static const uint8_t depth[3] = {1, 2, 3};
    static const uint32_t budget[3] = {2000, 12000, 30000};
    static const int noise[3] = {90, 25, 6};
    Chess::Move m;
    if (!Chess::think(s.cPos, depth[s.cLevel], budget[s.cLevel], noise[s.cLevel], rng, m))
        return;
    Chess::make(s.cPos, m);
    s.cLast = m;
    s.cHasLast = true;
    dirty = true;
    chessAfterMove();
}

#endif
