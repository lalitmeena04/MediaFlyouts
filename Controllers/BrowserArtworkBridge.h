#pragma once

#include <QHash>
#include <QImage>
#include <QLocalServer>
#include <QObject>
#include <QPointer>
#include <QSet>

#include "PlaybackController.h"
#include "TrackInfo.h"

class QJsonValue;
class QLocalSocket;

// Local server for the browser extension's native host. Besides tab artwork it
// carries muted playback: browsers publish no system media session for it, so
// the extension reports it and takes transport commands for it here.
class BrowserArtworkBridge : public QObject, public mf::IPlaybackController {
        Q_OBJECT

    public:
        explicit BrowserArtworkBridge(QObject* parent = nullptr);
        ~BrowserArtworkBridge() override;
        bool start(const QString& name = QStringLiteral("MediaFlyouts.browserArtwork"));
        void pauseAllBrowserTabs();

        // Transport commands for the muted playback reported last.
        void play() override;
        void pause() override;
        void next() override;
        void previous() override;
        void seek(qint64 positionMs) override;

    signals:
        void artworkReceived(const QString& browser, const QString& title, const QString& siteHost,
                             int audibleTabCount, const QImage& image);
        void browserDisconnected(const QString& browser);
        void mediaChanged(const mf::TrackInfo& track, const QImage& art);
        void mediaCleared();

    private:
        void acceptConnections();
        void readMessages(QLocalSocket* socket);
        bool handleMessage(QLocalSocket* socket, const QByteArray& message);
        bool parseMedia(const QJsonValue& value, const QString& browser, bool& present, mf::TrackInfo& track,
                        QString& encodedArt, QImage& art) const;
        void clearMedia();
        void sendMediaCommand(const QString& action, double positionSeconds = -1);

        QHash<QString, QSet<QLocalSocket*>> m_clients;
        QLocalServer m_server;
        QPointer<QLocalSocket> m_mediaSocket;
        // Art decoded once per image. A new QImage per message would look like new art.
        QString m_mediaArtEncoded;
        QImage m_mediaArt;
};