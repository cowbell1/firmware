#ifdef MESHTASTIC_INCLUDE_INKHUD

#include "configuration.h"

#include "graphics/niche/Drivers/Backlight/LatchingBacklight.h"
#include "graphics/niche/InkHUD/InkHUD.h"
#include "graphics/niche/InkHUD/Persistence.h"
#include "graphics/niche/InkHUD/SystemApplet.h"
#include "graphics/niche/Utils/CannedMessageStore.h"

#include "./MenuItem.h"
#include "./MenuPage.h"

#include "Channels.h"
#include "concurrency/OSThread.h"

namespace NicheGraphics::InkHUD
{

class Applet;

class MenuApplet : public SystemApplet, public concurrency::OSThread
{
  public:
    MenuApplet();
    void onForeground() override;
    void onBackground() override;
    void onButtonShortPress() override;
    void onButtonLongPress() override;
    void onExitShort() override;
    void onNavUp() override;
    void onNavDown() override;
    void onNavLeft() override;
    void onNavRight() override;
    void onFreeText(char c) override;
    void onFreeTextDone() override;
    void onFreeTextCancel() override;
    bool onTouchPoint(uint16_t x, uint16_t y, bool longPress) override;
    void onRender(bool full) override;

    void show(Tile *t); // Open the menu, onto a user tile
    void showNodeActions(Tile *t, NodeNum node); // Open the menu on a node's actions (tapped in a node list)
    // Open the keyboard text box over a user tile, to send to a node (DM) or a channel (dest = broadcast).
    // first: the key that was typed to start it, or 0
    void compose(Tile *t, NodeNum dest, uint8_t channel, const std::string &label, char first = 0);
    void setStartPage(MenuPage page);

  protected:
    Drivers::LatchingBacklight *backlight = nullptr; // Convenient access to the backlight singleton

    int32_t runOnce() override;

    void execute(MenuItem item);  // Perform the MenuAction associated with a MenuItem, if any
    void startCompose(NodeNum dest, uint8_t channel, const std::string &label, char first, bool exitOnCancel);
    void showPage(MenuPage page); // Load and display a MenuPage

    void populateSendPage();           // Dynamically create MenuItems including canned messages
    void populateRecipientPage();      // Dynamically create a page of possible destinations for a canned message
    void populateAppletPage();         // Dynamically create MenuItems for toggling loaded applets
    void populateAutoshowPage();       // Dynamically create MenuItems for selecting which applets can autoshow
    void populateRecentsPage();        // Create menu items: a choice of values for settings.recentlyActiveSeconds
    void populateDisplayTimeoutPage(); // Create menu items for config.display.screen_on_secs
    void populateBuzzerModePage();     // Create menu items for config.device.buzzer_mode
    void populateAlertTonePage();      // Create menu items for the message alert tone
    void populateRemoveWaypointPage(); // Create menu items: one per waypoint in the active WaypointListApplet
    void populateGeofenceWaypointPage();

    void drawInputField(uint16_t left, uint16_t top, uint16_t width, uint16_t height,
                        const std::string &text); // Draw input field for free text
    uint16_t getSystemInfoPanelHeight();
    void drawSystemInfoPanel(int16_t left, int16_t top, uint16_t width,
                             uint16_t *height = nullptr);                   // Info panel at top of root menu
    void sendText(NodeNum dest, ChannelIndex channel, const char *message); // Send a text message to mesh
    void freeCannedMessageResources();                                      // Clear MenuApplet's canned message processing data

    MenuPage startPageOverride = MenuPage::ROOT;
    MenuPage currentPage = MenuPage::ROOT;
    MenuPage previousPage = MenuPage::EXIT;
    uint8_t cursor = 0;                       // Which menu item is currently highlighted
    bool cursorShown = false;                 // Is *any* item highlighted? (Root menu: no initial selection)
    bool hideTouchSelectionHighlight = false; // Touch scrolling keeps cursor for paging math, but can hide highlight
    bool freeTextMode = false;
    uint16_t systemInfoPanelHeight = 0; // Need to know before we render
    uint16_t menuTextLimit = 200;

    std::vector<MenuItem> items;             // MenuItems for the current page. Filled by ShowPage
    std::vector<uint32_t> removeWaypointIds; // Parallel to items, for REMOVE_WAYPOINT page
    std::vector<uint32_t> geofenceWaypointIds;
    uint32_t selectedGeofenceWaypointId = 0;
    std::vector<std::string> nodeConfigLabels; // Persistent labels for Node Config pages
    uint8_t selectedChannelIndex = 0;          // Currently selected LoRa channel (Node Config → Radio → Channel)
    bool channelPositionEnabled = false;
    bool gpsEnabled = false;
    bool shareLocation = false; // Any channel sends our position
    bool okToMqtt = false;
    bool bluetoothOn = false; // Phone app link
    bool imperialUnits = false;
    NodeNum actionNode = 0; // Node chosen from a list, for the NODE_* pages
    // Text box opened to send straight to one destination (from node actions, DMs or chat)
    bool composing = false;
    bool composeExitOnCancel = false; // Opened from a conversation: cancelling returns to it
    NodeNum composeDest = 0;
    uint8_t composeChannel = 0;
    std::string composeLabel; // "To: ..." shown above the text box
    uint8_t showAppletAfterExit = 0; // 1-based user applet index to open when the menu closes (0 = none)

    // Recents menu checkbox state (derived from settings.recentlyActiveSeconds)
    static constexpr uint8_t RECENTS_COUNT = 6;
    bool recentsSelected[RECENTS_COUNT] = {};
    static constexpr uint8_t STEP_GOAL_COUNT = 6;
    bool stepGoalSelected[STEP_GOAL_COUNT] = {};
    static constexpr uint8_t DISPLAY_TIMEOUT_COUNT = 7;
    bool displayTimeoutSelected[DISPLAY_TIMEOUT_COUNT] = {};
    static constexpr uint8_t BUZZER_MODE_COUNT = 5;
    bool buzzerModeSelected[BUZZER_MODE_COUNT] = {};
    bool alertToneSelected[4] = {};

    // Data for selecting and sending canned messages via the menu
    // Placed into a sub-class for organization only
    class CannedMessages
    {
      public:
        // Share NicheGraphics component
        // Handles loading, getting, setting
        CannedMessageStore *store;

        // One canned message
        // Links the menu item to the true message text
        struct MessageItem {
            std::string label;   // Shown in menu. Prefixed, and UTF-8 chars parsed
            std::string rawText; // The message which will be sent, if this item is selected
        } *selectedMessageItem;

        // One possible destination for a canned message
        // Links the menu item to the intended recipient
        // May represent either broadcast or DM
        struct RecipientItem {
            std::string label; // Shown in menu
            NodeNum dest = NODENUM_BROADCAST;
            uint8_t channelIndex = 0;
        } *selectedRecipientItem;

        // These lists are generated when the menu page is populated
        // Cleared onBackground (when MenuApplet closes)
        std::vector<MessageItem> messageItems;
        std::vector<RecipientItem> recipientItems;

        MessageItem freeTextItem;
    } cm;

    Applet *borrowedTileOwner = nullptr; // Which applet we have temporarily replaced while displaying menu

    bool invertedColors = false;  // Helper to display current state of config.display.displaymode in InkHUD options
    bool keepBacklightOn = false; // Helper to display current backlight latch state in InkHUD options
};

} // namespace NicheGraphics::InkHUD

#endif
