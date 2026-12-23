#include <QtTest>

#include "NowPlaying.h"
#include "PlaybackController.h"

using namespace mf;

namespace {
class SpyController : public IPlaybackController {
    public:
        int plays = 0;
        int pauses = 0;
        int nexts = 0;
        int prevs = 0;
        QStringList playing;
        int resumeAllCalls = 0;
        void play() override {
            ++plays;
        }
        void pause() override {
            ++pauses;
        }
        void next() override {
            ++nexts;
        }
        void previous() override {
            ++prevs;
        }
        QStringList pauseAllSessions() override {
            QStringList out = playing;
            playing.clear();
            return out;
        }
        int playingSessionCount() const override {
            return playing.size();
        }
        void resumeAllSessions() override {
            ++resumeAllCalls;
        }
};

TrackInfo makeTrack(const QString& title, const QString& artist, PlaybackState state = PlaybackState::Playing) {
    TrackInfo t;
    t.title = title;
    t.artist = artist;
    t.state = state;
    return t;
}
} // namespace

class NowPlayingQtTest : public QObject {
        Q_OBJECT

    private slots:
        void hasMediaReflectsTrack();
        void firstUpdateIsSilent();
        void autoAdvanceRaisesNextUp();
        void manualSkipRaisesTrackUpdated();
        void stateChangeRaisesTrackUpdated();
        void stoppingRaisesTrackUpdated();
        void playingTimerNotifiesOnlyProgress();
        void pausedTimelineUpdatesNotifyProgressImmediately();
        void transportForwardsToController();
        void transportSafeWithoutController();
        void pauseAllThenPlayAllRoundTrip();
        void manualPauseOfEverythingOffersPlayAll();
        void applyArtTogglesHasArt();
        void applyArtEmitsChangedOncePerNewImage();
        void trackUpdateWithArtworkEmitsChangedOnce();
};

void NowPlayingQtTest::hasMediaReflectsTrack() {
    NowPlaying np;
    QVERIFY(!np.hasMedia());
    np.applyTrack(makeTrack(QStringLiteral("Song"), QString()));
    QVERIFY(np.hasMedia());
    QCOMPARE(np.title(), QStringLiteral("Song"));
}

void NowPlayingQtTest::firstUpdateIsSilent() {
    NowPlaying np;
    QSignalSpy trackUpdated(&np, &NowPlaying::trackUpdated);
    QSignalSpy nextUp(&np, &NowPlaying::nextUpRequested);
    np.applyTrack(makeTrack(QStringLiteral("Song"), QStringLiteral("Band")));
    QCOMPARE(trackUpdated.count(), 0);
    QCOMPARE(nextUp.count(), 0);
}

void NowPlayingQtTest::autoAdvanceRaisesNextUp() {
    NowPlaying np;
    np.applyTrack(makeTrack(QStringLiteral("First"), QStringLiteral("Band")));
    QSignalSpy trackUpdated(&np, &NowPlaying::trackUpdated);
    QSignalSpy nextUp(&np, &NowPlaying::nextUpRequested);
    np.applyTrack(makeTrack(QStringLiteral("Second"), QStringLiteral("Band")));
    QCOMPARE(nextUp.count(), 1);
    QCOMPARE(trackUpdated.count(), 0);
}

void NowPlayingQtTest::manualSkipRaisesTrackUpdated() {
    NowPlaying np;
    np.applyTrack(makeTrack(QStringLiteral("First"), QStringLiteral("Band")));
    QSignalSpy trackUpdated(&np, &NowPlaying::trackUpdated);
    QSignalSpy nextUp(&np, &NowPlaying::nextUpRequested);
    np.noteMediaKey();
    np.applyTrack(makeTrack(QStringLiteral("Second"), QStringLiteral("Band")));
    QCOMPARE(trackUpdated.count(), 1);
    QCOMPARE(nextUp.count(), 0);
}

void NowPlayingQtTest::stateChangeRaisesTrackUpdated() {
    NowPlaying np;
    np.applyTrack(makeTrack(QStringLiteral("Song"), QStringLiteral("Band"), PlaybackState::Playing));
    QSignalSpy trackUpdated(&np, &NowPlaying::trackUpdated);
    np.applyTrack(makeTrack(QStringLiteral("Song"), QStringLiteral("Band"), PlaybackState::Paused));
    QCOMPARE(trackUpdated.count(), 1);
}

void NowPlayingQtTest::stoppingRaisesTrackUpdated() {
    NowPlaying np;
    np.applyTrack(makeTrack(QStringLiteral("Song"), QStringLiteral("Band")));
    QSignalSpy trackUpdated(&np, &NowPlaying::trackUpdated);
    QSignalSpy nextUp(&np, &NowPlaying::nextUpRequested);
    np.applyTrack(makeTrack(QString(), QString(), PlaybackState::Stopped));
    QCOMPARE(trackUpdated.count(), 1);
    QCOMPARE(nextUp.count(), 0);
}

void NowPlayingQtTest::playingTimerNotifiesOnlyProgress() {
    NowPlaying np;
    auto track = makeTrack(QStringLiteral("Song"), QStringLiteral("Band"));
    track.durationMs = 60000;
    np.applyTrack(track);
    const double initialProgress = np.progress();
    QSignalSpy changed(&np, &NowPlaying::changed);
    QSignalSpy progress(&np, &NowPlaying::progressChanged);

    QTRY_VERIFY_WITH_TIMEOUT(!progress.isEmpty(), 2000);
    QVERIFY(np.progress() > initialProgress);
    QCOMPARE(changed.count(), 0);
}

void NowPlayingQtTest::pausedTimelineUpdatesNotifyProgressImmediately() {
    NowPlaying np;
    QSignalSpy progress(&np, &NowPlaying::progressChanged);
    auto track = makeTrack(QStringLiteral("Song"), QStringLiteral("Band"), PlaybackState::Paused);
    track.durationMs = 60000;
    np.applyTrack(track);
    QCOMPARE(progress.count(), 1);
    QCOMPARE(np.duration(), QStringLiteral("1:00"));

    track.positionMs = 30000;
    np.applyTrack(track);
    QCOMPARE(progress.count(), 2);
    QCOMPARE(np.elapsed(), QStringLiteral("0:30"));
    QCOMPARE(np.progress(), 0.5);

    np.applyTrack({});
    QCOMPARE(progress.count(), 3);
    QCOMPARE(np.progress(), 0.0);
}

void NowPlayingQtTest::transportForwardsToController() {
    NowPlaying np;
    SpyController controller;
    np.setController(&controller);
    np.applyTrack(makeTrack(QStringLiteral("Song"), QStringLiteral("Band"), PlaybackState::Playing));
    np.playPause();
    np.next();
    np.previous();
    QCOMPARE(controller.pauses, 1);
    QCOMPARE(controller.nexts, 1);
    QCOMPARE(controller.prevs, 1);
}

void NowPlayingQtTest::transportSafeWithoutController() {
    NowPlaying np;
    np.playPause();
    np.next();
    np.previous();
    np.pauseAll();
    np.playAll();
    QVERIFY(!np.canResumeAll());
}

void NowPlayingQtTest::pauseAllThenPlayAllRoundTrip() {
    NowPlaying np;
    SpyController controller;
    controller.playing = {QStringLiteral("Spotify.exe"), QStringLiteral("chrome.exe")};
    np.setController(&controller);
    QSignalSpy resumeAll(&np, &NowPlaying::resumeAllChanged);

    np.pauseAll();
    QVERIFY(np.canResumeAll());
    QCOMPARE(resumeAll.count(), 1);

    np.playAll();
    QCOMPARE(controller.resumeAllCalls, 1);
    QVERIFY(!np.canResumeAll());
    QCOMPARE(resumeAll.count(), 2);
}

void NowPlayingQtTest::manualPauseOfEverythingOffersPlayAll() {
    NowPlaying np;
    SpyController controller;
    np.setController(&controller);

    controller.playing = {QStringLiteral("Spotify.exe")};
    np.applyTrack(makeTrack(QStringLiteral("Song"), QStringLiteral("Band"), PlaybackState::Playing));
    QVERIFY(!np.canResumeAll());

    controller.playing.clear();
    np.applyTrack(makeTrack(QStringLiteral("Song"), QStringLiteral("Band"), PlaybackState::Paused));
    QVERIFY(np.canResumeAll());

    np.playAll();
    QCOMPARE(controller.resumeAllCalls, 1);
}

void NowPlayingQtTest::applyArtTogglesHasArt() {
    NowPlaying np;
    QVERIFY(!np.hasArt());
    QVERIFY(np.artSource().isEmpty());
    QImage img(4, 4, QImage::Format_ARGB32);
    img.fill(Qt::blue);
    np.applyArt(img);
    QVERIFY(np.hasArt());
    QVERIFY(!np.artSource().isEmpty());
    np.applyArt(QImage());
    QVERIFY(!np.hasArt());
}

void NowPlayingQtTest::applyArtEmitsChangedOncePerNewImage() {
    NowPlaying np;
    QImage img(4, 4, QImage::Format_ARGB32);
    img.fill(Qt::blue);
    QSignalSpy changed(&np, &NowPlaying::changed);
    np.applyArt(img);
    QCOMPARE(changed.count(), 1);
    np.applyArt(img);
    QCOMPARE(changed.count(), 1);
}

void NowPlayingQtTest::trackUpdateWithArtworkEmitsChangedOnce() {
    NowPlaying np;
    np.applyTrack(makeTrack(QStringLiteral("First"), QStringLiteral("Band")));
    QImage img(4, 4, QImage::Format_ARGB32);
    img.fill(Qt::red);
    np.applyArt(img);
    QSignalSpy changed(&np, &NowPlaying::changed);
    np.applyTrack(makeTrack(QStringLiteral("Second"), QStringLiteral("Band")));
    QCOMPARE(changed.count(), 1);
    QVERIFY(!np.hasArt());
}

QTEST_GUILESS_MAIN(NowPlayingQtTest)
#include "NowPlayingQtTest.moc"
