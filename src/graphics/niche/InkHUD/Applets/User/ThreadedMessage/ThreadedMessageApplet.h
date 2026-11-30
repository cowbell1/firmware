#ifdef MESHTASTIC_INCLUDE_INKHUD

/*

Displays a thread-view of incoming and outgoing message for a specific channel

The channel for this applet is set in the constructor,
when the applet is added to WindowManager in the setupNicheGraphics method.

Several messages are saved to flash at shutdown, to preserve applet between reboots.
This class has its own internal method for saving and loading to fs, which interacts directly with the FSCommon layer.
If the amount of flash usage is unacceptable, we could keep these in RAM only.

Multiple instances of this channel may be used. This must be done at buildtime.
Suggest a max of two channel, to minimize fs usage?

*/

#pragma once

#include "configuration.h"

#include "MessageStore.h"
#include "graphics/niche/InkHUD/Applet.h"

#include "modules/TextMessageModule.h"

namespace NicheGraphics::InkHUD
{

class Applet;

class ThreadedMessageApplet : public Applet, public SinglePortModule
{
  public:
    explicit ThreadedMessageApplet(uint8_t channelIndex);
    ThreadedMessageApplet() = delete;

    void onRender(bool full) override;

    void onActivate() override;
    void onDeactivate() override;
    void onShutdown() override;
    void onNavUp() override;   // Older messages
    void onNavDown() override; // Newer messages
    ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;
#ifdef INKHUD_NAVBAR
    bool onKeyChar(char c) override;                                  // Typing starts a message to the channel
    bool onTouchPoint(uint16_t x, uint16_t y, bool longPress) override; // Tap the bar at the bottom to type
#endif

    bool approveNotification(Notification &n) override; // Which notifications to suppress

  protected:
    void loadMessagesFromFlash();

    uint8_t channelIndex = 0;

  private:
    size_t countChannelMessages();
    void scrollBy(int delta);
    uint16_t replyBarHeight(); // 0 when there is no reply bar
    void openCompose(char first);

    size_t scrollOffset = 0; // Newest messages of this channel skipped, to show older ones
};

} // namespace NicheGraphics::InkHUD

#endif
