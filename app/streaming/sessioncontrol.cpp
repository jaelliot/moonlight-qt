#include "sessioncontrol.h"

#ifdef HAVE_LOCAL_SESSION_CONTROL
#include "SDL_compat.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QRandomGenerator>
#include <QTimer>

#include <cerrno>
#include <cstdio>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr int TimeoutMs = 1000;
constexpr int MaxRequest = 80;
std::mutex streamMutex;
quintptr nextStreamId = 0;
quintptr streamId = 0;

QString socketDirectory()
{
    QDir directory = QDir::temp();
#ifdef Q_OS_MACOS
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

    const auto separator = request.indexOf(' ');
    const auto action = request.left(separator);
    if (action != "focus" && action != "disconnect") {
        return "error unknown-command";
    }
    if (!streamId) {
        return "error no-active-stream";
    }
    if (separator != -1 && request.mid(separator + 1) != QByteArray::number(streamId)) {
        return "error stale-stream";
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

int SessionControl::call(const QByteArray& request)
{
    const auto directory = socketDirectory();
    if (directory.isEmpty()) {
        std::fputs("error session-control-unavailable\n", stderr);
        return 1;
    }

    QLocalSocket socket;
    socket.connectToServer(directory + "/control");
    if (!socket.waitForConnected(TimeoutMs)) {
        if (socket.error() == QLocalSocket::ServerNotFoundError ||
                socket.error() == QLocalSocket::ConnectionRefusedError) {
            if (request == "status") {
                std::puts("idle");
                return 0;
            }
            std::fputs("error no-active-stream\n", stderr);
            return 1;
        }
        std::fputs("error session-control-unavailable\n", stderr);
        return 1;
    }

    socket.write(request + '\n');
    if (socket.bytesToWrite() != 0 && !socket.waitForBytesWritten(TimeoutMs)) {
        return 1;
    }
    QElapsedTimer timer;
    timer.start();
    while (!socket.canReadLine()) {
        const auto remaining = TimeoutMs - timer.elapsed();
        if (remaining <= 0 || !socket.waitForReadyRead(static_cast<int>(remaining))) {
            return 1;
        }
    }
    const auto result = socket.readLine();
    std::fputs(result.constData(), stdout);
    return result.isEmpty() || result.startsWith("error ");
}
#endif

void SessionControl::publishStream(bool active)
{
#ifdef HAVE_LOCAL_SESSION_CONTROL
    std::lock_guard<std::mutex> lock(streamMutex);
    if (nextStreamId == 0) {
        nextStreamId = static_cast<quintptr>(QRandomGenerator::global()->generate64()) >> 1;
    }
    streamId = active ? ++nextStreamId : 0;
#else
    Q_UNUSED(active);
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
