#include "BrowserArtworkBridge.h"

#include <QBuffer>
#include <QDateTime>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QTimer>

#include "BrowserArtwork.h"
#include "Logging.h"

namespace {
constexpr int kMaxMessageBytes = 128 * 1024;
constexpr int kMaxImageDimension = 512;
constexpr int kClientTimeoutMs = 90000;
constexpr double kMaxMediaSeconds = 1000000.0;

// False for data that is not a small valid image. Empty text is valid and gives no image.
bool decodeImage(const QString& encoded, QImage& image) {
    if(encoded.isEmpty())
        return true;
    const auto bytes = QByteArray::fromBase64Encoding(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if(!bytes)
        return false;
    QBuffer buffer;
    buffer.setData(bytes.decoded);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QSize size = reader.size();
    if(!size.isValid() || size.width() > kMaxImageDimension || size.height() > kMaxImageDimension)
        return false;
    image = reader.read();
    return !image.isNull();
}
}

BrowserArtworkBridge::BrowserArtworkBridge(QObject* parent) : QObject(parent) {
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &BrowserArtworkBridge::acceptConnections);
}

bool BrowserArtworkBridge::start(const QString& name) {
    if(!m_server.listen(name)) {
        LOG_WARN("browser artwork: cannot start local server: {}", m_server.errorString().toStdString());
        return false;
    }
    return true;
}

void BrowserArtworkBridge::pauseAllBrowserTabs() {
    const QByteArray command = R"({"command":"pauseAudibleTabs"})" "\n";
    int sent = 0;
    for(auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        for(QLocalSocket* socket : it.value()) {
            if(!socket || socket->state() != QLocalSocket::ConnectedState)
                continue;
            if(socket->write(command) < 0) {
                LOG_WARN("browser artwork: could not send pause command to {}", it.key().toStdString());
                continue;
            }
            ++sent;
        }
    }
    LOG_DEBUG("browser artwork: pause command sent to {} extension(s)", sent);
}

void BrowserArtworkBridge::acceptConnections() {
    while(m_server.hasPendingConnections()) {
        auto* socket = m_server.nextPendingConnection();
        socket->setReadBufferSize(kMaxMessageBytes + 1);
        auto* timer = new QTimer(socket);
        timer->setSingleShot(true);
        timer->start(kClientTimeoutMs);
        connect(timer, &QTimer::timeout, socket, &QLocalSocket::disconnectFromServer);
        connect(socket, &QLocalSocket::readyRead, this, [this, socket, timer] {
            timer->start(kClientTimeoutMs);
            readMessages(socket);
        });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
            if(socket == m_mediaSocket)
                clearMedia();
            const QString browser = socket->property("browser").toString();
            if(m_clients.contains(browser)) {
                m_clients[browser].remove(socket);
                if(m_clients[browser].isEmpty())
                    m_clients.remove(browser);
                emit browserDisconnected(browser);
            }
            socket->deleteLater();
        });
    }
}

void BrowserArtworkBridge::readMessages(QLocalSocket* socket) {
    QByteArray pending = socket->property("pending").toByteArray();
    pending.append(socket->readAll());
    while(true) {
        const qsizetype end = pending.indexOf('\n');
        if(end < 0)
            break;
        if(end > kMaxMessageBytes || !handleMessage(socket, pending.left(end))) {
            LOG_WARN("browser artwork: rejected invalid client message");
            socket->disconnectFromServer();
            return;
        }
        pending.remove(0, end + 1);
    }
    if(pending.size() > kMaxMessageBytes) {
        LOG_WARN("browser artwork: client message exceeds limit");
        socket->disconnectFromServer();
        return;
    }
    socket->setProperty("pending", pending);
}

bool BrowserArtworkBridge::handleMessage(QLocalSocket* socket, const QByteArray& message) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(message, &error);
    if(error.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonObject object = document.object();
    const QString browser = object.value(QStringLiteral("browser")).toString();
    if(browser != QStringLiteral("chrome") && browser != QStringLiteral("msedge") &&
         browser != QStringLiteral("firefox") && browser != QStringLiteral("brave"))
        return false;
    const QString previous = socket->property("browser").toString();
    if(!previous.isEmpty() && previous != browser)
        return false;
    const QString title = object.value(QStringLiteral("title")).toString();
    const QString siteHost = object.value(QStringLiteral("siteHost")).toString();
    const int count = object.value(QStringLiteral("audibleCount")).toInt(-1);
    if(title.size() > 2048 || siteHost.size() > 253 || count < 0 || count > 1000)
        return false;

    QImage image;
    if(!decodeImage(object.value(QStringLiteral("icon")).toString(), image))
        return false;
    bool hasMedia = false;
    mf::TrackInfo mediaTrack;
    QString mediaArtEncoded;
    QImage mediaArt;
    if(!parseMedia(object.value(QStringLiteral("media")), browser, hasMedia, mediaTrack, mediaArtEncoded, mediaArt))
        return false;
    socket->setProperty("browser", browser);
    m_clients[browser].insert(socket);
    LOG_DEBUG("browser artwork: browser={} audible={} image={} clients={}", browser.toStdString(), count,
              !image.isNull(), m_clients.value(browser).size());
    if(m_clients.value(browser).size() == 1)
        emit artworkReceived(browser, title, siteHost, count, image);
    else
        emit browserDisconnected(browser);

    if(hasMedia) {
        if(m_mediaSocket != socket)
            LOG_DEBUG("browser media: muted playback reported by {}", browser.toStdString());
        m_mediaSocket = socket;
        m_mediaArtEncoded = mediaArtEncoded;
        m_mediaArt = mediaArt;
        emit mediaChanged(mediaTrack, m_mediaArt);
    } else if(socket == m_mediaSocket) {
        clearMedia();
    }
    return true;
}

bool BrowserArtworkBridge::parseMedia(const QJsonValue& value, const QString& browser, bool& present,
                                      mf::TrackInfo& track, QString& encodedArt, QImage& art) const {
    present = false;
    if(value.isUndefined() || value.isNull())
        return true;
    if(!value.isObject())
        return false;
    const QJsonObject media = value.toObject();
    mf::BrowserMediaSample sample;
    sample.title = media.value(QStringLiteral("title")).toString();
    sample.artist = media.value(QStringLiteral("artist")).toString();
    sample.album = media.value(QStringLiteral("album")).toString();
    sample.playing = media.value(QStringLiteral("playing")).toBool();
    sample.positionSeconds = media.value(QStringLiteral("position")).toDouble();
    sample.durationSeconds = media.value(QStringLiteral("duration")).toDouble();
    sample.rate = media.value(QStringLiteral("rate")).toDouble(1.0);
    sample.sampledAtMs = static_cast<qint64>(media.value(QStringLiteral("sampledAt")).toDouble());
    if(sample.title.size() > 2048 || sample.artist.size() > 1024 || sample.album.size() > 1024)
        return false;
    if(!(sample.positionSeconds >= 0 && sample.positionSeconds <= kMaxMediaSeconds) ||
       !(sample.durationSeconds >= 0 && sample.durationSeconds <= kMaxMediaSeconds) ||
       !(sample.rate > 0 && sample.rate <= 16))
        return false;

    encodedArt = media.value(QStringLiteral("art")).toString();
    if(encodedArt == m_mediaArtEncoded)
        art = m_mediaArt;
    else if(!decodeImage(encodedArt, art))
        return false;

    // Nothing to show without a title or artist.
    present = !sample.title.isEmpty() || !sample.artist.isEmpty();
    track = mf::browserMediaTrack(browser, sample, QDateTime::currentMSecsSinceEpoch());
    return true;
}

void BrowserArtworkBridge::clearMedia() {
    LOG_DEBUG("browser media: muted playback ended");
    m_mediaSocket = nullptr;
    m_mediaArtEncoded.clear();
    m_mediaArt = QImage();
    emit mediaCleared();
}

void BrowserArtworkBridge::sendMediaCommand(const QString& action, double positionSeconds) {
    if(!m_mediaSocket || m_mediaSocket->state() != QLocalSocket::ConnectedState) {
        LOG_DEBUG("browser media: no muted playback for command {}", action.toStdString());
        return;
    }
    QJsonObject command{{QStringLiteral("command"), QStringLiteral("media")}, {QStringLiteral("action"), action}};
    if(positionSeconds >= 0)
        command.insert(QStringLiteral("position"), positionSeconds);
    if(m_mediaSocket->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n') < 0)
        LOG_WARN("browser media: could not send command {}", action.toStdString());
    else
        LOG_DEBUG("browser media: sent command {}", action.toStdString());
}

void BrowserArtworkBridge::play() {
    sendMediaCommand(QStringLiteral("play"));
}

void BrowserArtworkBridge::pause() {
    sendMediaCommand(QStringLiteral("pause"));
}

void BrowserArtworkBridge::next() {
    sendMediaCommand(QStringLiteral("next"));
}

void BrowserArtworkBridge::previous() {
    sendMediaCommand(QStringLiteral("previous"));
}

void BrowserArtworkBridge::seek(qint64 positionMs) {
    sendMediaCommand(QStringLiteral("seek"), qMax<qint64>(0, positionMs) / 1000.0);
}

BrowserArtworkBridge::~BrowserArtworkBridge() {
    for(const auto& clients : m_clients) {
        for(QLocalSocket* socket : clients)
            disconnect(socket, nullptr, this, nullptr);
    }
    m_server.close();
}