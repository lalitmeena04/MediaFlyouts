#pragma once

#include <QString>
#include <QStringList>

#include "TrackInfo.h"

namespace mf {

bool matchesBrowserArtwork(const TrackInfo& track, const QString& browser, const QString& tabTitle,
                           int audibleTabCount, const QStringList& firefoxAppIds = {});

struct BrowserMediaSample {
        QString title;
        QString artist;
        QString album;
        bool playing = false;
        double positionSeconds = 0;
        double durationSeconds = 0;
        double rate = 1;
        // Epoch ms when the page was read. 0 = unknown.
        qint64 sampledAtMs = 0;
};

// Track for muted playback reported by the browser extension. The extension
// repeats a sample until the page reports again, so it can be seconds old.
// A playing position is moved forward to nowMs.
TrackInfo browserMediaTrack(const QString& browser, const BrowserMediaSample& sample, qint64 nowMs);

}