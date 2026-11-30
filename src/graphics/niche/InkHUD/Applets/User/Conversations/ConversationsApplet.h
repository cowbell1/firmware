#ifdef MESHTASTIC_INCLUDE_INKHUD

/*

Direct message conversations, for touch + keyboard devices.

List: one row per node we have DMs with, newest first. Tap a row to open it.
Thread: the messages both ways with that node. Type, or tap the bar at the bottom, to reply.
Tap the header to go back to the list.

Messages come from the shared MessageStore.

*/

#pragma once

#include "configuration.h"

#include "graphics/niche/InkHUD/Applet.h"

#include "MessageStore.h"
#include "modules/TextMessageModule.h"

#include <vector>

namespace NicheGraphics::InkHUD
{

class ConversationsApplet : public Applet
{
  public:
    void onRender(bool full) override;
    void onActivate() override;
    void onDeactivate() override;
    void onNavUp() override;
    void onNavDown() override;
    bool onKeyChar(char c) override;
    bool onTouchPoint(uint16_t x, uint16_t y, bool longPress) override;
    bool approveNotification(Notification &n) override;

    int onReceiveTextMessage(const meshtastic_MeshPacket *p);

  protected:
    struct Conversation {
        NodeNum peer;
        int lastIndex; // Newest message with this peer, in the store
        uint16_t count;
    };

    std::vector<Conversation> listConversations();
    NodeNum peerOf(const StoredMessage &m);
    std::string peerName(NodeNum peer, bool withLongName);
    std::string fitText(std::string text, uint16_t maxW); // Truncate with "..." to fit

    void renderList();
    void renderThread();
    uint16_t rowHeight();
    uint16_t replyBarHeight();
    void openCompose(char first);
    void scrollBy(int delta);

    NodeNum peer = 0;     // Open conversation, or 0 for the list
    size_t scrollOffset = 0; // List: rows skipped. Thread: newest messages skipped
    size_t scrollLimit = 0;  // Set by onRender
    size_t listPerPage = 1;  // Set by onRender: conversation rows on screen

    CallbackObserver<ConversationsApplet, const meshtastic_MeshPacket *> textMessageObserver =
        CallbackObserver<ConversationsApplet, const meshtastic_MeshPacket *>(this, &ConversationsApplet::onReceiveTextMessage);
};

} // namespace NicheGraphics::InkHUD

#endif
