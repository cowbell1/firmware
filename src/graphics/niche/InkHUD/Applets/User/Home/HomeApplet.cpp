#ifdef MESHTASTIC_INCLUDE_INKHUD

#include "./HomeApplet.h"

#include "GPSStatus.h"
#include "NodeDB.h"
#include "gps/RTC.h"
#include "graphics/niche/InkHUD/AppletIcon.h"
#include "graphics/niche/InkHUD/Applets/System/AppSwitcher/AppSwitcherApplet.h"
#include "graphics/niche/InkHUD/InkHUD.h"
#include "graphics/niche/InkHUD/Tile.h"
#include "main.h"

#include <cmath>
#include <cstring>
#ifdef ARCH_ESP32
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp32-hal.h>
#include <esp_attr.h>
#endif

using namespace NicheGraphics;

const InkHUD::HomeApplet::Button InkHUD::HomeApplet::buttons[8] = {
    {"Chat", "Channel 0", "Channel 0"}, {"DMs", "DMs", "DMs"},
    {"Nodes", "Nodes", "Nodes"},            {"Friends", "Friends", "Friends"},
    {"Map", "Positions", "Positions"},      {"Recent", "Recents List", "Recents List"},
    {"Apps", nullptr, "Apps"},              {"Menu", nullptr, "Menu"},
};

#ifdef ARCH_ESP32
// Where the last crash or hang happened. The panic handler writes it to memory that survives the restart
// (the prebuilt ESP-IDF libraries have core dumps switched off); Home shows it on the crash report screen
namespace
{
constexpr uint32_t CRASH_MAGIC = 0xC0A5D0D1;
struct CrashRecord {
    uint32_t magic;
    int32_t core;
    uint32_t pc;
    uint32_t len;
    uint32_t corrupt;
    uint32_t bt[12];
    char reason[44];
};
RTC_NOINIT_ATTR CrashRecord crashRecord;

void IRAM_ATTR onPanic(arduino_panic_info_t *info, void *)
{
    crashRecord.core = info->core;
    crashRecord.pc = (uint32_t)info->pc;
    crashRecord.len = info->backtrace_len < 12 ? info->backtrace_len : 12;
    for (uint32_t i = 0; i < crashRecord.len; i++)
        crashRecord.bt[i] = info->backtrace[i];
    crashRecord.corrupt = info->backtrace_corrupt || info->backtrace_continues;
    uint32_t i = 0;
    for (const char *r = info->reason; r && *r && i < sizeof(crashRecord.reason) - 1; r++)
        crashRecord.reason[i++] = *r;
    crashRecord.reason[i] = 0;
    crashRecord.magic = CRASH_MAGIC;
}
} // namespace

InkHUD::HomeApplet::CrashInfo InkHUD::HomeApplet::lastCrash;
#endif

InkHUD::HomeApplet::HomeApplet() : concurrency::OSThread("HomeApplet")
{
    OSThread::setIntervalFromNow(60 * 1000UL);
#ifdef ARCH_ESP32
    // Take the record from the previous run (once), then arm the handler for this one
    if (crashRecord.magic == CRASH_MAGIC && crashRecord.len <= 12) {
        lastCrash.valid = true;
        lastCrash.core = crashRecord.core;
        lastCrash.pc = crashRecord.pc;
        lastCrash.len = crashRecord.len;
        lastCrash.corrupt = crashRecord.corrupt;
        memcpy(lastCrash.bt, crashRecord.bt, sizeof(lastCrash.bt));
        memcpy(lastCrash.reason, crashRecord.reason, sizeof(lastCrash.reason));
        lastCrash.reason[sizeof(lastCrash.reason) - 1] = 0;
    }
    crashRecord.magic = 0;
    set_arduino_panic_handler(onPanic, nullptr);
#endif
}

// Once a minute: keep the clock and counts current while the home screen is up
int32_t InkHUD::HomeApplet::runOnce()
{
    if (isActive() && isForeground())
        requestUpdate(Drivers::EInk::UpdateTypes::FAST);
    return 60 * 1000UL;
}

void InkHUD::HomeApplet::onForeground()
{
#ifdef ARCH_ESP32
    showingCrash = false;
#endif
    requestUpdate();
}

uint16_t InkHUD::HomeApplet::statusH()
{
    return fontMedium.lineHeight() + fontSmall.lineHeight() + 8;
}

uint16_t InkHUD::HomeApplet::footerH()
{
    return fontSmall.lineHeight() + 6;
}

// Small live count shown in a button's corner
std::string InkHUD::HomeApplet::badgeFor(uint8_t i)
{
    const char *t = buttons[i].target;
    if (!t)
        return "";
    if (strcmp(t, "Nodes") == 0)
        return to_string(nodeDB->getNumMeshNodes() - 1);
    if (strcmp(t, "Friends") == 0) {
        // Friends heard in the last two hours
        uint16_t online = 0;
        const uint32_t now = getTime();
        for (size_t n = 0; n < nodeDB->getNumMeshNodes(); n++) {
            const meshtastic_NodeInfoLite *node = nodeDB->getMeshNodeByIndex(n);
            if (node && node->num != nodeDB->getNodeNum() && nodeInfoLiteIsFavorite(node) && now >= node->last_heard &&
                now - node->last_heard < 2 * 60 * 60)
                online++;
        }
        return online ? to_string(online) + " on" : "";
    }
    return "";
}

void InkHUD::HomeApplet::onRender(bool full)
{
#ifdef ARCH_ESP32
    if (showingCrash) {
        renderCrashReport();
        return;
    }
#endif
    (void)full;
    const int16_t w = width();

    // -- Status strip --
    // Row 1: clock (battery icon is drawn at the top right by the system)
    setFont(fontMedium);
    std::string clock = getTimeString();
    printAt(2, 2, clock.empty() ? "--:--" : clock, LEFT, TOP);

    // Row 2: GPS and nodes online
    setFont(fontSmall);
    const int16_t row2 = 2 + fontMedium.lineHeight() + 2;
    std::string gps;
    if (config.position.gps_mode == meshtastic_Config_PositionConfig_GpsMode_DISABLED)
        gps = "GPS off";
    else if (!gpsStatus || !gpsStatus->getIsConnected())
        gps = "GPS --";
    else
        gps = std::string(gpsStatus->getHasLock() ? "GPS " : "GPS search ") + to_string(gpsStatus->getNumSatellites()) + " sat";
    printAt(2, row2, gps, LEFT, TOP);
    printAt(w - 2, row2, to_string(nodeDB->getNumOnlineMeshNodes(true)) + " online", RIGHT, TOP);

    const int16_t gridT = statusH();
    drawLine(0, gridT - 3, w - 1, gridT - 3, BLACK);
    drawLine(0, gridT - 2, w - 1, gridT - 2, BLACK);

    // -- Buttons --
    const int16_t gridB = height() - footerH();
    const int16_t gap = 4;
    const int16_t bw = (w - gap * (COLS + 1)) / COLS;
    const int16_t bh = (gridB - gridT - gap * ROWS) / ROWS;
    const int16_t icon = std::min<int16_t>(bh - 10, 30);

    for (uint8_t i = 0; i < COLS * ROWS; i++) {
        const int16_t bx = gap + (i % COLS) * (bw + gap);
        const int16_t by = gridT + gap / 2 + (i / COLS) * (bh + gap);
        drawRoundRect(bx, by, bw, bh, 6, BLACK);
        drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 5, BLACK); // Heavier outline: reads better on e-paper

        const int16_t iy = by + (bh - icon) / 2;
        const int16_t ix = bx + 6;
        if (strcmp(buttons[i].icon, "Menu") == 0) {
            for (uint8_t b = 0; b < 3; b++)
                fillRect(ix + 3, iy + 5 + b * ((icon - 10) / 2) - 1, icon - 6, 3, BLACK);
        } else
            drawIconBitmapScaled(this, appletIconForName(buttons[i].icon), ix, iy, icon, BLACK);

        setFont(fontSmall);
        const int16_t lx = ix + icon + 5;
        const std::string badge = badgeFor(i);
        if (badge.empty()) {
            printAt(lx, by + bh / 2, buttons[i].label, LEFT, MIDDLE);
        } else {
            // Count as a small black tag under the label, so it never covers the text
            const int16_t lh = fontSmall.lineHeight();
            const int16_t labelY = by + bh / 2 - lh / 2;
            printAt(lx, labelY, buttons[i].label, LEFT, MIDDLE);
            const int16_t tw = getTextWidth(badge) + 6;
            const int16_t tagY = labelY + lh / 2 + 1;
            fillRoundRect(lx - 1, tagY, tw, lh, 3, BLACK);
            setTextColor(WHITE);
            printAt(lx - 1 + tw / 2, tagY + lh / 2, badge, CENTER, MIDDLE);
            setTextColor(BLACK);
        }
    }

    // -- Footer: our position --
    setFont(fontSmall);
    const int16_t fy = height() - footerH() / 2;
#ifdef ARCH_ESP32
    // For a while after an unexpected restart, say what it was (photo-friendly diagnosis)
    const char *restart = unexpectedRestartReason();
    if (restart && millis() < 10 * 60 * 1000UL) {
        printAt(w / 2, fy, std::string("Restarted: ") + restart + " - tap", CENTER, MIDDLE);
        return;
    }
    // Woken from Save & Shut Down: say by what, for a few minutes (a wake nobody asked for shows its cause)
    if (esp_reset_reason() == ESP_RST_DEEPSLEEP && millis() < 3 * 60 * 1000UL) {
        const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
        const char *by = cause == ESP_SLEEP_WAKEUP_EXT1 ? "button" : cause == ESP_SLEEP_WAKEUP_TIMER ? "timer" : "other";
        char buf[32];
        snprintf(buf, sizeof(buf), "Woke by: %s (%d)", by, (int)cause);
        printAt(w / 2, fy, buf, CENTER, MIDDLE);
        return;
    }
#endif
    std::string pos = "No position";
    const meshtastic_NodeInfoLite *us = nodeDB->getMeshNode(nodeDB->getNodeNum());
    meshtastic_PositionLite p;
    if (us && nodeDB->hasValidPosition(us) && nodeDB->copyNodePosition(us->num, p)) {
        char buf[40];
        const double lat = p.latitude_i * 1e-7, lon = p.longitude_i * 1e-7;
        snprintf(buf, sizeof(buf), "%.4f%c  %.4f%c", fabs(lat), lat >= 0 ? 'N' : 'S', fabs(lon), lon >= 0 ? 'E' : 'W');
        pos = buf;
    }
    printAt(w / 2, fy, pos, CENTER, MIDDLE);
}

#ifdef ARCH_ESP32
// Why the last restart happened, if it was not a normal power-on, wake or software reboot
const char *InkHUD::HomeApplet::unexpectedRestartReason()
{
    switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
        return "crash";
    case ESP_RST_INT_WDT:
        return "hang (int)";
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
        return "hang (task)";
    case ESP_RST_BROWNOUT:
        return "low power";
    default:
        return nullptr;
    }
}
#endif

#ifdef ARCH_ESP32
// What the panic handler saved (address, call chain) and which task was running when it stopped.
// Addresses are decoded against this build's debug symbols (fork workflow "Decode crash")
std::vector<std::string> InkHUD::HomeApplet::crashReport()
{
    std::vector<std::string> lines;
    const char *reason = unexpectedRestartReason();
    lines.push_back(std::string("Reason: ") + (reason ? reason : "none"));
    lines.push_back(std::string("Build: ") + optstr(APP_VERSION_SHORT));
    if (lastCrash.valid) {
        char buf[48];
        snprintf(buf, sizeof(buf), "%.40s", lastCrash.reason);
        lines.push_back(buf);
        snprintf(buf, sizeof(buf), "Core %d  PC %08lx", (int)lastCrash.core, (unsigned long)lastCrash.pc);
        lines.push_back(buf);
        lines.push_back("Backtrace:");
        std::string row;
        for (uint32_t i = 0; i < lastCrash.len; i++) {
            snprintf(buf, sizeof(buf), "%08lx", (unsigned long)lastCrash.bt[i]);
            row += (row.empty() ? "" : " ") + std::string(buf);
            if (row.size() > 20) { // Two addresses per line
                lines.push_back(row);
                row.clear();
            }
        }
        if (!row.empty())
            lines.push_back(row);
        if (lastCrash.corrupt)
            lines.push_back("(backtrace cut short)");
    } else
        lines.push_back("No crash details saved");
#ifdef INKHUD_CRASH_BREADCRUMB
    if (concurrency::breadcrumbPrev.magic == concurrency::BREADCRUMB_MAGIC) {
        char buf[48];
        lines.push_back("Last running:");
        snprintf(buf, sizeof(buf), " %.27s", concurrency::breadcrumbPrev.name);
        lines.push_back(buf);
        uint32_t s = concurrency::breadcrumbPrev.uptimeS;
        snprintf(buf, sizeof(buf), "Up %luh %02lum %02lus", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
                 (unsigned long)(s % 60));
        lines.push_back(buf);
    }
#endif
    return lines;
}

void InkHUD::HomeApplet::renderCrashReport()
{
    setFont(fontMedium);
    printAt(2, 2, "Crash report", LEFT, TOP);
    setFont(fontSmall);
    int16_t y = 4 + fontMedium.lineHeight();
    for (const std::string &line : crashReport()) {
        printAt(2, y, line, LEFT, TOP);
        y += fontSmall.lineHeight();
    }
    printAt(width() / 2, height() - 2, "Photo this, then tap to close", CENTER, BOTTOM);
}
#endif

void InkHUD::HomeApplet::open(uint8_t i)
{
    const Button &b = buttons[i];
    if (!b.target) {
        if (strcmp(b.icon, "Menu") == 0)
            inkhud->openMenu();
        else
            inkhud->openAppSwitcher();
        return;
    }
    for (uint8_t a = 0; a < inkhud->userApplets.size(); a++) {
        Applet *ua = inkhud->userApplets.at(a);
        if (ua && ua->name && strcmp(ua->name, b.target) == 0) {
            if (!ua->isActive()) {
                inkhud->persistence->settings.userApplets.active[a] = true;
                ua->activate();
            }
            inkhud->showApplet(a);
            return;
        }
    }
}

bool InkHUD::HomeApplet::onTouchPoint(uint16_t x, uint16_t y, bool longPress)
{
    if (longPress)
        return false; // Long-press keeps its usual meaning (menu)
    Tile *t = getTile();
    if (!t)
        return false;
    const int16_t lx = (int16_t)x - t->getLeft(), ly = (int16_t)y - t->getTop();
    const int16_t gridT = statusH(), gridB = height() - footerH(), gap = 4;
#ifdef ARCH_ESP32
    // Crash detail: tap the "Restarted:" footer to open, tap anywhere to close
    if (showingCrash) {
        showingCrash = false;
        requestUpdate(Drivers::EInk::UpdateTypes::FULL);
        return true;
    }
    if (ly >= gridB && ly < height() && unexpectedRestartReason() && millis() < 10 * 60 * 1000UL) {
        showingCrash = true;
        requestUpdate(Drivers::EInk::UpdateTypes::FULL);
        return true;
    }
#endif
    if (lx < 0 || ly < gridT || ly >= gridB || lx >= width())
        return true; // Taps on the status strip or footer do nothing
    const int16_t bw = (width() - gap * (COLS + 1)) / COLS;
    const int16_t bh = (gridB - gridT - gap * ROWS) / ROWS;
    const uint8_t col = std::min<int16_t>(COLS - 1, lx / (bw + gap));
    const uint8_t row = std::min<int16_t>(ROWS - 1, (ly - gridT) / (bh + gap));
    open(row * COLS + col);
    return true;
}

#endif
