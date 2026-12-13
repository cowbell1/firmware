#pragma once

#include "configuration.h"

#ifdef MESHTASTIC_INCLUDE_INKHUD

#include "graphics/eink/Drivers/GDEQ031T10.h"
#include "graphics/niche/Drivers/Backlight/LatchingBacklight.h"
#include "graphics/niche/InkHUD/InkHUD.h"
#include "graphics/niche/Inputs/TwoButton.h"
// Applets
#include "graphics/niche/InkHUD/Applets/Bases/Map/SDMapTiles.h"
#include "graphics/niche/InkHUD/Applets/User/AllMessage/AllMessageApplet.h"
#include "graphics/niche/InkHUD/Applets/User/Conversations/ConversationsApplet.h"
#include "graphics/niche/InkHUD/Applets/User/FavoritesMap/FavoritesMapApplet.h"
#include "graphics/niche/InkHUD/Applets/User/Games/GamesApplet.h"
#include "graphics/niche/InkHUD/Applets/User/Heard/HeardApplet.h"
#include "graphics/niche/InkHUD/Applets/User/Home/HomeApplet.h"
#include "graphics/niche/InkHUD/Applets/User/Nodes/NodesApplet.h"
#include "graphics/niche/InkHUD/Applets/User/Positions/PositionsApplet.h"
#include "graphics/niche/InkHUD/Applets/User/RecentsList/RecentsListApplet.h"
#include "graphics/niche/InkHUD/Applets/User/ThreadedMessage/ThreadedMessageApplet.h"
#include "graphics/niche/InkHUD/Applets/User/Waypoints/WaypointListApplet.h"

void setupNicheGraphics()
{
    using namespace NicheGraphics;

    // Display, radio and SD share the default SPI bus and spiLock.
    auto *driver = new Drivers::GDEQ031T10;
    driver->begin(&SPI, PIN_EINK_DC, PIN_EINK_CS, PIN_EINK_BUSY, tDeckProIsV11() ? 16 : PIN_EINK_RES);
    InkHUD::SDMapTiles::preload();

    auto *inkhud = InkHUD::InkHUD::getInstance();
    inkhud->setDriver(driver);
    inkhud->setDisplayResilience(7, 1.5);
    // Larger, bold type than the InkHUD defaults: easier to read on the 3.1" panel
    InkHUD::Applet::fontLarge = FREESANSBOLD_18PT_WIN1252;
    InkHUD::Applet::fontMedium = FREESANSBOLD_12PT_WIN1252;
    InkHUD::Applet::fontSmall = FREESANSBOLD_9PT_WIN1252;
    auto &settings = inkhud->persistence->settings;
    inkhud->sideInset = 4; // The panel's outermost columns sit under the bezel
    // One full-screen panel: no split layouts (removes the "Layout" menu item)
    settings.userTiles.maxCount = 1;
    settings.userTiles.count = 1;
    settings.rotation = 0;
    settings.optionalFeatures.batteryIcon = true;
    settings.optionalMenuItems.backlight = false;
    if (tDeckProIsV11())
        Drivers::LatchingBacklight::getInstance()->setPin(45);
    settings.joystick.enabled = false;
    inkhud->setTouchEnabledProvider([]() { return true; });

    inkhud->addApplet("All Messages", new InkHUD::AllMessageApplet, false,
                      false); // Not Active, not autoshown
    inkhud->addApplet("DMs", new InkHUD::ConversationsApplet, true,
                      true); // Activated, Autoshown
    inkhud->addApplet("Channel 0", new InkHUD::ThreadedMessageApplet(0), true,
                      true); // Activated, Autoshown
    inkhud->addApplet("Channel 1", new InkHUD::ThreadedMessageApplet(1), false,
                      false); // Not Active, not autoshown
    inkhud->addApplet("Positions", new InkHUD::PositionsApplet, true,
                      false); // Activated, not autoshown
    inkhud->addApplet("Waypoints", new InkHUD::WaypointListApplet, false,
                      false); // Not Active, not autoshown
    inkhud->addApplet("Recents List", new InkHUD::RecentsListApplet, true,
                      false); // Activated, not autoshown
    inkhud->addApplet("Heard", new InkHUD::HeardApplet, true, false,
                      0); // Activated, not autoshown, default on tile 0
    inkhud->addApplet("Nodes", new InkHUD::NodesApplet(false), true,
                      false); // Activated, not autoshown. All nodes, searchable
    inkhud->addApplet("Friends", new InkHUD::NodesApplet(true), true,
                      false); // Activated, not autoshown. Favorites only
    inkhud->addApplet("Home", new InkHUD::HomeApplet, true,
                      false); // Activated, not autoshown. Opened at boot, and by the nav bar's home button
    inkhud->addApplet("Favorites Map", new InkHUD::FavoritesMapApplet, false,
                      false); // Not Active, not autoshown
    inkhud->addApplet("Games", new InkHUD::GamesApplet, true,
                      false); // Activated, not autoshown. Opened from the home screen

    inkhud->begin();
    // Saved settings from older firmware don't know the Nodes, Friends and Games screens yet: switch them on
    for (uint8_t i = 0; i < inkhud->userApplets.size(); i++) {
        InkHUD::Applet *a = inkhud->userApplets.at(i);
        if (a && (strcmp(a->name, "Nodes") == 0 || strcmp(a->name, "Friends") == 0 || strcmp(a->name, "Home") == 0 ||
                  strcmp(a->name, "Games") == 0) &&
            !a->isActive()) {
            settings.userApplets.active[i] = true;
            a->activate();
        }
    }
    // Start on the home screen
    for (uint8_t i = 0; i < inkhud->userApplets.size(); i++)
        if (strcmp(inkhud->userApplets.at(i)->name, "Home") == 0)
            inkhud->showApplet(i);
    settings.optionalMenuItems.backlight = false;
    settings.joystick.enabled = false;
    settings.joystick.alignment = (4 - settings.rotation) % 4;

    auto *buttons = Inputs::TwoButton::getInstance();
    buttons->setWiring(0, BUTTON_PIN);
    buttons->setHandlerShortPress(0, [inkhud]() { inkhud->shortpress(); });
    buttons->setHandlerLongPress(0, [inkhud]() { inkhud->longpress(); });
    buttons->start();
}

#elif defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS)

#include "graphics/BaseUIEInkDisplay.h"
#include "graphics/eink/Panels/GDEQ031T10.h"

class TDeckProPanel : public NicheGraphics::Panels::GDEQ031T10
{
  protected:
    // The panel shares the default SPI bus (and spiLock) with the radio and SD card, already started by setup()
    SPIClass *beginSpi() override { return &SPI; }
};

void setupNicheGraphics() {}

NicheGraphics::BaseUIEInkDisplay *setupNicheGraphicsBaseUI()
{
    auto *panel = new TDeckProPanel();
    auto *display = new NicheGraphics::BaseUIEInkDisplay(panel->create(), panel->rotation());
    // Typing pushes a frame per keystroke: allow more FAST refreshes between FULLs than the default
    display->setDisplayResilience(15);
    return display;
}

#endif
