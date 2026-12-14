#ifdef MESHTASTIC_INCLUDE_INKHUD

/*

Games with a friend, over the mesh. Each packet is a direct message on the private app port:

  0   magic 0xC9      4   game id (u32, little endian)
  1   version (1)     8   packet number (u16): per sender, counting up from 1
  2   kind            10  payload
  3   game (1 Battleship, 2 Chess)

Kinds and payloads:
  INVITE   Battleship: fingerprint of the inviter's fleet (u64)          Chess: none (inviter plays white)
  ACCEPT   Battleship: fingerprint of the accepting fleet (u64)          Chess: none
  DECLINE  none
  MOVE     Battleship: result of their last shot (outcome, ship, x, y, down, last), our shot (square, or 0xFF),
           and our revealed fleet when this result sinks our last ship
           Chess: from, to, promotion
  RESIGN   none
  ACK      none; the packet number field holds the number being acknowledged
  REVEAL   Battleship: our fleet (5 x: x, y, down) and its salt (u64), after we have won

Every packet but ACK is acknowledged, and resent (60 s, then backing off to hourly) until it is.
A packet number already seen is acknowledged again and otherwise ignored.

*/

#include "./GamesApplet.h"

#include "MeshService.h"
#include "NodeDB.h"
#include "graphics/niche/InkHUD/Applets/System/Notification/NotificationApplet.h"
#include "graphics/niche/InkHUD/InkHUD.h"

using namespace NicheGraphics;
using namespace NicheGraphics::InkHUD::Games;

namespace
{
constexpr uint8_t MAGIC = 0xC9;
constexpr uint8_t VERSION = 1;
constexpr uint8_t HEADER = 10;
enum PacketKind : uint8_t { P_INVITE = 1, P_ACCEPT = 2, P_DECLINE = 3, P_MOVE = 4, P_RESIGN = 5, P_ACK = 6, P_REVEAL = 7 };
constexpr uint8_t REVEAL_LEN = Battle::SHIPS * 3 + 8;
constexpr uint8_t MAX_RESENDS = 40;

void put16(uint8_t *b, uint16_t v)
{
    b[0] = v;
    b[1] = v >> 8;
}
void put32(uint8_t *b, uint32_t v)
{
    for (uint8_t i = 0; i < 4; i++)
        b[i] = v >> (8 * i);
}
void put64(uint8_t *b, uint64_t v)
{
    for (uint8_t i = 0; i < 8; i++)
        b[i] = v >> (8 * i);
}
uint16_t get16(const uint8_t *b)
{
    return b[0] | (b[1] << 8);
}
uint32_t get32(const uint8_t *b)
{
    uint32_t v = 0;
    for (uint8_t i = 0; i < 4; i++)
        v |= (uint32_t)b[i] << (8 * i);
    return v;
}
uint64_t get64(const uint8_t *b)
{
    uint64_t v = 0;
    for (uint8_t i = 0; i < 8; i++)
        v |= (uint64_t)b[i] << (8 * i);
    return v;
}

void putReveal(uint8_t *b, const Battle::Fleet &f)
{
    for (uint8_t id = 0; id < Battle::SHIPS; id++) {
        b[id * 3] = f.ship[id].x;
        b[id * 3 + 1] = f.ship[id].y;
        b[id * 3 + 2] = f.ship[id].down;
    }
    put64(b + Battle::SHIPS * 3, f.salt);
}

// How long to wait before sending an unacknowledged packet again
uint32_t resendDelay(uint8_t resends)
{
    static const uint16_t secs[] = {60, 120, 300, 600, 1200, 1800};
    return (resends < sizeof(secs) / sizeof(secs[0]) ? secs[resends] : 3600) * 1000UL;
}

const char *gameName(uint8_t kind)
{
    return kind == 1 ? "Battleship" : "Chess";
}
} // namespace

int8_t InkHUD::GamesApplet::freeSlot()
{
    for (uint8_t i = 0; i < MAX_MESH; i++)
        if (mesh[i].state == MeshGame::FREE)
            return i;
    return -1;
}

int8_t InkHUD::GamesApplet::slotFor(uint32_t id)
{
    for (uint8_t i = 0; i < MAX_MESH; i++)
        if (mesh[i].state != MeshGame::FREE && mesh[i].id == id)
            return i;
    return -1;
}

// ------------------------------------------------------------------ Sending

void InkHUD::GamesApplet::sendRaw(uint32_t to, const uint8_t *bytes, uint8_t len)
{
    meshtastic_MeshPacket *p = allocDataPacket();
    if (!p)
        return;
    p->to = to;
    p->channel = 0;
    p->want_ack = true;
    p->decoded.payload.size = len;
    memcpy(p->decoded.payload.bytes, bytes, len);
    service->sendToMesh(p, RX_SRC_LOCAL, false);
}

// A numbered packet for this game, kept until it is acknowledged
void InkHUD::GamesApplet::send(int8_t slot, uint8_t kind, const uint8_t *payload, uint8_t len)
{
    MeshGame &g = mesh[slot];
    if (HEADER + len > sizeof(g.out))
        return;
    g.seqOut++;
    g.out[0] = MAGIC;
    g.out[1] = VERSION;
    g.out[2] = kind;
    g.out[3] = g.kind;
    put32(g.out + 4, g.id);
    put16(g.out + 8, g.seqOut);
    if (len)
        memcpy(g.out + HEADER, payload, len);
    g.outLen = HEADER + len;
    g.outAcked = false;
    g.resends = 0;
    nextResend[slot] = millis() + resendDelay(0);
    sendRaw(g.peer, g.out, g.outLen);
    meshDirty = true;
    saveMesh();
}

void InkHUD::GamesApplet::sendAck(uint32_t to, uint8_t kind, uint32_t id, uint16_t seq)
{
    uint8_t b[HEADER] = {MAGIC, VERSION, P_ACK, kind};
    put32(b + 4, id);
    put16(b + 8, seq);
    sendRaw(to, b, HEADER);
}

void InkHUD::GamesApplet::invite(uint8_t kind, uint32_t peer, const Battle::Fleet *fleet)
{
    const int8_t slot = freeSlot();
    if (slot < 0)
        return;
    MeshGame &g = mesh[slot];
    g = MeshGame();
    g.state = MeshGame::INVITE_OUT;
    g.kind = kind;
    g.id = rng.next() | 1;
    g.peer = peer;
    g.iInvited = true;
    uint8_t payload[8];
    uint8_t len = 0;
    if (kind == BATTLESHIP && fleet) {
        g.fleet = *fleet;
        put64(payload, g.fleet.fingerprint());
        len = 8;
    } else {
        g.pos.reset();
        g.myColor = 1;
    }
    send(slot, P_INVITE, payload, len);
}

void InkHUD::GamesApplet::accept(int8_t slot, const Battle::Fleet *fleet)
{
    MeshGame &g = mesh[slot];
    if (g.state != MeshGame::INVITE_IN)
        return;
    g.state = MeshGame::PLAYING;
    g.myTurn = false; // The inviter goes first
    uint8_t payload[8];
    uint8_t len = 0;
    if (g.kind == BATTLESHIP && fleet) {
        g.fleet = *fleet;
        put64(payload, g.fleet.fingerprint());
        len = 8;
    } else {
        g.pos.reset();
        g.myColor = -1;
    }
    send(slot, P_ACCEPT, payload, len);
}

void InkHUD::GamesApplet::decline(int8_t slot)
{
    send(slot, P_DECLINE, nullptr, 0);
    mesh[slot].state = MeshGame::OVER;
    mesh[slot].outcome = MeshGame::CANCELLED; // Kept (hidden from nothing) only until the decline is delivered
    meshDirty = true;
    saveMesh();
}

void InkHUD::GamesApplet::resign(int8_t slot)
{
    send(slot, P_RESIGN, nullptr, 0);
    finish(mesh[slot], MeshGame::I_RESIGNED);
    saveMesh();
}

void InkHUD::GamesApplet::finish(MeshGame &g, uint8_t outcome)
{
    g.state = MeshGame::OVER;
    g.outcome = outcome;
    g.myTurn = false;
    meshDirty = true;
    const uint8_t chess = g.kind == CHESS_GAME ? 2 : 0;
    if (outcome == MeshGame::WON || outcome == MeshGame::THEY_RESIGNED)
        celebrate(chess, g.id);
    else if (outcome == MeshGame::LOST)
        celebrate(chess + 1, g.id);
}

void InkHUD::GamesApplet::meshFire(int8_t slot, uint8_t square)
{
    MeshGame &g = mesh[slot];
    uint8_t p[7] = {g.owed.outcome, g.owed.ship, g.owed.where.x, g.owed.where.y, g.owed.where.down, 0, square};
    g.owed = Battle::ShotResult();
    g.pendingShot = square;
    g.myTurn = false;
    send(slot, P_MOVE, p, sizeof(p));
    redraw();
}

void InkHUD::GamesApplet::meshChessMove(int8_t slot, const Chess::Move &m)
{
    MeshGame &g = mesh[slot];
    Chess::make(g.pos, m);
    g.last = m;
    g.hasLast = true;
    g.myTurn = false;
    const Chess::Result r = Chess::result(g.pos);
    if (r == Chess::WHITE_MATES || r == Chess::BLACK_MATES)
        finish(g, MeshGame::WON);
    else if (r != Chess::PLAYING)
        finish(g, MeshGame::DRAW);
    const uint8_t p[3] = {m.from, m.to, (uint8_t)m.promo};
    send(slot, P_MOVE, p, sizeof(p));
    redraw(g.state == MeshGame::OVER);
}

// ------------------------------------------------------------------ Receiving

void InkHUD::GamesApplet::tell(const std::string &text, int8_t slot)
{
    if (slot >= 0)
        mesh[slot].unread = true;
    if (shown) {
        redraw(true);
        return;
    }
    auto *n = static_cast<NotificationApplet *>(inkhud->getSystemApplet("Notification"));
    if (n)
        n->showGameNotification(text.c_str());
}

// Their fleet, revealed at the end: does it match the fingerprint they sent at the start, and every answer they gave?
void InkHUD::GamesApplet::verifyReveal(MeshGame &g, const uint8_t *reveal)
{
    Battle::Placement ps[Battle::SHIPS];
    for (uint8_t id = 0; id < Battle::SHIPS; id++) {
        ps[id].x = reveal[id * 3];
        ps[id].y = reveal[id * 3 + 1];
        ps[id].down = reveal[id * 3 + 2] ? 1 : 0;
    }
    Battle::Fleet f;
    bool ok = f.rebuild(ps);
    f.salt = get64(reveal + Battle::SHIPS * 3);
    ok = ok && f.fingerprint() == g.peerPrint;
    for (uint8_t sq = 0; ok && sq < Battle::N * Battle::N; sq++) {
        const uint8_t m = g.chart.mark[sq];
        if ((m == Battle::SPLASH && f.cell[sq]) || ((m == Battle::STRUCK || m == Battle::WRECK) && !f.cell[sq]))
            ok = false;
    }
    g.check = ok ? 1 : 2;
}

ProcessMessage InkHUD::GamesApplet::handleReceived(const meshtastic_MeshPacket &mp)
{
    if (mp.which_payload_variant != meshtastic_MeshPacket_decoded_tag || mp.to != nodeDB->getNodeNum())
        return ProcessMessage::CONTINUE;
    const uint8_t *b = mp.decoded.payload.bytes;
    const uint8_t size = mp.decoded.payload.size;
    if (size < HEADER || b[0] != MAGIC || b[1] != VERSION || (b[3] != BATTLESHIP && b[3] != CHESS_GAME))
        return ProcessMessage::CONTINUE; // Someone else's use of the private port
    load();
    const uint8_t kind = b[2], game = b[3];
    const uint32_t id = get32(b + 4), from = mp.from;
    const uint16_t seq = get16(b + 8);
    const uint8_t *pay = b + HEADER;
    const uint8_t len = size - HEADER;
    const std::string who = peerName(from);

    int8_t slot = slotFor(id);
    if (slot >= 0 && mesh[slot].peer != from)
        return ProcessMessage::STOP;

    if (kind == P_ACK) {
        if (slot >= 0 && seq == mesh[slot].seqOut && !mesh[slot].outAcked) {
            MeshGame &g = mesh[slot];
            g.outAcked = true;
            meshDirty = true;
            if (g.state == MeshGame::OVER && g.outcome == MeshGame::CANCELLED)
                g = MeshGame(); // Our decline arrived: nothing more to keep
            saveMesh();
            redraw();
        }
        return ProcessMessage::STOP;
    }

    if (kind == P_INVITE) {
        if (slot < 0) {
            slot = freeSlot();
            if (slot < 0) { // No room: say no
                uint8_t d[HEADER] = {MAGIC, VERSION, P_DECLINE, game};
                put32(d + 4, id);
                put16(d + 8, 1);
                sendRaw(from, d, HEADER);
                return ProcessMessage::STOP;
            }
            MeshGame &g = mesh[slot];
            g = MeshGame();
            g.state = MeshGame::INVITE_IN;
            g.kind = game;
            g.id = id;
            g.peer = from;
            g.seqIn = seq;
            if (game == BATTLESHIP && len >= 8)
                g.peerPrint = get64(pay);
            meshDirty = true;
            saveMesh();
            tell(who + " invites you to " + gameName(game), slot);
        }
        sendAck(from, game, id, seq);
        return ProcessMessage::STOP;
    }

    if (slot < 0)
        return ProcessMessage::STOP; // A game we don't have (finished and closed): ignore
    MeshGame &g = mesh[slot];
    sendAck(from, game, id, seq);
    if (seq <= g.seqIn)
        return ProcessMessage::STOP; // Already have it: they missed our acknowledgement
    g.seqIn = seq;
    meshDirty = true;

    switch (kind) {
    case P_ACCEPT:
        if (g.state == MeshGame::INVITE_OUT) {
            g.state = MeshGame::PLAYING;
            g.myTurn = true;
            g.outAcked = true;
            if (g.kind == BATTLESHIP && len >= 8)
                g.peerPrint = get64(pay);
            tell(who + " accepted " + gameName(g.kind) + " - your move", slot);
        }
        break;
    case P_DECLINE:
        if (g.state == MeshGame::INVITE_OUT) {
            finish(g, MeshGame::DECLINED);
            g.outAcked = true;
            tell(who + " declined " + gameName(g.kind), slot);
        } else if (g.state == MeshGame::INVITE_IN) {
            g = MeshGame(); // They took the invite back
            redraw();
        }
        break;
    case P_RESIGN:
        if (g.state == MeshGame::PLAYING) {
            finish(g, MeshGame::THEY_RESIGNED);
            g.outAcked = true;
            tell(who + " resigned " + gameName(g.kind) + " - you win", slot);
        }
        break;
    case P_REVEAL:
        if (g.kind == BATTLESHIP && len >= REVEAL_LEN) {
            verifyReveal(g, pay);
            redraw();
        }
        break;
    case P_MOVE:
        if (g.state != MeshGame::PLAYING)
            break;
        g.outAcked = true; // Their move means they have ours
        if (g.kind == CHESS_GAME && len >= 3) {
            const Chess::Move m{pay[0], pay[1], (int8_t)pay[2]};
            if (g.pos.side != -g.myColor || !Chess::isLegal(g.pos, m))
                break; // Out of step: ignore rather than corrupt the board
            Chess::make(g.pos, m);
            g.last = m;
            g.hasLast = true;
            const Chess::Result r = Chess::result(g.pos);
            if (r == Chess::WHITE_MATES || r == Chess::BLACK_MATES) {
                finish(g, MeshGame::LOST);
                tell(who + " checkmated you", slot);
            } else if (r != Chess::PLAYING) {
                finish(g, MeshGame::DRAW);
                tell("Chess with " + who + ": a draw", slot);
            } else {
                g.myTurn = true;
                std::string mv;
                mv += (char)('a' + (m.from & 7));
                mv += (char)('1' + (m.from >> 3));
                mv += '-';
                mv += (char)('a' + (m.to & 7));
                mv += (char)('1' + (m.to >> 3));
                tell(who + " moved " + mv + (Chess::inCheck(g.pos, g.myColor) ? " - check!" : " - your move"), slot);
            }
        } else if (g.kind == BATTLESHIP && len >= 7) {
            // The result of our last shot
            if (pay[0] != Battle::NO_SHOT && g.pendingShot != 0xFF) {
                Battle::ShotResult r;
                r.outcome = (Battle::Outcome)pay[0];
                r.ship = pay[1] < Battle::SHIPS ? pay[1] : 0;
                r.where.x = pay[2];
                r.where.y = pay[3];
                r.where.down = pay[4];
                r.lastShip = pay[5];
                g.chart.record(g.pendingShot, r);
                g.lastMine[0] = r.outcome;
                g.lastMine[1] = r.ship;
                g.pendingShot = 0xFF;
                if (r.lastShip) {
                    if (len >= 7 + REVEAL_LEN)
                        verifyReveal(g, pay + 7);
                    finish(g, MeshGame::WON);
                    uint8_t mine[REVEAL_LEN];
                    putReveal(mine, g.fleet);
                    send(slot, P_REVEAL, mine, sizeof(mine)); // So they can check us too
                    tell("You sank " + who + "'s fleet!", slot);
                    break;
                }
            }
            // Their shot at us
            const uint8_t shot = pay[6];
            if (shot < Battle::N * Battle::N) {
                const Battle::ShotResult r = Battle::receive(g.fleet, shot);
                g.lastTheirs[0] = r.outcome;
                g.lastTheirs[1] = r.ship;
                if (r.lastShip) {
                    finish(g, MeshGame::LOST);
                    uint8_t p[7 + REVEAL_LEN] = {r.outcome, r.ship, r.where.x, r.where.y, r.where.down, 1, 0xFF};
                    putReveal(p + 7, g.fleet);
                    send(slot, P_MOVE, p, sizeof(p));
                    tell(who + " sank your fleet", slot);
                    break;
                }
                g.owed = r;
                g.myTurn = true;
                const char *what = r.outcome == Battle::MISS ? "missed" : r.outcome == Battle::HIT ? "hit you" : "sank a ship";
                tell(who + " fired and " + what + " - your turn", slot);
            }
        }
        break;
    default:
        break;
    }
    saveMesh();
    return ProcessMessage::STOP;
}

// ------------------------------------------------------------------ Background work

int32_t InkHUD::GamesApplet::runOnce()
{
    if (aiPending) {
        chessAiMove();
        return aiPending ? 50 : 10 * 1000UL;
    }
    // Resend what hasn't been acknowledged
    const uint32_t now = millis();
    for (uint8_t i = 0; i < MAX_MESH; i++) {
        MeshGame &g = mesh[i];
        if (g.state == MeshGame::FREE || g.outAcked || !g.outLen || (int32_t)(now - nextResend[i]) < 0)
            continue;
        if (g.resends >= MAX_RESENDS) {
            g.outAcked = true; // About a day and a half without an answer: stop
            meshDirty = true;
            continue;
        }
        sendRaw(g.peer, g.out, g.outLen);
        g.resends++;
        nextResend[i] = now + resendDelay(g.resends);
        meshDirty = true;
    }
    saveMesh();
    return 10 * 1000UL;
}

#endif
