#ifdef MESHTASTIC_INCLUDE_INKHUD

/*

    Bottom-edge navigation bar for touch devices.
    Always-visible buttons: Home (app grid), channel chat, DMs, nodes, map, menu.

*/

#pragma once

#include "configuration.h"

#include "graphics/niche/InkHUD/SystemApplet.h"

namespace NicheGraphics::InkHUD
{

class NavBarApplet : public SystemApplet
{
  public:
    NavBarApplet();

    void onRender(bool full) override;
    bool onTouchPoint(uint16_t x, uint16_t y, bool longPress) override;

    static constexpr uint16_t HEIGHT = 40;

  private:
    enum class Action : uint8_t { HOME, CHAT, DMS, NODES, MAP, MENU };
    static constexpr uint8_t BUTTON_COUNT = 6;

    const char *appletFor(Action a) const;
    bool isCurrent(Action a) const;
    bool blocked() const;
    void closeOverlays();
    void perform(Action a);
};

} // namespace NicheGraphics::InkHUD

#endif
