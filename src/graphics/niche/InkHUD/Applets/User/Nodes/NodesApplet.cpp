#ifdef MESHTASTIC_INCLUDE_INKHUD

#include "./NodesApplet.h"

#include "NodeDB.h"
#include "graphics/niche/InkHUD/Tile.h"

#include <algorithm>
#include <cctype>

using namespace NicheGraphics;

static constexpr size_t MAX_LIST = 200; // Plenty for a local mesh, and bounded for memory
static constexpr size_t MAX_QUERY = 12;

static std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return (char)std::tolower(ch); });
    return s;
}

void InkHUD::NodesApplet::onActivate()
{
    rebuild();
}

void InkHUD::NodesApplet::onDeactivate()
{
    cards.clear();
    latest.clear();
}

// Fresh list each time the screen is opened
void InkHUD::NodesApplet::onForeground()
{
    rebuild();
}

bool InkHUD::NodesApplet::matches(uint32_t nodeNum)
{
    meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(nodeNum);
    if (!node)
        return false;
    if (friendsOnly && !nodeInfoLiteIsFavorite(node))
        return false;
    if (query.empty())
        return true;
    if (!nodeInfoLiteHasUser(node))
        return lower(hexifyNodeNum(nodeNum)).find(query) != std::string::npos;
    return lower(node->short_name).find(query) != std::string::npos || lower(node->long_name).find(query) != std::string::npos;
}

void InkHUD::NodesApplet::rebuild()
{
    std::vector<meshtastic_NodeInfoLite *> ordered;
    for (size_t i = 0; i < nodeDB->getNumMeshNodes(); i++) {
        meshtastic_NodeInfoLite *n = nodeDB->getMeshNodeByIndex(i);
        if (n && n->num != 0 && n->num != nodeDB->getNodeNum() && matches(n->num))
            ordered.push_back(n);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const meshtastic_NodeInfoLite *a, const meshtastic_NodeInfoLite *b) { return a->last_heard > b->last_heard; });
    if (ordered.size() > MAX_LIST)
        ordered.resize(MAX_LIST);

    cards.clear();
    for (const meshtastic_NodeInfoLite *n : ordered) {
        CardInfo c;
        c.nodeNum = n->num;
        if (n->has_hops_away)
            c.hopsAway = n->hops_away;
        for (const CardInfo &l : latest)
            if (l.nodeNum == n->num)
                c.signal = l.signal; // Signal is only known for nodes heard since boot
        cards.push_back(c);
    }
    resetScroll();
    requestUpdate();
}

// Heard a node: remember its signal, move it to the top
void InkHUD::NodesApplet::handleParsed(CardInfo c)
{
    latest.erase(std::remove_if(latest.begin(), latest.end(), [&](const CardInfo &l) { return l.nodeNum == c.nodeNum; }),
                 latest.end());
    latest.push_back(c);
    if (latest.size() > 32)
        latest.erase(latest.begin());

    if (!matches(c.nodeNum))
        return;
    for (auto it = cards.begin(); it != cards.end(); ++it) {
        if (it->nodeNum == c.nodeNum) {
            cards.erase(it);
            break;
        }
    }
    cards.push_front(c);
    if (cards.size() > MAX_LIST)
        cards.pop_back();
    if (isForeground())
        requestUpdate();
}

// Typing filters the list by name. Backspace deletes, Alt+Q (cancel) clears.
bool InkHUD::NodesApplet::onKeyChar(char c)
{
    if (c == '\b') {
        if (query.empty())
            return false; // Nothing to delete: let backspace do its usual job
        query.pop_back();
    } else if (c == 0x1B) {
        if (query.empty())
            return false;
        query.clear();
    } else if (c >= 0x20 && c < 0x7F) {
        if (query.size() >= MAX_QUERY)
            return true;
        if (query.empty() && c == ' ')
            return true;
        query += (char)std::tolower((unsigned char)c);
    } else
        return false;

    rebuild();
    requestUpdate(Drivers::EInk::UpdateTypes::FAST);
    return true;
}

// Long-press a node to add it to friends (or take it off)
bool InkHUD::NodesApplet::onTouchPoint(uint16_t x, uint16_t y, bool longPress)
{
    (void)x;
    if (!longPress)
        return false;
    const int16_t i = cardIndexAt(y);
    if (i < 0)
        return false;
    const uint32_t num = cards.at(i).nodeNum;
    nodeDB->set_favorite(!nodeDB->isFavorite(num), num);
    if (friendsOnly)
        rebuild();
    requestUpdate(Drivers::EInk::UpdateTypes::FAST);
    return true;
}

std::string InkHUD::NodesApplet::getHeaderText()
{
    if (!query.empty())
        return "Search: " + query + "_ (" + to_string(cards.size()) + ")";
    std::string text = friendsOnly ? "Friends: " : "Nodes: ";
    text += to_string(cards.size());
    if (friendsOnly && cards.empty())
        text += " - hold a node to add";
    else if (!friendsOnly)
        text += " - type to search";
    return text;
}

#endif
