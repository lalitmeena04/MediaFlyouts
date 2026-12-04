#include "MediaSourceRouter.h"

#include "Logging.h"

namespace {
bool sameTrack(const mf::TrackInfo& a, const mf::TrackInfo& b) {
    return a.title == b.title && a.artist == b.artist && a.album == b.album && a.sourceApp == b.sourceApp;
}

bool isPlaying(const mf::TrackInfo& track) {
    return track.state == mf::PlaybackState::Playing;
}
} // namespace

MediaSourceRouter::MediaSourceRouter(QObject* parent) : QObject(parent) {}

void MediaSourceRouter::setSystemController(mf::IPlaybackController* system) {
    m_system = system;
}

void MediaSourceRouter::setBrowserController(mf::IPlaybackController* browser) {
    m_browser = browser;
}

bool MediaSourceRouter::browserSelected() const {
    return m_browserSelected;
}

bool MediaSourceRouter::systemHasSession() const {
    // The system provider publishes an empty track when no session is left.
    return !m_systemTrack.sourceApp.isEmpty() || !m_systemTrack.title.isEmpty() || !m_systemTrack.artist.isEmpty();
}

int MediaSourceRouter::systemSessionCount() const {
    if(!systemHasSession())
        return 0;
    return m_system ? qMax(1, m_system->sessionCount()) : 1;
}

mf::IPlaybackController* MediaSourceRouter::selected() const {
    return m_browserSelected ? m_browser : m_system;
}

void MediaSourceRouter::select(bool browser) {
    m_browserSelected = browser;
    TRC_DEBUG("media router: selected {} source", browser ? "browser" : "system");
    emit trackChanged(browser ? m_browserTrack : m_systemTrack);
    emit artChanged(browser ? m_browserArt : m_systemArt);
    emit sessionsChanged();
}

void MediaSourceRouter::applySystemTrack(const mf::TrackInfo& track) {
    const bool hadSession = systemHasSession();
    const bool startedPlaying = isPlaying(track) && (!isPlaying(m_systemTrack) || !sameTrack(track, m_systemTrack));
    m_systemTrack = track;

    if(!m_browserSelected) {
        if(!systemHasSession() && m_browserActive) {
            // The last system session closed. The muted playback is what is left.
            m_manual = false;
            select(true);
            return;
        }
        emit trackChanged(track);
    } else if(startedPlaying && !m_manual) {
        // Audible playback started. It takes over, as a new system session would.
        select(false);
        return;
    }
    if(hadSession != systemHasSession())
        emit sessionsChanged();
}

void MediaSourceRouter::applySystemArt(const QImage& art) {
    m_systemArt = art;
    if(!m_browserSelected)
        emit artChanged(art);
}

void MediaSourceRouter::applyBrowserMedia(const mf::TrackInfo& track, const QImage& art) {
    const bool wasActive = m_browserActive;
    const bool startedPlaying = isPlaying(track) && (!wasActive || !isPlaying(m_browserTrack));
    m_browserActive = true;
    m_browserTrack = track;
    m_browserArt = art;

    if(m_browserSelected) {
        emit trackChanged(track);
        emit artChanged(art);
    } else if(!systemHasSession() || (startedPlaying && !m_manual && !isPlaying(m_systemTrack))) {
        select(true);
        return;
    }
    if(!wasActive)
        emit sessionsChanged();
}

void MediaSourceRouter::clearBrowserMedia() {
    if(!m_browserActive)
        return;
    m_browserActive = false;
    m_browserTrack = mf::TrackInfo();
    m_browserArt = QImage();
    m_manual = false;
    if(m_browserSelected) {
        select(false);
        return;
    }
    emit sessionsChanged();
}

void MediaSourceRouter::play() {
    if(auto* controller = selected())
        controller->play();
}

void MediaSourceRouter::pause() {
    if(auto* controller = selected())
        controller->pause();
}

void MediaSourceRouter::next() {
    if(auto* controller = selected())
        controller->next();
}

void MediaSourceRouter::previous() {
    if(auto* controller = selected())
        controller->previous();
}

void MediaSourceRouter::seek(qint64 positionMs) {
    if(auto* controller = selected())
        controller->seek(positionMs);
}

void MediaSourceRouter::setRepeatMode(int mode) {
    if(auto* controller = selected())
        controller->setRepeatMode(mode);
}

void MediaSourceRouter::setShuffle(bool on) {
    if(auto* controller = selected())
        controller->setShuffle(on);
}

int MediaSourceRouter::sessionCount() const {
    return qMax(1, systemSessionCount() + (m_browserActive ? 1 : 0));
}

int MediaSourceRouter::selectedSessionIndex() const {
    if(m_browserSelected)
        return systemSessionCount();
    return m_system ? m_system->selectedSessionIndex() : 0;
}

void MediaSourceRouter::cycleSession(int delta) {
    const int systemCount = systemSessionCount();
    const int total = systemCount + (m_browserActive ? 1 : 0);
    if(total <= 1 || delta == 0)
        return;
    const int current = selectedSessionIndex();
    const int target = ((current + delta) % total + total) % total;
    if(target == current)
        return;

    // A choice between the browser and a system session. It ends with the muted playback.
    m_manual = m_browserActive;
    if(m_browserActive && target == systemCount) {
        select(true);
        return;
    }
    const int systemIndex = m_system ? m_system->selectedSessionIndex() : 0;
    if(m_system && target != systemIndex) {
        // The system source publishes the track of its new session itself.
        m_browserSelected = false;
        m_system->cycleSession(target - systemIndex);
        emit sessionsChanged();
    } else if(m_browserSelected) {
        select(false);
    }
}

QStringList MediaSourceRouter::pauseAllSessions() {
    return m_system ? m_system->pauseAllSessions() : QStringList();
}

int MediaSourceRouter::playingSessionCount() const {
    return m_system ? m_system->playingSessionCount() : 0;
}

void MediaSourceRouter::resumeAllSessions() {
    if(m_system)
        m_system->resumeAllSessions();
}
