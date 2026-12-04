#pragma once

#include <QImage>
#include <QObject>

#include "PlaybackController.h"
#include "TrackInfo.h"

// Puts two media sources behind one controller: the system media sessions and
// muted playback reported by the browser extension. The browser source is one
// more entry at the end of the session list, so it can be switched to like any
// other player.
class MediaSourceRouter : public QObject, public mf::IPlaybackController {
        Q_OBJECT

    public:
        explicit MediaSourceRouter(QObject* parent = nullptr);

        void setSystemController(mf::IPlaybackController* system);
        void setBrowserController(mf::IPlaybackController* browser);

        void play() override;
        void pause() override;
        void next() override;
        void previous() override;
        void seek(qint64 positionMs) override;
        void setRepeatMode(int mode) override;
        void setShuffle(bool on) override;
        int sessionCount() const override;
        int selectedSessionIndex() const override;
        void cycleSession(int delta) override;
        QStringList pauseAllSessions() override;
        int playingSessionCount() const override;
        void resumeAllSessions() override;

        bool browserSelected() const;

    public slots:
        void applySystemTrack(const mf::TrackInfo& track);
        void applySystemArt(const QImage& art);
        void applyBrowserMedia(const mf::TrackInfo& track, const QImage& art);
        void clearBrowserMedia();

    signals:
        // Track and art of the selected source.
        void trackChanged(const mf::TrackInfo& track);
        void artChanged(const QImage& art);
        void sessionsChanged();

    private:
        bool systemHasSession() const;
        int systemSessionCount() const;
        void select(bool browser);
        mf::IPlaybackController* selected() const;

        mf::IPlaybackController* m_system = nullptr;
        mf::IPlaybackController* m_browser = nullptr;
        mf::TrackInfo m_systemTrack;
        QImage m_systemArt;
        mf::TrackInfo m_browserTrack;
        QImage m_browserArt;
        bool m_browserActive = false;
        bool m_browserSelected = false;
        // The user chose between the browser and a system session. No automatic switch until the muted playback ends.
        bool m_manual = false;
};
