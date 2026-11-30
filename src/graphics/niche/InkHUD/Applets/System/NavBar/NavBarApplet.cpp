#ifdef MESHTASTIC_INCLUDE_INKHUD

#include "./NavBarApplet.h"

#include "graphics/niche/InkHUD/AppletIcon.h"
#include "graphics/niche/InkHUD/Applets/System/AppSwitcher/AppSwitcherApplet.h"
#include "graphics/niche/InkHUD/InkHUD.h"
#include "graphics/niche/InkHUD/Tile.h"

#include <cstring>

using namespace NicheGraphics;

InkHUD::NavBarApplet::NavBarApplet()
{
    alwaysRender = true;
}

// The user applet each button opens (by the name passed to InkHUD::addApplet)
const char *InkHUD::NavBarApplet::appletFor(Action a) const
{
    switch (a) {
    case Action::CHAT:
        return "Channel 0";
    case Action::DMS:
        return "DMs";
    case Action::NODES:
        return "Nodes";
    case Action::MAP:
        return "Positions";
    default:
        return nullptr;
    }
}

bool InkHUD::NavBarApplet::isCurrent(Action a) const
{
    const char *target = appletFor(a);
    if (!target)
        return a == Action::HOME ? inkhud->getSystemApplet("AppSwitcher")->isForeground()
                                 : inkhud->getSystemApplet("Menu")->isForeground();
    for (Applet *ua : inkhud->userApplets)
        if (ua && ua->name && strcmp(ua->name, target) == 0)
            return ua->isForeground();
    return false;
}

// Hidden (and inert) under full-screen system screens, and while touch is off
bool InkHUD::NavBarApplet::blocked() const
{
    if (!inkhud->isTouchEnabled())
        return true;
    for (SystemApplet *sa : inkhud->systemApplets)
        if (sa != this && sa->lockRendering && sa->isForeground())
            return true;
    return false;
}

// Close the menu or app grid before navigating somewhere else
void InkHUD::NavBarApplet::closeOverlays()
{
    for (const char *name : {"Menu", "AppSwitcher"}) {
        SystemApplet *sa = inkhud->getSystemApplet(name);
        if (sa && sa->isForeground())
            sa->onExitShort();
    }
}

void InkHUD::NavBarApplet::perform(Action a)
{
    const bool wasOpen = isCurrent(a);
    closeOverlays();

    if (a == Action::HOME) {
        if (!wasOpen)
            inkhud->openAppSwitcher();
        return;
    }
    if (a == Action::MENU) {
        if (!wasOpen)
            inkhud->openMenu();
        return;
    }

    const char *target = appletFor(a);
    for (uint8_t i = 0; i < inkhud->userApplets.size(); i++) {
        Applet *ua = inkhud->userApplets.at(i);
        if (ua && ua->name && strcmp(ua->name, target) == 0) {
            if (!ua->isActive()) {
                inkhud->persistence->settings.userApplets.active[i] = true;
                ua->activate();
            }
            inkhud->showApplet(i);
            return;
        }
    }
}

void InkHUD::NavBarApplet::onRender(bool full)
{
    (void)full;
    if (blocked())
        return;

    fillRect(0, 0, width(), height(), WHITE);
    drawLine(0, 0, width() - 1, 0, BLACK);
    drawLine(0, 1, width() - 1, 1, BLACK);

    const uint16_t slotW = width() / BUTTON_COUNT;
    const uint16_t icon = height() - 12;

    for (uint8_t i = 0; i < BUTTON_COUNT; i++) {
        const Action a = (Action)i;
        const int16_t slotL = i * slotW;
        const int16_t iconL = slotL + (slotW - icon) / 2;
        const int16_t iconT = 7;
        const bool current = isCurrent(a);

        // The current screen's button is shown inverted (white on black)
        if (current)
            fillRoundRect(slotL + 2, 4, slotW - 4, height() - 6, 5, BLACK);
        const uint16_t ink = current ? WHITE : BLACK;

        if (a == Action::MENU) {
            // Three-bar "hamburger"
            const int16_t barW = icon - 8, barH = 3, barL = iconL + 4;
            for (uint8_t b = 0; b < 3; b++)
                fillRect(barL, iconT + 5 + b * ((icon - 10) / 2) - 1, barW, barH, ink);
        } else {
            const char *name = a == Action::HOME ? "Apps" : appletFor(a);
            drawIconBitmapScaled(this, appletIconForName(name), iconL, iconT, icon, ink);
        }
    }
}

bool InkHUD::NavBarApplet::onTouchPoint(uint16_t x, uint16_t y, bool longPress)
{
    (void)longPress;
    Tile *t = getTile();
    if (!t || blocked())
        return false;
    if (x < t->getLeft() || x >= t->getLeft() + t->getWidth() || y < t->getTop() || y >= t->getTop() + t->getHeight())
        return false;

    const uint8_t i = (x - t->getLeft()) / (t->getWidth() / BUTTON_COUNT);
    if (i < BUTTON_COUNT)
        perform((Action)i);
    return true;
}

#endif
