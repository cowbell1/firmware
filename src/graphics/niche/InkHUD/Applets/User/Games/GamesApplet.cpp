#ifdef MESHTASTIC_INCLUDE_INKHUD

#include "./GamesApplet.h"

#include "graphics/niche/InkHUD/SystemApplet.h"

#include "./Splash.h"
#include "./WordList.h"
#include "NodeDB.h"
#include "graphics/niche/InkHUD/Tile.h"
#include "graphics/niche/Utils/FlashData.h"

#ifdef ARCH_ESP32
#include <esp_random.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>

using namespace NicheGraphics;
using namespace NicheGraphics::InkHUD::Games;

namespace
{
constexpr uint8_t MINES_PERCENT[3] = {11, 15, 19};
const char *const LEVEL_NAMES[3] = {"Easy", "Medium", "Hard"};

std::string clockText(uint32_t secs)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    return buf;
}
} // namespace

InkHUD::GamesApplet::GamesApplet()
    : SinglePortModule("GamesApplet", meshtastic_PortNum_PRIVATE_APP), concurrency::OSThread("GamesApplet")
{
}

// ------------------------------------------------------------------ Lifecycle

void InkHUD::GamesApplet::load()
{
    if (loaded)
        return;
    loaded = true;
#ifdef ARCH_ESP32
    rng.seed(esp_random());
#else
    rng.seed(millis() * 2654435761u + 1);
#endif
    FlashData<Saved>::load(&s, "games");
    if (s.screen > RULES || s.slot >= MAX_MESH || s.mLevel > 2 || s.bLevel > 2 || s.cLevel > 2 ||
        s.wAnswer >= Words::ANSWER_COUNT || s.wCount > Words::TRIES || s.mBoard.count() > Mines::MAX_CELLS)
        s = Saved(); // Saved by something else, or damaged: start over
    for (uint8_t i = 0; i < MAX_MESH; i++) {
        char label[12];
        snprintf(label, sizeof(label), "meshgame%u", i);
        if (!FlashData<MeshGame>::load(&mesh[i], label) || mesh[i].state > MeshGame::OVER || mesh[i].outLen > sizeof(mesh[i].out))
            mesh[i] = MeshGame();
        nextResend[i] = millis() + 20 * 1000UL + i * 5000UL; // Soon after a restart, unacknowledged packets go again
    }
    // Screens that need context fall back to their list
    if (s.screen == PICK || s.screen == INVITE || s.screen == SETUP || s.screen == RULES)
        s.screen = s.screen == RULES ? SOLO : FRIEND;
    if (s.slot >= 0 && (s.screen == BATTLE || s.screen == CHESS) && mesh[s.slot].state < MeshGame::PLAYING)
        s.screen = FRIEND;
}

void InkHUD::GamesApplet::save()
{
    if (dirty) {
        FlashData<Saved>::save(&s, "games");
        dirty = false;
    }
    saveMesh();
}

void InkHUD::GamesApplet::saveMesh()
{
    if (!meshDirty)
        return;
    for (uint8_t i = 0; i < MAX_MESH; i++) {
        char label[12];
        snprintf(label, sizeof(label), "meshgame%u", i);
        FlashData<MeshGame>::save(&mesh[i], label);
    }
    meshDirty = false;
}

// Time only counts while a game is on screen
void InkHUD::GamesApplet::addPlayTime()
{
    const uint32_t now = millis();
    const uint32_t secs = (now - foregroundSince) / 1000;
    foregroundSince = now;
    if (!shown || !secs)
        return;
    if (s.screen == MINES && s.mActive && !s.mBoard.won && !s.mBoard.lost && s.mBoard.placed) {
        s.mSeconds += secs;
        dirty = true;
    }
}

void InkHUD::GamesApplet::onActivate()
{
    load();
    OSThread::setIntervalFromNow(15 * 1000UL);
}

void InkHUD::GamesApplet::onForeground()
{
    load();
    foregroundSince = millis();
    shown = true;
    choosingLevel = false;
    confirmResign = false;
    notice = nullptr;
    if (s.slot >= 0 && (s.screen == BATTLE || s.screen == CHESS)) {
        mesh[s.slot].unread = false;
        meshDirty = true;
    }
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
    if (shown)
        requestUpdate(full ? Drivers::EInk::UpdateTypes::FULL : Drivers::EInk::UpdateTypes::FAST);
}

void InkHUD::GamesApplet::go(Screen screen, int8_t slot)
{
    addPlayTime();
    s.screen = screen;
    s.slot = slot;
    dirty = true;
    choosingLevel = false;
    confirmResign = false;
    notice = nullptr;
    chessSel = -1;
    if (slot >= 0) {
        mesh[slot].unread = false;
        meshDirty = true;
    }
    redraw(true);
}

// While Games is on screen, it shows game news itself
bool InkHUD::GamesApplet::approveNotification(Notification &n)
{
    return n.type != Notification::Type::NOTIFICATION_GAME;
}

void InkHUD::GamesApplet::celebrate(uint8_t image, uint32_t id)
{
    splash = image;
    splashId = id;
}

// The win or loss screen, shown once over the finished board it belongs to
bool InkHUD::GamesApplet::splashShowing()
{
    if (splash < 0 || (s.screen != BATTLE && s.screen != CHESS) || (s.screen == CHESS) != (splash >= 2))
        return false;
    return splashId == 0 ? s.slot < 0 : s.slot >= 0 && mesh[s.slot].id == splashId;
}

void InkHUD::GamesApplet::onRender(bool full)
{
    (void)full;
    if (splashShowing()) {
        static const uint8_t *const IMAGES[4] = {BATTLE_WIN, BATTLE_LOSS, CHESS_WIN, CHESS_LOSS};
        fillRect(0, 0, width(), height(), BLACK);
        drawBitmap(((int16_t)width() - SPLASH_W) / 2, ((int16_t)height() - SPLASH_H) / 2, IMAGES[splash], SPLASH_W, SPLASH_H,
                   WHITE);
        return;
    }
    switch (s.screen) {
    case SOLO:
        renderSolo();
        break;
    case FRIEND:
        renderFriend();
        break;
    case PICK:
        renderPick();
        break;
    case INVITE:
        renderInvite();
        break;
    case SETUP:
        renderSetup();
        break;
    case BATTLE:
        renderBattle();
        break;
    case CHESS:
        renderChess();
        break;
    case MINES:
        renderMines();
        break;
    case WORDS:
        renderWords();
        break;
    case RULES:
        renderRules();
        break;
    default:
        renderTop();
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
    if (splashShowing()) { // Any tap returns to the finished board
        splash = -1;
        redraw(true);
        return true;
    }
    switch (s.screen) {
    case SOLO:
        return touchSolo(lx, ly);
    case FRIEND:
        return touchFriend(lx, ly);
    case PICK:
        return touchPick(lx, ly);
    case INVITE:
        return touchInvite(lx, ly);
    case SETUP:
        return touchSetup(lx, ly);
    case BATTLE:
        return touchBattle(lx, ly);
    case CHESS:
        return touchChess(lx, ly);
    case MINES:
        return touchMines(lx, ly, longPress);
    case WORDS:
        return touchWords(lx, ly);
    case RULES:
        s.wRulesSeen = true;
        dirty = true;
        go(WORDS);
        return true;
    default:
        return touchTop(lx, ly);
    }
}

bool InkHUD::GamesApplet::onKeyChar(char c)
{
    if (splashShowing()) {
        splash = -1;
        redraw(true);
        return true;
    }
    switch (s.screen) {
    case MINES:
        if (tolower((unsigned char)c) == 'f' || c == ' ') {
            mFlagMode = !mFlagMode;
            redraw();
            return true;
        }
        return false;
    case RULES:
        if (c == '\b' || c == 0x1B)
            return false;
        s.wRulesSeen = true;
        dirty = true;
        go(WORDS);
        return true;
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
        if (c == '?') {
            go(RULES);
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

// Usable width: the panel's outermost columns sit under the bezel
int16_t InkHUD::GamesApplet::edgeL()
{
    const int16_t in = inkhud->sideInset - getTile()->getLeft();
    return in > 0 ? in : 0;
}

int16_t InkHUD::GamesApplet::edgeR()
{
    const int16_t r = inkhud->width() - inkhud->sideInset - getTile()->getLeft();
    return r < (int16_t)width() ? r : (int16_t)width();
}

// Shorten text to fit a width, marking the cut
std::string InkHUD::GamesApplet::fit(const std::string &text, int16_t w)
{
    if ((int16_t)getTextWidth(text) <= w)
        return text;
    std::string cut = text;
    while (!cut.empty() && (int16_t)getTextWidth(cut + "..") > w)
        cut.pop_back();
    return cut + "..";
}

// A framed button, its label in the larger font when it fits
void InkHUD::GamesApplet::drawButton(int16_t x, int16_t y, int16_t w, int16_t h, const char *label)
{
    drawRoundRect(x, y, w, h, 6, BLACK);
    drawRoundRect(x + 1, y + 1, w - 2, h - 2, 5, BLACK);
    setFont(fontMedium);
    if ((int16_t)getTextWidth(label) > w - 10 || (int16_t)fontMedium.lineHeight() > h - 4)
        setFont(fontSmall);
    printAt(x + w / 2, y + h / 2, fit(label, w - 8), CENTER, MIDDLE);
}

// Header: back arrow at the left, an optional button at the right (kept clear of the battery), title between
void InkHUD::GamesApplet::drawGameHeader(const char *title, const char *right, bool midButton, bool midOn)
{
    const int16_t hh = headerH(), L = edgeL() + 1;
    int16_t R = edgeR() - 2;
    if (settings->optionalFeatures.batteryIcon) {
        Applet *battery = inkhud->getSystemApplet("BatteryIcon");
        if (battery) {
            const int16_t b = battery->getTile()->getLeft() - getTile()->getLeft() - 4;
            if (b < R)
                R = b;
        }
    }
    setFont(fontSmall);

    // Back: a chevron
    const int16_t bw = 26, cy = (hh - 3) / 2 + 1;
    drawRoundRect(L, 1, bw, hh - 4, 4, BLACK);
    for (int8_t t = 0; t < 2; t++) {
        drawLine(L + bw / 2 + 3 + t, cy - 6, L + bw / 2 - 3 + t, cy, BLACK);
        drawLine(L + bw / 2 - 3 + t, cy, L + bw / 2 + 3 + t, cy + 6, BLACK);
    }
    hdrBackR = L + bw + 2;

    int16_t midR = R;
    hdrRightL = hdrRightR = 30000;
    if (right) {
        const int16_t rw = getTextWidth(right) + 12, rx = R - rw;
        const bool alarm = confirmResign && strcmp(right, "Sure?") == 0;
        if (alarm)
            fillRoundRect(rx, 1, rw, hh - 4, 4, BLACK);
        else
            drawRoundRect(rx, 1, rw, hh - 4, 4, BLACK);
        setTextColor(alarm ? WHITE : BLACK);
        printAt(rx + rw / 2, hh / 2 - 1, right, CENTER, MIDDLE);
        setTextColor(BLACK);
        hdrRightL = rx - 2;
        hdrRightR = R + 2;
        midR = rx - 3;
    }
    const int16_t midL = L + bw + 3;
    if (midButton && !notice) {
        if (midOn)
            fillRoundRect(midL, 1, midR - midL, hh - 4, 4, BLACK);
        else
            drawRoundRect(midL, 1, midR - midL, hh - 4, 4, BLACK);
        setTextColor(midOn ? WHITE : BLACK);
    }
    printAt((midL + midR) / 2, hh / 2 - 1, fit(notice ? notice : title, midR - midL - 8), CENTER, MIDDLE);
    setTextColor(BLACK);
    drawLine(0, hh - 1, width() - 1, hh - 1, BLACK);
}

int8_t InkHUD::GamesApplet::headerZone(int16_t x, int16_t y)
{
    if (y >= headerH())
        return -1;
    if (x < hdrBackR)
        return 0;
    if (x >= hdrRightL)
        return x <= hdrRightR ? 2 : -1; // Not the battery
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

// A column of large buttons, each with a title and a line under it
void InkHUD::GamesApplet::drawList(const char *title, const Item *items, uint8_t n, bool back)
{
    if (back)
        drawGameHeader(title, nullptr);
    else
        drawHeader(title);
    const int16_t w = width(), top = (back ? headerH() : getHeaderHeight()) + 5, gap = 5;
    const int16_t bh = n ? std::min<int16_t>((height() - top - gap * n) / n, 72) : 0;
    for (uint8_t i = 0; i < n; i++) {
        const int16_t by = top + i * (bh + gap);
        drawRoundRect(4, by, w - 8, bh, 6, BLACK);
        drawRoundRect(5, by + 1, w - 10, bh - 2, 5, BLACK);
        if (items[i].flagged) {
            drawRoundRect(6, by + 2, w - 12, bh - 4, 4, BLACK);
            fillCircle(w - 18, by + bh / 2, 5, BLACK);
        }
        setFont(bh >= 44 ? fontMedium : fontSmall);
        if (items[i].sub.empty()) {
            printAt(14, by + bh / 2, items[i].title, LEFT, MIDDLE);
            continue;
        }
        printAt(14, by + bh / 2 - 1, items[i].title, LEFT, BOTTOM);
        setFont(fontSmall);
        printAt(14, by + bh / 2 + 2, items[i].sub, LEFT, TOP);
    }
}

int8_t InkHUD::GamesApplet::listIndexAt(int16_t y, uint8_t n, bool back)
{
    const int16_t top = (back ? headerH() : getHeaderHeight()) + 5, gap = 5;
    if (!n || y < top)
        return -1;
    const int16_t bh = std::min<int16_t>((height() - top - gap * n) / n, 72);
    const int16_t i = (y - top) / (bh + gap);
    if (i >= n || (y - top) % (bh + gap) >= bh)
        return -1;
    return i;
}

// ------------------------------------------------------------------ Lists

uint8_t InkHUD::GamesApplet::yourTurnCount()
{
    uint8_t n = 0;
    for (const MeshGame &g : mesh)
        n += g.state == MeshGame::INVITE_IN || (g.state == MeshGame::PLAYING && g.myTurn) ? 1 : 0;
    return n;
}

void InkHUD::GamesApplet::renderTop()
{
    Item items[2];
    items[0].title = "Solo";
    items[0].sub = "Minesweeper, Words, Battleship, Chess";
    items[1].title = "With a friend";
    const uint8_t n = yourTurnCount();
    items[1].sub = n ? std::to_string(n) + (n == 1 ? " game needs you" : " games need you") : "Battleship and Chess over the mesh";
    items[1].flagged = n > 0;
    drawList("Games", items, 2, false);
}

bool InkHUD::GamesApplet::touchTop(int16_t x, int16_t y)
{
    (void)x;
    const int8_t i = listIndexAt(y, 2, false);
    if (i == 0)
        go(SOLO);
    else if (i == 1)
        go(FRIEND);
    return true;
}

void InkHUD::GamesApplet::renderSolo()
{
    Item items[4];
    items[0].title = "Minesweeper";
    if (s.mActive && !s.mBoard.won && !s.mBoard.lost)
        items[0].sub = std::string("Resume - ") + LEVEL_NAMES[s.mLevel];
    else
        items[0].sub = s.mWins ? "Cleared " + std::to_string(s.mWins) : "Dig, flag, don't go boom";
    items[1].title = "Words";
    if (s.wActive && !s.wDone)
        items[1].sub = "Resume - guess " + std::to_string(s.wCount + 1) + " of 6";
    else if (s.wPlayed)
        items[1].sub = "Won " + std::to_string(s.wWon) + " of " + std::to_string(s.wPlayed) + " - streak " +
                       std::to_string(s.wStreak);
    else
        items[1].sub = "Guess the 5-letter word";
    items[2].title = "Battleship";
    items[2].sub = s.bState == 1 || s.bState == 2 ? std::string("Resume - ") + LEVEL_NAMES[s.bLevel]
                   : s.bWins                      ? "Won " + std::to_string(s.bWins)
                                                  : "Sink the T-Deck's fleet";
    items[3].title = "Chess";
    items[3].sub = s.cActive ? std::string("Resume - ") + LEVEL_NAMES[s.cLevel]
                   : s.cWins ? "Won " + std::to_string(s.cWins)
                             : "Play the T-Deck";
    drawList("Solo", items, 4, true);
}

bool InkHUD::GamesApplet::touchSolo(int16_t x, int16_t y)
{
    if (headerZone(x, y) == 0) {
        go(MAIN);
        return true;
    }
    switch (listIndexAt(y, 4, true)) {
    case 0:
        if (!s.mActive)
            newMines(s.mLevel);
        go(MINES);
        break;
    case 1:
        if (!s.wActive)
            newWords();
        go(s.wRulesSeen ? WORDS : RULES);
        break;
    case 2:
        if (s.bState == 0) {
            newBattle(s.bLevel);
            go(SETUP);
        } else
            go(s.bState == 1 ? SETUP : BATTLE);
        setupFor = 0;
        break;
    case 3:
        if (!s.cActive)
            newChess(s.cLevel);
        go(CHESS);
        break;
    default:
        break;
    }
    return true;
}

std::string InkHUD::GamesApplet::peerName(uint32_t node)
{
    const meshtastic_NodeInfoLite *n = nodeDB->getMeshNode(node);
    if (n && n->long_name[0]) {
        std::string name = n->long_name;
        if (name.size() > 14)
            name = n->short_name[0] ? std::string(n->short_name) : name.substr(0, 14);
        return parse(name);
    }
    char buf[12];
    snprintf(buf, sizeof(buf), "!%08lx", (unsigned long)node);
    return buf;
}

std::string InkHUD::GamesApplet::meshStatus(const MeshGame &g)
{
    const std::string who = peerName(g.peer);
    switch (g.state) {
    case MeshGame::INVITE_OUT:
        return g.outAcked ? "Invite delivered - waiting" : "Inviting...";
    case MeshGame::INVITE_IN:
        return "Invite! Tap to answer";
    case MeshGame::PLAYING:
        return g.myTurn ? "Your move" : "Waiting for " + who;
    case MeshGame::OVER:
        switch (g.outcome) {
        case MeshGame::WON:
            return "You won";
        case MeshGame::LOST:
            return "You lost";
        case MeshGame::DRAW:
            return "Draw";
        case MeshGame::DECLINED:
            return "They declined";
        case MeshGame::THEY_RESIGNED:
            return "They resigned - you won";
        case MeshGame::I_RESIGNED:
            return "You resigned";
        default:
            return "Ended";
        }
    default:
        return "";
    }
}

void InkHUD::GamesApplet::renderFriend()
{
    Item items[2 + MAX_MESH];
    uint8_t n = 0;
    items[n].title = "New Battleship";
    items[n++].sub = "Invite a friend";
    items[n].title = "New Chess";
    items[n++].sub = "Invite a friend";
    for (const MeshGame &g : mesh) {
        if (g.state == MeshGame::FREE)
            continue;
        items[n].title = std::string(g.kind == BATTLESHIP ? "Battleship" : "Chess") + " - " + peerName(g.peer);
        items[n].sub = meshStatus(g);
        items[n].flagged = g.state == MeshGame::INVITE_IN || (g.state == MeshGame::PLAYING && g.myTurn) || g.unread;
        n++;
    }
    drawList("With a friend", items, n, true);
}

bool InkHUD::GamesApplet::touchFriend(int16_t x, int16_t y)
{
    if (headerZone(x, y) == 0) {
        go(MAIN);
        return true;
    }
    uint8_t n = 2;
    int8_t slots[MAX_MESH];
    for (uint8_t i = 0; i < MAX_MESH; i++)
        if (mesh[i].state != MeshGame::FREE)
            slots[n++ - 2] = i;
    const int8_t i = listIndexAt(y, n, true);
    if (i < 0)
        return true;
    if (i < 2) {
        if (freeSlot() < 0) {
            notice = "Finish a game first";
            redraw();
            return true;
        }
        pickKind = i == 0 ? BATTLESHIP : CHESS_GAME;
        go(PICK);
        return true;
    }
    const int8_t slot = slots[i - 2];
    MeshGame &g = mesh[slot];
    if (g.state == MeshGame::INVITE_IN)
        go(INVITE, slot);
    else if (g.state == MeshGame::INVITE_OUT) {
        notice = g.outAcked ? "Waiting for reply" : "Sending...";
        redraw();
    } else if (g.outcome == MeshGame::DECLINED || g.outcome == MeshGame::CANCELLED) {
        g = MeshGame(); // Nothing to look at: clear it
        meshDirty = true;
        saveMesh();
        redraw(true);
    } else
        go(g.kind == BATTLESHIP ? BATTLE : CHESS, slot);
    return true;
}

// Friends (favorites), most recently heard first
uint8_t InkHUD::GamesApplet::friendList(uint32_t *out, uint8_t max)
{
    std::vector<const meshtastic_NodeInfoLite *> found;
    for (size_t i = 0; i < nodeDB->getNumMeshNodes(); i++) {
        const meshtastic_NodeInfoLite *node = nodeDB->getMeshNodeByIndex(i);
        if (node && node->num != nodeDB->getNodeNum() && nodeInfoLiteIsFavorite(node))
            found.push_back(node);
    }
    std::sort(found.begin(), found.end(),
              [](const meshtastic_NodeInfoLite *a, const meshtastic_NodeInfoLite *b) { return a->last_heard > b->last_heard; });
    uint8_t n = 0;
    for (const meshtastic_NodeInfoLite *node : found)
        if (n < max)
            out[n++] = node->num;
    return n;
}

void InkHUD::GamesApplet::renderPick()
{
    uint32_t friends[6];
    const uint8_t n = friendList(friends, 6);
    const char *title = pickKind == BATTLESHIP ? "Battleship with..." : "Chess with...";
    if (!n) {
        drawGameHeader(title, nullptr);
        setFont(fontSmall);
        printWrapped(8, headerH() + 12, width() - 16,
                     "No friends yet. In Nodes, open someone and choose Add Friend, then come back here.");
        return;
    }
    Item items[6];
    for (uint8_t i = 0; i < n; i++) {
        items[i].title = peerName(friends[i]);
        items[i].sub = "Send an invite";
    }
    drawList(title, items, n, true);
}

bool InkHUD::GamesApplet::touchPick(int16_t x, int16_t y)
{
    if (headerZone(x, y) == 0) {
        go(FRIEND);
        return true;
    }
    uint32_t friends[6];
    const uint8_t n = friendList(friends, 6);
    const int8_t i = listIndexAt(y, n, true);
    if (i < 0)
        return true;
    pickPeer = friends[i];
    if (pickKind == BATTLESHIP) {
        setupFleet.randomize(rng);
        setupFor = 1;
        go(SETUP);
    } else {
        invite(CHESS_GAME, pickPeer, nullptr);
        go(FRIEND);
    }
    return true;
}

void InkHUD::GamesApplet::renderInvite()
{
    const MeshGame &g = mesh[s.slot];
    drawGameHeader("Invite", nullptr);
    const int16_t w = width();
    setFont(fontMedium);
    printWrapped(8, headerH() + 14, w - 16,
                 peerName(g.peer) + " invites you to " + (g.kind == BATTLESHIP ? "Battleship" : "Chess"));
    setFont(fontSmall);
    printWrapped(8, headerH() + 18 + 3 * fontMedium.lineHeight(), w - 16,
                 g.kind == BATTLESHIP ? "They fire first." : "They play white and move first.");
    const int16_t by = height() - 70, bw = (w - 24) / 2;
    for (uint8_t i = 0; i < 2; i++) {
        const int16_t bx = 8 + i * (bw + 8);
        drawButton(bx, by, bw, 56, i == 0 ? "Accept" : "Decline");
    }
}

bool InkHUD::GamesApplet::touchInvite(int16_t x, int16_t y)
{
    if (headerZone(x, y) == 0) {
        go(FRIEND);
        return true;
    }
    const int16_t by = height() - 70, bw = (width() - 24) / 2;
    if (y < by || y >= by + 56)
        return true;
    if (x < 8 + bw) {
        if (mesh[s.slot].kind == BATTLESHIP) {
            setupFleet.randomize(rng);
            setupFor = 2;
            go(SETUP, s.slot);
        } else {
            accept(s.slot, nullptr);
            go(CHESS, s.slot);
        }
    } else if (x >= 16 + bw) {
        decline(s.slot);
        go(FRIEND);
    }
    return true;
}

void InkHUD::GamesApplet::renderRules()
{
    drawGameHeader("How to play", nullptr);
    const int16_t w = width(), tile = 26;
    int16_t y = headerH() + 10;
    setFont(fontSmall);
    printWrapped(8, y, w - 16, "Guess the 5-letter word in 6 tries. Type a word, then Enter (or tap your row).");
    y += 3 * fontSmall.lineHeight() + 12;
    // Examples of the three tile styles
    for (uint8_t i = 0; i < 3; i++) {
        const int16_t ty = y + i * (tile + 8);
        if (i == 0) {
            fillRect(8, ty, tile, tile, BLACK);
            setTextColor(WHITE);
        } else if (i == 1) {
            drawRect(8, ty, tile, tile, BLACK);
            hatchRegion(9, ty + 1, tile - 2, tile - 2, 3, BLACK);
            fillRect(8 + tile / 4, ty + tile / 5, tile / 2, tile * 3 / 5, WHITE);
        } else
            drawRect(8, ty, tile, tile, BLACK);
        setFont(fontMedium);
        printAt(8 + tile / 2 + 1, ty + tile / 2 + 1, i == 0 ? "A" : i == 1 ? "B" : "C", CENTER, MIDDLE);
        setTextColor(BLACK);
        setFont(fontSmall);
        printAt(16 + tile, ty + tile / 2, i == 0 ? "Solid: right letter, right spot" : i == 1 ? "Shaded: in the word, wrong spot" : "Plain: not in the word", LEFT, MIDDLE);
    }
    printAt(w / 2, height() - 4, "Tap to start  -  ? on the keyboard shows this again", CENTER, BOTTOM);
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
    drawGameHeader(title.c_str(), "New", !b.won && !b.lost, mFlagMode);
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
        if ((b.lost || b.won) && (c & Mines::MINE)) {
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
        go(SOLO);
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
        addPlayTime();
        if (b.won)
            s.mWins++;
        mFlagMode = false;
        save();
        redraw(true);
    } else
        redraw();
    return true;
}

// ------------------------------------------------------------------ Words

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
        title = "Guess " + std::to_string(s.wCount + 1) + "/6  (?)";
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
        go(SOLO);
        return true;
    }
    if (zone == 1) {
        go(RULES);
        return true;
    }
    if (zone == 2) {
        newWords();
        redraw(true);
        return true;
    }
    if (s.wDone)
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
