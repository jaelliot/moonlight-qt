#include "SDL_compat.h"
#include "streaming/sessioncontrol.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QThreadPool>
#include <QTemporaryDir>
#include <QUuid>

#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>

namespace {

void check(bool condition, const char* message)
{
    if (!condition) {
        qFatal("%s", message);
    }
}

QByteArray request(const QString& path, const QByteArray& line)
{
    QLocalSocket socket;
    socket.connectToServer(path);
    if (!socket.waitForConnected(1000)) {
        return {};
    }
    socket.write(line + '\n');
    if (socket.bytesToWrite()) {
        check(socket.waitForBytesWritten(1000), "Could not write request");
    }
    while (!socket.canReadLine()) {
        check(socket.waitForReadyRead(1000), "Missing reply");
    }
    return socket.readLine().trimmed();
}

QJsonObject snapshot(const QString& path)
{
    return QJsonDocument::fromJson(request(path, "status-json")).object();
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const QTemporaryDir fixtureRoot;
    check(fixtureRoot.isValid(), "Could not create private test directory");
    qputenv("RENDERSEAT_TEST_CONTROL_ROOT", QFile::encodeName(fixtureRoot.path()));
    const QDir directory(fixtureRoot.path());
    const auto path = directory.filePath(QStringLiteral("moonlight-%1/control").arg(getuid()));
    check(request(path, "status").isEmpty(), "Unexpected listener in the test directory");

#ifdef Q_OS_MACOS
    const auto views = QFileInfo(path).dir();
    const auto nativeViewsPath = QFile::encodeName(views.absolutePath());
    check(mkdir(nativeViewsPath.constData(), 0700) == 0 || errno == EEXIST, "Could not create private frame directory");
    const auto uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QFile orphan(views.filePath("view-" + uuid + ".png"));
    check(orphan.open(QIODevice::WriteOnly | QIODevice::NewOnly), "Could not create orphan fixture");
    orphan.close();
    QFile kept(views.filePath("view-" + uuid + "-kept.png"));
    check(kept.open(QIODevice::WriteOnly | QIODevice::NewOnly), "Could not create malformed-name fixture");
    kept.close();
    QFile linked(views.filePath("view-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".png"));
    check(kept.link(linked.fileName()), "Could not create symlink fixture");
#endif

    SDL_SetMainReady();
    check(SDL_Init(SDL_INIT_EVENTS) == 0, "Could not initialize SDL events");
    SessionControl::Listener listener;
    listener.start();
    for (int tryCount = 0; tryCount < 50 && snapshot(path).isEmpty(); ++tryCount) {
        QThread::msleep(20);
    }
    check(snapshot(path).value("state") == "idle", "Expected idle before streaming");

    SessionControl::publishStream("saved-host-id", "Workstation", 5, "Desktop", "192.0.2.10");
    auto first = snapshot(path);
    auto id = first.value("stream_id").toString().toUtf8();
    check(first.value("schema") == 1 && first.value("state") == "streaming", "Wrong streaming schema");
    check(!id.isEmpty() && first.value("host_id") == "saved-host-id" &&
        first.value("app_id") == 5, "Incomplete stream identity");
    check(first.value("host_address") == "192.0.2.10", "Stream address missing");
    check(request(path, "focus " + id) == "queued", "Current focus request rejected");

    SDL_Event event = {};
    check(SDL_WaitEventTimeout(&event, 500) && event.user.code == SessionControl::EventCode &&
        SessionControl::isCurrentStream(reinterpret_cast<quintptr>(event.user.data1)), "No scoped SDL event");

#ifdef Q_OS_MACOS
    check(!orphan.exists(), "Canonical orphan frame was left behind");
    check(kept.exists() && QFileInfo(linked).isSymLink(), "An unrelated file or symlink was removed");
    check(linked.remove() && kept.remove(), "Could not clean up orphan cleanup fixture");
    check(request(path, "view " + id) == "error no-shared-view", "View present before consent");
    SessionControl::takeFrameRequest(true);
    check(SessionControl::requestFrame(), "Share request rejected");
    auto frameRequest = SessionControl::takeFrameRequest(true);
    check(frameRequest.has_value(), "Missing share request");
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::red);
    SessionControl::publishFrame(*frameRequest, image, QRect(0, 0, 16, 16), 1.5);
    QThreadPool::globalInstance()->waitForDone();
    const auto frame = QJsonDocument::fromJson(request(path, "view " + id)).object();
    const QString framePath = frame.value("image_path").toString();
    check(frame.value("stream_id").toString().toUtf8() == id && QFile::exists(framePath), "Missing frame");
    SessionControl::resetRenderer();
    check(snapshot(path).value("renderer_epoch") == 2 && !QFile::exists(framePath), "Old renderer frame retained");
    check(request(path, "view " + id) == "error no-shared-view", "Old renderer view returned");
    SessionControl::publishFrame(*frameRequest, image, QRect(0, 0, 16, 16), 2.0);
    QThreadPool::globalInstance()->waitForDone();
    check(request(path, "view " + id) == "error no-shared-view", "Stale presentation callback accepted");
    SessionControl::takeFrameRequest(true);
    check(SessionControl::requestFrame(), "Second share request rejected");
    auto revokedRequest = SessionControl::takeFrameRequest(true);
    check(revokedRequest.has_value(), "Missing second share request");
    SessionControl::revokeFrame();
    SessionControl::publishFrame(*revokedRequest, image, QRect(0, 0, 16, 16), 2.5);
    QThreadPool::globalInstance()->waitForDone();
    check(request(path, "view " + id) == "error no-shared-view", "Revoked pending frame was published");
#endif

    SessionControl::clearStream();
    check(snapshot(path).value("state") == "idle", "Disconnect left stale identity");
    check(!snapshot(path).contains("host_address"), "Idle status retained connection data");
    SessionControl::publishStream("saved-host-id", "Workstation", 5, "Desktop", "198.51.100.20");
    check(snapshot(path).value("stream_id") != first.value("stream_id"), "Reconnect reused stream ID");
    check(snapshot(path).value("host_address") == "198.51.100.20", "Reconnect reused stale address");
    check(request(path, "disconnect " + id) == "error stale-stream", "Stale disconnect accepted");
    check(!SessionControl::isCurrentStream(reinterpret_cast<quintptr>(event.user.data1)), "Old SDL event is current");
    SessionControl::clearStream();
    SDL_Quit();
}
