#include <gtest/gtest.h>

#include "BrowserArtwork.h"

using namespace mf;

TEST(BrowserArtworkTest, MatchesPlayingBrowserWithOneAudibleTab) {
    TrackInfo track;
    track.sourceApp = "C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe";
    track.title = "A Song";
    track.state = PlaybackState::Playing;
    EXPECT_TRUE(matchesBrowserArtwork(track, "chrome", "a song - Music", 1));
}

TEST(BrowserArtworkTest, MatchesBrowserAppUserModelIdWithoutExeSuffix) {
    TrackInfo track;
    track.sourceApp = "Chrome";
    track.title = "A Song";
    track.state = PlaybackState::Playing;
    EXPECT_TRUE(matchesBrowserArtwork(track, "chrome", "A Song - Site", 1));
    EXPECT_FALSE(matchesBrowserArtwork(track, "msedge", "A Song - Site", 1));
}

TEST(BrowserArtworkTest, RejectsAmbiguousOrUnrelatedTabs) {
    TrackInfo track;
    track.sourceApp = "msedge.exe";
    track.title = "A Song";
    track.state = PlaybackState::Playing;
    EXPECT_FALSE(matchesBrowserArtwork(track, "msedge", "A Song", 2));
    EXPECT_FALSE(matchesBrowserArtwork(track, "msedge", "Another Song", 1));
    EXPECT_FALSE(matchesBrowserArtwork(track, "chrome", "A Song", 1));
    EXPECT_TRUE(matchesBrowserArtwork(track, "msedge", "A Song", 0));
    track.title.clear();
    EXPECT_FALSE(matchesBrowserArtwork(track, "msedge", "A Song", 1));
}

TEST(BrowserArtworkTest, KeepsPausedArtworkWhenNoTabsAreAudible) {
    TrackInfo track;
    track.sourceApp = "firefox.exe";
    track.title = "A Song";
    track.state = PlaybackState::Paused;
    EXPECT_TRUE(matchesBrowserArtwork(track, "firefox", "A Song", 0));
    EXPECT_FALSE(matchesBrowserArtwork(track, "firefox", "A Song", 1));
    track.state = PlaybackState::Stopped;
    EXPECT_FALSE(matchesBrowserArtwork(track, "firefox", "A Song", 0));
    track.state = PlaybackState::Playing;
    track.sourceApp = "other.exe";
    EXPECT_FALSE(matchesBrowserArtwork(track, "other", "A Song", 1));
}

TEST(BrowserArtworkTest, MatchesChromiumWebAppIdsWithoutAcceptingSimilarApps) {
    TrackInfo track;
    track.sourceApp = "Chrome._crx_abcdefghijklmnopabcdefghijklmnop";
    track.title = "A Song";
    track.state = PlaybackState::Playing;
    EXPECT_TRUE(matchesBrowserArtwork(track, "chrome", "A Song - Site", 1));
    track.sourceApp = "MSEdge._crx_abcdefghijklmnopabcdefghijklmnop";
    EXPECT_TRUE(matchesBrowserArtwork(track, "msedge", "A Song - Site", 1));
    EXPECT_FALSE(matchesBrowserArtwork(track, "chrome", "A Song - Site", 1));
    track.sourceApp = "Chrome._crx_not-an-id";
    EXPECT_FALSE(matchesBrowserArtwork(track, "chrome", "A Song - Site", 1));
}

TEST(BrowserArtworkTest, MatchesBraveWithoutTreatingItAsChrome) {
    TrackInfo track;
    track.sourceApp = "brave.exe";
    track.title = "A Song";
    track.state = PlaybackState::Playing;
    EXPECT_TRUE(matchesBrowserArtwork(track, "brave", "A Song - Site", 1));
    EXPECT_FALSE(matchesBrowserArtwork(track, "chrome", "A Song - Site", 1));
    track.sourceApp = "Brave";
    EXPECT_TRUE(matchesBrowserArtwork(track, "brave", "A Song - Site", 1));
}

TEST(BrowserArtworkTest, MatchesOnlyRegisteredFirefoxAppIds) {
    TrackInfo track;
    track.sourceApp = "ABCDEF1234567890";
    track.title = "Video";
    track.state = PlaybackState::Playing;
    EXPECT_FALSE(matchesBrowserArtwork(track, "firefox", "Video", 1));
    EXPECT_TRUE(matchesBrowserArtwork(track, "firefox", "Video", 1, {QStringLiteral("abcdef1234567890")}));
    EXPECT_FALSE(matchesBrowserArtwork(track, "chrome", "Video", 1, {QStringLiteral("abcdef1234567890")}));
    EXPECT_FALSE(matchesBrowserArtwork(track, "firefox", "Other", 1, {QStringLiteral("abcdef1234567890")}));
}

TEST(BrowserArtworkTest, MutedPlaybackTrackLooksLikeABrowserSession) {
    BrowserMediaSample sample;
    sample.title = "Song";
    sample.artist = "Artist";
    sample.album = "Album";
    sample.playing = true;
    sample.positionSeconds = 30;
    sample.durationSeconds = 200;
    const TrackInfo track = browserMediaTrack("brave", sample, 5000);
    EXPECT_EQ(track.title, QStringLiteral("Song"));
    EXPECT_EQ(track.sourceApp, QStringLiteral("brave.exe"));
    EXPECT_EQ(track.state, PlaybackState::Playing);
    EXPECT_EQ(track.positionMs, 30000);
    EXPECT_EQ(track.durationMs, 200000);
    EXPECT_EQ(track.timelineUpdatedMs, 5000);
    EXPECT_TRUE(track.canSeek);
    EXPECT_FALSE(track.canShuffle);
    // The fallback tab icon still matches it by title.
    EXPECT_TRUE(matchesBrowserArtwork(track, "brave", "Song - Site", 0));
}

TEST(BrowserArtworkTest, MutedPlaybackPositionIsMovedFromTheSampleTimeToNow) {
    BrowserMediaSample sample;
    sample.title = "Song";
    sample.playing = true;
    sample.positionSeconds = 30;
    sample.durationSeconds = 200;
    sample.rate = 2;
    sample.sampledAtMs = 100000;
    // 4 s old at double speed.
    EXPECT_EQ(browserMediaTrack("chrome", sample, 104000).positionMs, 38000);
    // Never past the end.
    sample.positionSeconds = 199;
    EXPECT_EQ(browserMediaTrack("chrome", sample, 104000).positionMs, 200000);
    // A very old sample is trusted for one minute only.
    sample.positionSeconds = 10;
    sample.rate = 1;
    EXPECT_EQ(browserMediaTrack("chrome", sample, 100000 + 3600000).positionMs, 70000);
    // A clock that went backwards does not move it.
    EXPECT_EQ(browserMediaTrack("chrome", sample, 90000).positionMs, 10000);

    // Paused playback does not advance. A live stream has no length and cannot seek.
    sample.playing = false;
    sample.durationSeconds = 0;
    const TrackInfo paused = browserMediaTrack("chrome", sample, 104000);
    EXPECT_EQ(paused.state, PlaybackState::Paused);
    EXPECT_EQ(paused.positionMs, 10000);
    EXPECT_FALSE(paused.canSeek);
}