#include "input.h"

#include <Limelight.h>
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
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Could not queue Mac clipboard ownership");
        return true;
    }

    char* text = m_MacClipboardOfferPending ? SDL_GetClipboardText() : nullptr;
    const auto length = text ? std::strlen(text) : 0;
    if (length > LI_MAX_CLIPBOARD_PASTE_BYTES) {
        SDL_free(text);
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Mac clipboard exceeds the native paste limit");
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
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Could not queue native clipboard paste");
    }
    return true;
}
