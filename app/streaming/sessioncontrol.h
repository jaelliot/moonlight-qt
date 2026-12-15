#pragma once

#include <QThread>

namespace SessionControl {

constexpr int EventCode = 107;
enum Command { Focus = 1, Disconnect };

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
#endif

void publishStream(bool active);
bool isCurrentStream(quintptr id);

} // namespace SessionControl
