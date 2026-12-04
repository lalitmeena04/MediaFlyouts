#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <QImage>

#include "MediaSourceRouter.h"

using namespace mf;
using ::testing::NiceMock;
using ::testing::Return;

namespace {
class MockController : public IPlaybackController {
    public:
        MOCK_METHOD(void, play, (), (override));
        MOCK_METHOD(void, pause, (), (override));
        MOCK_METHOD(void, next, (), (override));
        MOCK_METHOD(void, previous, (), (override));
        MOCK_METHOD(void, seek, (qint64), (override));
        MOCK_METHOD(int, sessionCount, (), (const, override));
        MOCK_METHOD(int, selectedSessionIndex, (), (const, override));
        MOCK_METHOD(void, cycleSession, (int), (override));
};

TrackInfo track(const QString& title, const QString& app, PlaybackState state = PlaybackState::Playing) {
    TrackInfo t;
    t.title = title;
    t.sourceApp = app;
    t.state = state;
    return t;
}

// Router with both sources and a record of what it publishes.
struct Fixture {
        NiceMock<MockController> system;
        NiceMock<MockController> browser;
        MediaSourceRouter router;
        QStringList titles;
        int sessionChanges = 0;

        Fixture() {
            ON_CALL(system, sessionCount()).WillByDefault(Return(1));
            ON_CALL(system, selectedSessionIndex()).WillByDefault(Return(0));
            router.setSystemController(&system);
            router.setBrowserController(&browser);
            QObject::connect(&router, &MediaSourceRouter::trackChanged, &router,
                             [this](const TrackInfo& t) { titles << t.title; });
            QObject::connect(&router, &MediaSourceRouter::sessionsChanged, &router, [this] { ++sessionChanges; });
        }
};
} // namespace

TEST(MediaSourceRouterTest, MutedPlaybackIsShownWhenNoSystemSessionExists) {
    Fixture f;
    f.router.applyBrowserMedia(track("Muted song", "brave.exe"), QImage());

    EXPECT_TRUE(f.router.browserSelected());
    EXPECT_EQ(f.titles, QStringList{"Muted song"});
    EXPECT_EQ(f.router.sessionCount(), 1);
    EXPECT_EQ(f.router.selectedSessionIndex(), 0);

    EXPECT_CALL(f.browser, pause()).Times(1);
    EXPECT_CALL(f.browser, seek(42000)).Times(1);
    EXPECT_CALL(f.system, pause()).Times(0);
    f.router.pause();
    f.router.seek(42000);
}

TEST(MediaSourceRouterTest, MutedPlaybackIsAnExtraSourceWhileAnotherPlayerPlays) {
    Fixture f;
    f.router.applySystemTrack(track("Loud song", "Spotify.exe"));
    f.router.applyBrowserMedia(track("Muted song", "brave.exe"), QImage());

    EXPECT_FALSE(f.router.browserSelected());
    EXPECT_EQ(f.titles, QStringList{"Loud song"});
    EXPECT_EQ(f.router.sessionCount(), 2);
    EXPECT_EQ(f.router.selectedSessionIndex(), 0);
    EXPECT_EQ(f.sessionChanges, 2);

    // Further reports of the unselected source change nothing on screen.
    f.router.applyBrowserMedia(track("Muted song 2", "brave.exe"), QImage());
    EXPECT_EQ(f.titles, QStringList{"Loud song"});

    EXPECT_CALL(f.system, next()).Times(1);
    EXPECT_CALL(f.browser, next()).Times(0);
    f.router.next();
}

TEST(MediaSourceRouterTest, CyclingReachesTheBrowserSourceAfterTheSystemSessions) {
    Fixture f;
    ON_CALL(f.system, sessionCount()).WillByDefault(Return(2));
    ON_CALL(f.system, selectedSessionIndex()).WillByDefault(Return(1));
    f.router.applySystemTrack(track("Loud song", "Spotify.exe"));
    f.router.applyBrowserMedia(track("Muted song", "brave.exe"), QImage());
    ASSERT_EQ(f.router.sessionCount(), 3);

    EXPECT_CALL(f.system, cycleSession(::testing::_)).Times(0);
    f.router.cycleSession(1);
    EXPECT_TRUE(f.router.browserSelected());
    EXPECT_EQ(f.router.selectedSessionIndex(), 2);
    EXPECT_EQ(f.titles.last(), QStringLiteral("Muted song"));
    ::testing::Mock::VerifyAndClearExpectations(&f.system);

    // Forward from the browser source wraps to the first system session. The system is on its second one.
    EXPECT_CALL(f.system, cycleSession(-1)).Times(1);
    f.router.cycleSession(1);
    EXPECT_FALSE(f.router.browserSelected());
    ::testing::Mock::VerifyAndClearExpectations(&f.system);

    // Back from the selected system session returns to the browser source without moving the system selection.
    ON_CALL(f.system, selectedSessionIndex()).WillByDefault(Return(0));
    EXPECT_CALL(f.system, cycleSession(::testing::_)).Times(0);
    f.router.cycleSession(-1);
    EXPECT_TRUE(f.router.browserSelected());
}

TEST(MediaSourceRouterTest, StartingMutedPlaybackTakesOverFromAPausedPlayer) {
    Fixture f;
    f.router.applySystemTrack(track("Paused song", "Spotify.exe", PlaybackState::Paused));
    f.router.applyBrowserMedia(track("Muted song", "brave.exe"), QImage());
    EXPECT_TRUE(f.router.browserSelected());

    // Pausing it from the card must not flip back to the paused player.
    f.router.applyBrowserMedia(track("Muted song", "brave.exe", PlaybackState::Paused), QImage());
    f.router.applySystemTrack(track("Paused song", "Spotify.exe", PlaybackState::Paused));
    EXPECT_TRUE(f.router.browserSelected());
    EXPECT_EQ(f.titles.last(), QStringLiteral("Muted song"));

    // Audible playback starts: it takes over.
    f.router.applySystemTrack(track("Paused song", "Spotify.exe", PlaybackState::Playing));
    EXPECT_FALSE(f.router.browserSelected());
    EXPECT_EQ(f.titles.last(), QStringLiteral("Paused song"));
}

TEST(MediaSourceRouterTest, AManualChoiceHoldsUntilTheMutedPlaybackEnds) {
    Fixture f;
    f.router.applySystemTrack(track("Paused song", "Spotify.exe", PlaybackState::Paused));
    f.router.applyBrowserMedia(track("Muted song", "brave.exe", PlaybackState::Paused), QImage());
    ASSERT_FALSE(f.router.browserSelected());

    // The user picks the browser source. A player that starts must not take it away.
    f.router.cycleSession(1);
    f.router.applySystemTrack(track("Paused song", "Spotify.exe", PlaybackState::Playing));
    EXPECT_TRUE(f.router.browserSelected());

    // The user goes back to the player. Muted playback that starts must not take over.
    f.router.cycleSession(1);
    f.router.applySystemTrack(track("Paused song", "Spotify.exe", PlaybackState::Paused));
    f.router.applyBrowserMedia(track("Muted song", "brave.exe", PlaybackState::Playing), QImage());
    EXPECT_FALSE(f.router.browserSelected());

    // A new muted playback starts fresh.
    f.router.clearBrowserMedia();
    f.router.applyBrowserMedia(track("Other muted song", "brave.exe"), QImage());
    EXPECT_TRUE(f.router.browserSelected());
}

TEST(MediaSourceRouterTest, FallsBackToTheOtherSourceWhenTheShownOneGoesAway) {
    Fixture f;
    QImage cover(2, 2, QImage::Format_ARGB32);
    cover.fill(Qt::red);
    QList<QImage> arts;
    QObject::connect(&f.router, &MediaSourceRouter::artChanged, &f.router, [&arts](const QImage& a) { arts << a; });

    f.router.applySystemTrack(track("Loud song", "Spotify.exe"));
    f.router.applyBrowserMedia(track("Muted song", "brave.exe"), cover);
    // The player closes: the muted playback is what is left.
    f.router.applySystemTrack(TrackInfo());
    f.router.applySystemArt(QImage());
    EXPECT_TRUE(f.router.browserSelected());
    EXPECT_EQ(f.titles.last(), QStringLiteral("Muted song"));
    EXPECT_EQ(arts.last(), cover);
    EXPECT_EQ(f.router.sessionCount(), 1);

    // The page is unmuted or closed: nothing is left.
    f.router.clearBrowserMedia();
    EXPECT_FALSE(f.router.browserSelected());
    EXPECT_TRUE(f.titles.last().isEmpty());
    EXPECT_TRUE(arts.last().isNull());
}

TEST(MediaSourceRouterTest, WorksWithoutControllers) {
    MediaSourceRouter router;
    router.applyBrowserMedia(track("Muted song", "brave.exe"), QImage());
    router.play();
    router.cycleSession(1);
    router.applySystemTrack(track("Loud song", "Spotify.exe"));
    router.cycleSession(1);
    EXPECT_EQ(router.sessionCount(), 2);
    EXPECT_TRUE(router.pauseAllSessions().isEmpty());
}
