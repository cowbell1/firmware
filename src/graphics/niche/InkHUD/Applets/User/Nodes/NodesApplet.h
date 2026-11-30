#ifdef MESHTASTIC_INCLUDE_INKHUD

/*

All known nodes (or only friends), most recently heard first.
Type on the keyboard to search by name. Tap a node for its actions (message, friend, track, hardware).
Most of the drawing is done by the InkHUD::NodeListApplet base class.

*/

#pragma once

#include "configuration.h"

#include "graphics/niche/InkHUD/Applets/Bases/NodeList/NodeListApplet.h"

namespace NicheGraphics::InkHUD
{

class NodesApplet : public NodeListApplet
{
  public:
    explicit NodesApplet(bool friendsOnly) : NodeListApplet(friendsOnly ? "FriendsApplet" : "NodesApplet"), friendsOnly(friendsOnly)
    {
    }

    void onActivate() override;
    void onDeactivate() override;
    void onForeground() override;
    bool onKeyChar(char c) override;
    bool onTouchPoint(uint16_t x, uint16_t y, bool longPress) override;

  protected:
    void handleParsed(CardInfo c) override;
    std::string getHeaderText() override;

  private:
    void rebuild();                          // Refill the list from the node database, applying the search
    bool matches(uint32_t nodeNum);          // Name contains the search text (and is a friend, if friends only)

    const bool friendsOnly;
    std::string query;                       // Search text typed so far
    std::vector<CardInfo> latest;            // Live signal info heard since boot, by node
};

} // namespace NicheGraphics::InkHUD

#endif
