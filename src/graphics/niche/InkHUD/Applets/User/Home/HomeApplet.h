#ifdef MESHTASTIC_INCLUDE_INKHUD

/*

Home screen: status strip (clock, GPS, nodes online), a grid of large buttons for the main screens,
and our own position along the bottom.

*/

#pragma once

#include "configuration.h"

#include "concurrency/OSThread.h"
#include "graphics/niche/InkHUD/Applet.h"

#include <string>
#include <vector>

namespace NicheGraphics::InkHUD
{

class HomeApplet : public Applet, public concurrency::OSThread
{
  public:
    HomeApplet();

    void onRender(bool full) override;
    void onForeground() override;
    bool onTouchPoint(uint16_t x, uint16_t y, bool longPress) override;

  protected:
#ifdef ARCH_ESP32
    static const char *unexpectedRestartReason();
    std::vector<std::string> crashReport(); // Lines for the crash detail screen
    void renderCrashReport();
    bool showingCrash = false;
    struct CrashInfo {
        bool valid = false;
        int32_t core = 0;
        uint32_t pc = 0;
        uint32_t len = 0;
        uint32_t corrupt = 0;
        uint32_t bt[12] = {};
        char reason[44] = {};
    };
    static CrashInfo lastCrash; // From the panic handler, on the run before this one
#endif
    int32_t runOnce() override;

  private:
    struct Button {
        const char *label;
        const char *target; // User applet name, or nullptr for the menu / app grid
        const char *icon;   // Applet name whose icon to use ("Menu" = drawn bars)
    };
    static const Button buttons[8];
    static constexpr uint8_t COLS = 2;
    static constexpr uint8_t ROWS = 4;

    uint16_t statusH();
    uint16_t footerH();
    std::string badgeFor(uint8_t i);
    void open(uint8_t i);
};

} // namespace NicheGraphics::InkHUD

#endif
