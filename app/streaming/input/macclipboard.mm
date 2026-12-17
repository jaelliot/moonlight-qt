#include "input.h"
#include "streaming/session.h"

#include <Limelight.h>
#include <QCoreApplication>
#include <AppKit/NSPasteboard.h>
#include <cstring>

bool SdlInputHandler::refreshClipboardOffer()
{
    if (!LiSupportsClipboardPaste()) {
        return false;
    }

    const qint64 revision = [[NSPasteboard generalPasteboard] changeCount];
    if (revision == m_MacClipboardRevision) {
        return true;
    }
    if (LiSupportsClipboardOwnership() && LiSendClipboardFocusEvent() != 0) {
        return false;
    }

    m_MacClipboardRevision = revision;
    m_MacClipboardOfferPending = true;
    return true;
}

void SdlInputHandler::discardMacClipboardOffer()
{
    // Older hosts cannot tell us when a remote application takes ownership.
    // After an explicit remote copy, preserve the remote selection.
    m_MacClipboardRevision = [[NSPasteboard generalPasteboard] changeCount];
    m_MacClipboardOfferPending = false;
}

bool SdlInputHandler::pasteMacClipboard()
{
    if (!LiSupportsClipboardPaste()) {
        return false;
    }
    if (!refreshClipboardOffer()) {
        Session::get()->showStatusMessage(QCoreApplication::translate("StreamControls", "Paste unavailable. Try again."));
        return true;
    }

    char* text = m_MacClipboardOfferPending ? SDL_GetClipboardText() : nullptr;
    const auto length = text ? std::strlen(text) : 0;
    if (length > LI_MAX_CLIPBOARD_PASTE_BYTES) {
        SDL_free(text);
        Session::get()->showStatusMessage(QCoreApplication::translate("StreamControls", "Clipboard text exceeds the 16 KiB paste limit"));
        return true;
    }
    const bool offerText = length > 0;
    if (!offerText && !LiSupportsClipboardOwnership()) {
        SDL_free(text);
        m_MacClipboardOfferPending = false;
        return false;
    }
    // Release the Mac shortcut's modifiers before the host applies its chord.
    raiseAllKeys();
    const int result = offerText
        ? LiSendClipboardTextEvent(text, static_cast<unsigned int>(length))
        : LiSendClipboardPasteCurrentEvent();
    SDL_free(text);
    if (result == 0) {
        m_MacClipboardOfferPending = false;
    }
    else {
        Session::get()->showStatusMessage(QCoreApplication::translate("StreamControls", "Paste unavailable. Try again."));
    }
    return true;
}
