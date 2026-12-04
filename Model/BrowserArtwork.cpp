#include "BrowserArtwork.h"

namespace mf {

namespace {
bool isChromiumWebAppId(const QString& source, const QString& browser) {
    const QString prefix = browser + QStringLiteral("._crx_");
    if(source.size() != prefix.size() + 32 || !source.startsWith(prefix))
        return false;
    for(int i = prefix.size(); i < source.size(); ++i) {
        const char16_t c = source.at(i).unicode();
        if(c < u'a' || c > u'p')
            return false;
    }
    return true;
}
} // namespace

bool matchesBrowserArtwork(const TrackInfo& track, const QString& browser, const QString& tabTitle,
                           int audibleTabCount, const QStringList& firefoxAppIds) {
     if(track.state == PlaybackState::Stopped || audibleTabCount < 0 || audibleTabCount > 1 ||
         (track.state == PlaybackState::Paused && audibleTabCount != 0))
        return false;

    QString source = track.sourceApp.trimmed().toLower();
    source.replace(QLatin1Char('\\'), QLatin1Char('/'));
    source = source.mid(source.lastIndexOf(QLatin1Char('/')) + 1);
    if(browser != QStringLiteral("chrome") && browser != QStringLiteral("msedge") &&
         browser != QStringLiteral("firefox") && browser != QStringLiteral("brave"))
        return false;
    const bool executable = source == browser || source == browser + QStringLiteral(".exe");
    const bool registeredFirefox = browser == QStringLiteral("firefox") &&
                                   firefoxAppIds.contains(source, Qt::CaseInsensitive);
    const bool webApp = !executable && !registeredFirefox && browser != QStringLiteral("firefox") &&
                        isChromiumWebAppId(source, browser);
    if(!executable && !webApp && !registeredFirefox)
        return false;

    const QString title = track.title.simplified();
    return !title.isEmpty() && tabTitle.simplified().contains(title, Qt::CaseInsensitive);
}

TrackInfo browserMediaTrack(const QString& browser, const BrowserMediaSample& sample, qint64 nowMs) {
    // The page reports again every 15 s while it plays. An older sample is not trusted further.
    constexpr qint64 kMaxSampleAgeMs = 60000;

    TrackInfo track;
    track.title = sample.title;
    track.artist = sample.artist;
    track.album = sample.album;
    // Same form as a browser's own session, so player filters and tab artwork treat it alike.
    track.sourceApp = browser + QStringLiteral(".exe");
    track.state = sample.playing ? PlaybackState::Playing : PlaybackState::Paused;
    track.durationMs = qRound64(sample.durationSeconds * 1000.0);
    track.playbackRate = sample.rate > 0 ? sample.rate : 1.0;
    track.canSeek = track.durationMs > 0;

    qint64 position = qRound64(sample.positionSeconds * 1000.0);
    if(sample.playing && sample.sampledAtMs > 0 && nowMs > sample.sampledAtMs)
        position += qRound64(qMin(nowMs - sample.sampledAtMs, kMaxSampleAgeMs) * track.playbackRate);
    if(track.durationMs > 0)
        position = qMin(position, track.durationMs);
    track.positionMs = qMax<qint64>(0, position);
    track.timelineUpdatedMs = nowMs;
    return track;
}

}