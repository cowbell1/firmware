#ifdef MESHTASTIC_INCLUDE_INKHUD

#include "./ConversationsApplet.h"

#include "graphics/niche/InkHUD/Applets/System/Menu/MenuApplet.h"
#include "mesh/NodeDB.h"

#include <algorithm>

using namespace NicheGraphics;

void InkHUD::ConversationsApplet::onActivate()
{
    textMessageObserver.observe(textMessageModule);
    setInputsSubscribed(NAV_UP | NAV_DOWN, true);
}

void InkHUD::ConversationsApplet::onDeactivate()
{
    textMessageObserver.unobserve(textMessageModule);
    setInputsSubscribed(NAV_UP | NAV_DOWN, false);
}

int InkHUD::ConversationsApplet::onReceiveTextMessage(const meshtastic_MeshPacket *p)
{
    if (!isActive() || isBroadcast(p->to))
        return 0;

    // A new message is seen at the bottom of its thread, not hidden behind scrolled-back ones
    if (peer == 0 || peer == getFrom(p))
        scrollOffset = 0;
    requestUpdate();
    if (getFrom(p) != nodeDB->getNodeNum())
        requestAutoshow();
    return 0;
}

NodeNum InkHUD::ConversationsApplet::peerOf(const StoredMessage &m)
{
    return (m.sender == nodeDB->getNodeNum()) ? m.dest : m.sender;
}

std::vector<InkHUD::ConversationsApplet::Conversation> InkHUD::ConversationsApplet::listConversations()
{
    std::vector<Conversation> out;
    const auto &all = messageStore.getLiveMessages();
    for (int i = (int)all.size() - 1; i >= 0; i--) { // Newest first
        const StoredMessage &m = all.at(i);
        if (m.type != MessageType::DM_TO_US || !messageStore.isMessageVisible(m))
            continue;
        const NodeNum who = peerOf(m);
        auto it = std::find_if(out.begin(), out.end(), [who](const Conversation &c) { return c.peer == who; });
        if (it == out.end())
            out.push_back({who, i, 1});
        else
            it->count++;
    }
    return out;
}

std::string InkHUD::ConversationsApplet::peerName(NodeNum num, bool withLongName)
{
    meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(num);
    if (!node)
        return hexifyNodeNum(num);
    std::string name = parseShortName(node);
    if (withLongName && nodeInfoLiteHasUser(node) && node->long_name[0])
        name += "  " + parse(node->long_name);
    return name;
}

std::string InkHUD::ConversationsApplet::fitText(std::string text, uint16_t maxW)
{
    if (getTextWidth(text) <= maxW)
        return text;
    const uint16_t dotsW = getTextWidth("...");
    while (!text.empty() && getTextWidth(text) + dotsW > maxW)
        text.pop_back();
    return text + "...";
}

uint16_t InkHUD::ConversationsApplet::rowHeight()
{
    return fontMedium.lineHeight() + fontSmall.lineHeight() + 10;
}

uint16_t InkHUD::ConversationsApplet::replyBarHeight()
{
    return fontSmall.lineHeight() + 10;
}

void InkHUD::ConversationsApplet::onRender(bool full)
{
    (void)full;
    if (peer)
        renderThread();
    else
        renderList();
}

void InkHUD::ConversationsApplet::renderList()
{
    const std::vector<Conversation> convos = listConversations();
    setFont(fontSmall);
    drawHeader("Direct messages");
    const int16_t top = getHeaderHeight() + 2;

    if (convos.empty()) {
        scrollLimit = 0;
        setFont(fontMedium);
        printAt(X(0.5), Y(0.4), "No messages yet", CENTER, MIDDLE);
        setFont(fontSmall);
        printAt(X(0.5), Y(0.4) + fontMedium.lineHeight(), "Tap a node in Nodes,", CENTER, MIDDLE);
        printAt(X(0.5), Y(0.4) + fontMedium.lineHeight() + fontSmall.lineHeight(), "then Message", CENTER, MIDDLE);
        return;
    }

    const uint16_t rowH = rowHeight();
    const size_t perPage = std::max<int>(1, (height() - top) / rowH); // Whole rows only
    listPerPage = perPage;
    scrollLimit = convos.size() > perPage ? convos.size() - perPage : 0;
    scrollOffset = std::min(scrollOffset, scrollLimit);

    const auto &all = messageStore.getLiveMessages();
    for (size_t r = 0; r < perPage && scrollOffset + r < convos.size(); r++) {
        const Conversation &c = convos.at(scrollOffset + r);
        const StoredMessage &last = all.at(c.lastIndex);
        const int16_t y = top + r * rowH;

        // Line 1: who, and when
        setFont(fontSmall);
        const std::string when = getTimeString(last.timestamp);
        const uint16_t whenW = when.empty() ? 0 : getTextWidth(when) + 6;
        if (!when.empty())
            printAt(width() - 1, y + 4, when, RIGHT, TOP);
        setFont(fontMedium);
        printAt(2, y + 3, fitText(peerName(c.peer, true), width() - 4 - whenW), LEFT, TOP);

        // Line 2: the newest message
        setFont(fontSmall);
        std::string text = parse(std::string(MessageStore::getText(last)));
        if (last.sender == nodeDB->getNodeNum())
            text = "You: " + text;
        printAt(2, y + 5 + fontMedium.lineHeight(), fitText(text, width() - 4), LEFT, TOP);

        for (int16_t x = 0; x < width(); x += 2)
            drawPixel(x, y + rowH - 2, BLACK);
    }

    drawScrollHints(scrollOffset > 0, scrollOffset < scrollLimit);
}

void InkHUD::ConversationsApplet::renderThread()
{
    // Header: tap it to go back
    setFont(fontSmall);
    drawHeader(fitText("< " + peerName(peer, true), width() - 70)); // Leave room for the battery
    const int16_t dividerY = getHeaderHeight() - 1;

    // Reply bar along the bottom
    const uint16_t barH = replyBarHeight();
    const int16_t barT = height() - barH;
    setFont(fontSmall);
    drawRoundRect(1, barT + 2, width() - 2, barH - 3, 5, BLACK);
    drawRoundRect(2, barT + 3, width() - 4, barH - 5, 4, BLACK);
    printAt(10, barT + 2 + (barH - 3) / 2, "Type to reply...", LEFT, MIDDLE);

    // Messages, newest at the bottom
    setCrop(0, dividerY + 2, width(), barT - (dividerY + 2));
    constexpr uint16_t padW = 2;
    constexpr int16_t msgL = padW;
    const int16_t msgR = (width() - 1) - padW;
    const uint16_t msgW = (msgR - msgL) + 1;
    int16_t msgB = barT - 3;

    const auto &all = messageStore.getLiveMessages();
    size_t total = 0;
    for (const StoredMessage &m : all)
        if (m.type == MessageType::DM_TO_US && peerOf(m) == peer)
            total++;
    scrollLimit = total ? total - 1 : 0;
    scrollOffset = std::min(scrollOffset, scrollLimit);

    size_t skipped = 0, drawn = 0;
    int16_t contentTop = msgB;
    for (int i = (int)all.size() - 1; i >= 0 && msgB >= 0 - (int16_t)fontSmall.lineHeight(); i--) {
        const StoredMessage &m = all.at(i);
        if (m.type != MessageType::DM_TO_US || peerOf(m) != peer)
            continue;
        if (skipped < scrollOffset) {
            skipped++;
            continue;
        }
        drawn++;

        const bool outgoing = (m.sender == nodeDB->getNodeNum());
        const std::string body = parse(std::string(MessageStore::getText(m)));
        const int16_t dotsB = msgB;

        setFont(fontSmall);
        const uint16_t bodyH = getWrappedTextHeight(msgL, msgW, body);
        const int16_t bodyT = msgB - bodyH;
        if (outgoing && getTextWidth(body) < msgW)
            printAt(msgR, bodyT, body, RIGHT);
        else
            printWrapped(msgL, bodyT, msgW, body);
        msgB -= bodyH;
        msgB -= fontSmall.lineHeight() * 0.2;

        std::string info = outgoing ? "Me" : peerName(peer, false);
        const std::string when = getTimeString(m.timestamp);
        if (!when.empty())
            info += " - " + when;
        printAt(outgoing ? msgR : msgL, msgB, info, outgoing ? RIGHT : LEFT, BOTTOM);
        const int16_t divL = outgoing ? msgR - getTextWidth(info) - fontSmall.lineHeight() / 2 : msgL;
        const int16_t divR = outgoing ? msgR : msgL + getTextWidth(info) + fontSmall.lineHeight() / 2;
        for (int16_t x = divL; x <= divR; x += 2)
            drawPixel(x, msgB, BLACK);

        msgB -= fontSmall.lineHeight();
        contentTop = msgB;
        for (int16_t y = msgB; y < dotsB; y++)
            drawPixel(outgoing ? width() - 1 : 0, y, BLACK);
        msgB -= fontSmall.lineHeight() * 0.5;
    }

    hatchRegion(0, dividerY + 1, width(), fontSmall.lineHeight() / 3, 2, WHITE);
    resetCrop();
    const bool cutOff = drawn > 0 && contentTop < dividerY + 2;
    drawScrollHints((scrollOffset + 1 < total) && (total > scrollOffset + drawn || cutOff), scrollOffset > 0);
}

void InkHUD::ConversationsApplet::openCompose(char first)
{
    auto *menu = static_cast<MenuApplet *>(inkhud->getSystemApplet("Menu"));
    if (!menu || !getTile() || !peer)
        return;
    scrollOffset = 0; // Our reply shows at the bottom
    menu->compose(getTile(), peer, 0, "To: " + peerName(peer, false), first);
}

void InkHUD::ConversationsApplet::scrollBy(int delta)
{
    const int next = std::clamp<int>((int)scrollOffset + delta, 0, (int)scrollLimit);
    if ((size_t)next == scrollOffset)
        return;
    scrollOffset = (size_t)next;
    requestUpdate(Drivers::EInk::UpdateTypes::FAST);
}

// Thread: swipe up for older messages. List: swipe to page through conversations
void InkHUD::ConversationsApplet::onNavUp()
{
    scrollBy(peer ? 1 : -(int)listPerPage);
}

void InkHUD::ConversationsApplet::onNavDown()
{
    scrollBy(peer ? -1 : (int)listPerPage);
}

bool InkHUD::ConversationsApplet::onKeyChar(char c)
{
    if (!peer)
        return false;
    if (c == 0x1B || c == '\b') { // Cancel or backspace: back to the list
        peer = 0;
        scrollOffset = 0;
        requestUpdate(Drivers::EInk::UpdateTypes::FAST);
        return true;
    }
    if (c >= 0x20 && c < 0x7F) {
        openCompose(c);
        return true;
    }
    return false;
}

bool InkHUD::ConversationsApplet::onTouchPoint(uint16_t x, uint16_t y, bool longPress)
{
    (void)x;
    (void)longPress;
    Tile *t = getTile();
    if (!t || y < t->getTop())
        return false;
    const int16_t localY = (int16_t)y - t->getTop();

    if (peer) {
        if (localY < (int16_t)getHeaderHeight()) { // Header: back to the list
            peer = 0;
            scrollOffset = 0;
            requestUpdate(Drivers::EInk::UpdateTypes::FAST);
            return true;
        }
        if (localY >= (int16_t)(height() - replyBarHeight())) {
            openCompose(0);
            return true;
        }
        return false;
    }

    const int16_t rowsTop = getHeaderHeight() + 2;
    if (localY < rowsTop)
        return false;
    const std::vector<Conversation> convos = listConversations();
    const size_t i = scrollOffset + (localY - rowsTop) / rowHeight();
    if (i >= convos.size())
        return false;
    peer = convos.at(i).peer;
    scrollOffset = 0;
    requestUpdate(Drivers::EInk::UpdateTypes::FAST);
    return true;
}

// While this screen is up, a DM shows here instead of as a pop-up
bool InkHUD::ConversationsApplet::approveNotification(Notification &n)
{
    if (n.type == Notification::Type::NOTIFICATION_MESSAGE_DIRECT && (peer == 0 || n.getSender() == peer))
        return false;
    return true;
}

#endif
