#pragma once

#include <QThread>
#include <QString>
#ifdef Q_OS_MACOS
#include <QImage>
#include <QRect>
#include <optional>
#endif

namespace SessionControl {

constexpr int EventCode = 107;
enum Command { Focus = 1, Disconnect, ViewShared };

// Client commands run before the GUI starts. The listener belongs to the GUI
// process and keeps serving while SDL owns its main thread.
#if defined(Q_OS_MACOS) || (defined(Q_OS_LINUX) && !defined(STEAM_LINK))
#define HAVE_LOCAL_SESSION_CONTROL
class Listener final : public QThread
{
public:
    ~Listener() override;

protected:
    void run() override;
};

int call(const QByteArray& request);
int watch();
#endif

void publishStream(const QString& hostId, const QString& hostName, int appId, const QString& appName, const QString& hostAddress);
void clearStream();
bool isCurrentStream(quintptr id);

#ifdef Q_OS_MACOS
struct FrameRequest {
    QString streamId;
    QString frameId;
    int rendererEpoch;
};

void resetRenderer();
bool requestFrame();
void revokeFrame();
bool hasSharedFrame();
std::optional<FrameRequest> takeFrameRequest(bool available);
void publishFrame(const FrameRequest& request, QImage image, const QRect& video, double presentedTime);
#endif

} // namespace SessionControl
