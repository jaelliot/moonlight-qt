#include "sessioncontrol.h"

#ifdef HAVE_LOCAL_SESSION_CONTROL
#include "SDL_compat.h"

#include <QDir>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QThreadPool>
#include <QTimer>
#include <QUuid>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

namespace {
#ifndef RENDERSEAT_BUILD_REVISION
#define RENDERSEAT_BUILD_REVISION "development"
#endif
constexpr int TimeoutMs = 1000;
constexpr int MaxRequest = 128;
std::mutex streamMutex;
quintptr nextStreamId = 0;
quintptr streamId = 0;
QString publicStreamId;
QJsonObject activeStream;
#ifdef Q_OS_MACOS
const auto ViewFilePrefix = QStringLiteral("view-");
const auto ViewFileSuffix = QStringLiteral(".png");
std::atomic<bool> captureAvailable{false};
std::atomic<bool> capturePending{false};
int rendererEpoch = 0;
QString frameRequestId;
QString framePath;
QJsonObject sharedFrame;

QString viewFileName(const QString& frameId)
{
    return ViewFilePrefix + frameId + ViewFileSuffix;
}

void discardFrame()
{
    capturePending = false;
    frameRequestId.clear();
    if (!framePath.isEmpty()) {
        QFile::remove(framePath);
        framePath.clear();
    }
    sharedFrame = {};
}
#endif

QByteArray statusJson(const QString& state, QJsonObject details = {})
{
    details.insert(QStringLiteral("schema"), 1);
    details.insert(QStringLiteral("state"), state);
    return QJsonDocument(details).toJson(QJsonDocument::Compact);
}

QString socketDirectory()
{
    QDir directory = QDir::temp();
#ifdef RENDERSEAT_SESSION_CONTROL_TEST
    directory = QDir(qEnvironmentVariable("RENDERSEAT_TEST_CONTROL_ROOT"));
#elif defined(Q_OS_MACOS)
    char userTempDirectory[1024];
    const auto length = confstr(_CS_DARWIN_USER_TEMP_DIR, userTempDirectory, sizeof(userTempDirectory));
    if (length > 0 && length <= sizeof(userTempDirectory)) {
        directory = QDir(QFile::decodeName(userTempDirectory));
    }
#endif
    const auto path = directory.filePath(QStringLiteral("moonlight-%1").arg(getuid()));
    const auto native = QFile::encodeName(path);
    if (mkdir(native.constData(), 0700) != 0 && errno != EEXIST) {
        return {};
    }
    struct stat info {};
    if (lstat(native.constData(), &info) != 0 || !S_ISDIR(info.st_mode) ||
            info.st_uid != getuid() || (info.st_mode & 0077) != 0) {
        return {};
    }
    return path;
}

QByteArray replyTo(const QByteArray& request)
{
    std::lock_guard<std::mutex> lock(streamMutex);
    if (request == "status") {
        return streamId ? "streaming " + QByteArray::number(streamId) : QByteArray("idle");
    }
    if (request == "status-json") {
        if (!streamId) {
            return statusJson(QStringLiteral("idle"));
        }
        auto details = activeStream;
#ifdef Q_OS_MACOS
        details.insert(QStringLiteral("renderer_epoch"), rendererEpoch);
        details.insert(QStringLiteral("can_share_view"), captureAvailable.load());
        if (!sharedFrame.isEmpty()) {
            details.insert(QStringLiteral("shared_frame"), sharedFrame.value(QStringLiteral("frame_id")));
        }
#endif
        return statusJson(QStringLiteral("streaming"), details);
    }

    const auto separator = request.indexOf(' ');
    const auto action = request.left(separator);
#ifdef Q_OS_MACOS
    if (action == "view") {
        if (!streamId || separator == -1 || request.mid(separator + 1) != publicStreamId.toUtf8()) {
            return "error stale-stream";
        }
        return sharedFrame.isEmpty() ? QByteArray("error no-shared-view") :
            QJsonDocument(sharedFrame).toJson(QJsonDocument::Compact);
    }
#endif
    if (action != "focus" && action != "disconnect") {
        return "error unknown-command";
    }
    if (!streamId) {
        return "error no-active-stream";
    }
    if (separator != -1) {
        const auto target = request.mid(separator + 1);
        if (target != publicStreamId.toUtf8() && target != QByteArray::number(streamId)) {
            return "error stale-stream";
        }
    }

    SDL_Event event = {};
    event.type = SDL_USEREVENT;
    event.user.code = SessionControl::EventCode;
    event.user.data1 = reinterpret_cast<void*>(streamId);
    event.user.data2 = reinterpret_cast<void*>(static_cast<quintptr>(
        action == "focus" ? SessionControl::Focus : SessionControl::Disconnect));
    return SDL_PushEvent(&event) == 1 ? QByteArray("queued") : QByteArray("error unavailable");
}
} // namespace

SessionControl::Listener::~Listener()
{
    requestInterruption();
    quit();
    wait();
}

void SessionControl::Listener::run()
{
    const auto directory = socketDirectory();
    if (directory.isEmpty()) {
        return;
    }
    QLockFile lock(directory + "/listener.lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock()) {
        return;
    }

#ifdef Q_OS_MACOS
    QDir retainedViews(directory);
    const auto frameFiles = retainedViews.entryList({viewFileName("*")}, QDir::Files | QDir::NoSymLinks);
    for (const auto& name : frameFiles) {
        const auto idLength = name.size() - ViewFilePrefix.size() - ViewFileSuffix.size();
        const auto uuid = QUuid::fromString(name.mid(ViewFilePrefix.size(), idLength));
        if (!uuid.isNull() && name == viewFileName(uuid.toString(QUuid::WithoutBraces))) {
            retainedViews.remove(name);
        }
    }
#endif

    const auto socketPath = directory + "/control";
    QLocalServer::removeServer(socketPath);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(socketPath)) {
        return;
    }

    QObject::connect(&server, &QLocalServer::newConnection, &server, [&server] {
        while (auto socket = server.nextPendingConnection()) {
            socket->setReadBufferSize(MaxRequest + 1);
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QTimer::singleShot(TimeoutMs, socket, &QLocalSocket::abort);
            const auto respond = [socket] {
                if (socket->canReadLine()) {
                    socket->write(replyTo(socket->readLine().trimmed()) + '\n');
                    socket->disconnectFromServer();
                }
                else if (socket->bytesAvailable() > MaxRequest) {
                    socket->abort();
                }
            };
            QObject::connect(socket, &QLocalSocket::readyRead, socket, respond);
            respond();
        }
    });
    if (!isInterruptionRequested()) {
        exec();
    }
}

namespace {
QByteArray readReply(const QByteArray& request)
{
    const auto directory = socketDirectory();
    if (directory.isEmpty()) {
        return "error session-control-unavailable";
    }

    QLocalSocket socket;
    socket.connectToServer(directory + "/control");
    if (!socket.waitForConnected(TimeoutMs)) {
        if (socket.error() == QLocalSocket::ServerNotFoundError ||
                socket.error() == QLocalSocket::ConnectionRefusedError) {
            if (request == "status") {
                return "idle";
            }
            if (request == "status-json") {
                return statusJson(QStringLiteral("idle"));
            }
            return "error no-active-stream";
        }
        return "error session-control-unavailable";
    }

    socket.write(request + '\n');
    if (socket.bytesToWrite() != 0 && !socket.waitForBytesWritten(TimeoutMs)) {
        return "error session-control-unavailable";
    }
    QElapsedTimer timer;
    timer.start();
    while (!socket.canReadLine()) {
        const auto remaining = TimeoutMs - timer.elapsed();
        if (remaining <= 0 || !socket.waitForReadyRead(static_cast<int>(remaining))) {
            return "error session-control-unavailable";
        }
    }
    return socket.readLine().trimmed();
}

QByteArray readStatus()
{
    const auto reply = readReply("status-json");
    if (reply.startsWith('{')) {
        return reply;
    }
    return statusJson(QStringLiteral("unavailable"));
}
} // namespace

int SessionControl::call(const QByteArray& request)
{
    const auto reply = request == "status-json" ? readStatus() : readReply(request);
    std::puts(reply.constData());
    return reply.isEmpty() || reply.startsWith("error ");
}

int SessionControl::watch()
{
    QByteArray previous;
    for (;;) {
        const auto current = readStatus();
        if (previous != current) {
            if (std::puts(current.constData()) == EOF || std::fflush(stdout) == EOF) {
                return 1;
            }
            previous = current;
        }
        QThread::msleep(250);
    }
}
#endif

void SessionControl::publishStream(const QString& hostId, const QString& hostName, int appId, const QString& appName, const QString& hostAddress)
{
#ifdef HAVE_LOCAL_SESSION_CONTROL
    std::lock_guard<std::mutex> lock(streamMutex);
    if (nextStreamId == 0) {
        nextStreamId = static_cast<quintptr>(QRandomGenerator::global()->generate64()) >> 1;
    }
    streamId = ++nextStreamId;
    publicStreamId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    activeStream = {
        {QStringLiteral("stream_id"), publicStreamId},
        {QStringLiteral("host_id"), hostId},
        {QStringLiteral("host_name"), hostName},
        {QStringLiteral("host_address"), hostAddress},
        {QStringLiteral("app_id"), appId},
        {QStringLiteral("app_name"), appName},
        {QStringLiteral("renderer_epoch"), 1},
        {QStringLiteral("build_revision"), QStringLiteral(RENDERSEAT_BUILD_REVISION)}
    };
#ifdef Q_OS_MACOS
    rendererEpoch = 1;
    captureAvailable = false;
    discardFrame();
#endif
#else
    Q_UNUSED(hostId);
    Q_UNUSED(hostName);
    Q_UNUSED(hostAddress);
    Q_UNUSED(appId);
    Q_UNUSED(appName);
#endif
}

void SessionControl::clearStream()
{
#ifdef HAVE_LOCAL_SESSION_CONTROL
    std::lock_guard<std::mutex> lock(streamMutex);
    streamId = 0;
    publicStreamId.clear();
    activeStream = {};
#ifdef Q_OS_MACOS
    captureAvailable = false;
    discardFrame();
#endif
#endif
}

bool SessionControl::isCurrentStream(quintptr id)
{
#ifdef HAVE_LOCAL_SESSION_CONTROL
    std::lock_guard<std::mutex> lock(streamMutex);
    return id != 0 && id == streamId;
#else
    Q_UNUSED(id);
    return false;
#endif
}

#ifdef Q_OS_MACOS
void SessionControl::resetRenderer()
{
    std::lock_guard<std::mutex> lock(streamMutex);
    ++rendererEpoch;
    captureAvailable = false;
    discardFrame();
}

bool SessionControl::requestFrame()
{
    std::lock_guard<std::mutex> lock(streamMutex);
    if (!streamId || !captureAvailable) {
        return false;
    }
    discardFrame();
    frameRequestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    capturePending = true;
    return true;
}

void SessionControl::revokeFrame()
{
    std::lock_guard<std::mutex> lock(streamMutex);
    discardFrame();
}

bool SessionControl::hasSharedFrame()
{
    std::lock_guard<std::mutex> lock(streamMutex);
    return !sharedFrame.isEmpty();
}

std::optional<SessionControl::FrameRequest> SessionControl::takeFrameRequest(bool available)
{
    const bool wasAvailable = captureAvailable.exchange(available);
    if (!available) {
        if (wasAvailable) {
            std::lock_guard<std::mutex> lock(streamMutex);
            discardFrame();
        }
        return std::nullopt;
    }
    if (!capturePending) {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> lock(streamMutex);
    if (!streamId || !capturePending.exchange(false)) {
        return std::nullopt;
    }
    return FrameRequest{publicStreamId, frameRequestId, rendererEpoch};
}

void SessionControl::publishFrame(const FrameRequest& request, QImage image, const QRect& video, double presentedTime)
{
    const auto observedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    QThreadPool::globalInstance()->start([request, image, video, presentedTime, observedAt] {
        const auto directory = socketDirectory();
        if (directory.isEmpty()) {
            return;
        }
        QSaveFile file(QDir(directory).filePath(viewFileName(request.frameId)));
        if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG")) {
            return;
        }
        std::lock_guard<std::mutex> lock(streamMutex);
        if (request.streamId != publicStreamId || request.rendererEpoch != rendererEpoch ||
                request.frameId != frameRequestId || !file.commit()) {
            return;
        }
        framePath = file.fileName();
        sharedFrame = {
            {QStringLiteral("schema"), 1},
            {QStringLiteral("stream_id"), request.streamId},
            {QStringLiteral("renderer_epoch"), request.rendererEpoch},
            {QStringLiteral("frame_id"), request.frameId},
            {QStringLiteral("presented_time"), presentedTime},
            {QStringLiteral("observed_at"), observedAt},
            {QStringLiteral("image_path"), framePath},
            {QStringLiteral("width"), image.width()},
            {QStringLiteral("height"), image.height()},
            {QStringLiteral("video_rect"), QJsonObject{
                {QStringLiteral("x"), video.x()}, {QStringLiteral("y"), video.y()},
                {QStringLiteral("width"), video.width()}, {QStringLiteral("height"), video.height()}}}
        };
        SDL_Event event = {};
        event.type = SDL_USEREVENT;
        event.user.code = EventCode;
        event.user.data1 = reinterpret_cast<void*>(streamId);
        event.user.data2 = reinterpret_cast<void*>(static_cast<quintptr>(ViewShared));
        SDL_PushEvent(&event);
    });
}
#endif
