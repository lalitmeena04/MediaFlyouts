#pragma once

#include <atomic>

#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace mf {

// Counts session hooks. Async work started for an older hook is stale:
// its session was replaced or closed, so its result must not be published.
class SessionEpoch {
    public:
        quint64 advance() {
            return ++m_value;
        }
        bool isCurrent(quint64 epoch) const {
            return m_value.load() == epoch;
        }

    private:
        std::atomic<quint64> m_value{0};
};

int normalizedSessionCount(int sessionCount);

// WinRT calls can return different proxy objects for same session.
int selectedSessionIndexByAppId(const QStringList& appIds, const QString& selectedAppId);

// Browsers expose one SMTC session per app. After a pause the browser can
// promote the next playing tab under the same app id. Sweep targets are
// sessions that still play for an app id we already paused.
QList<int> pauseSweepTargets(const QStringList& appIds, const QList<bool>& playing, const QStringList& sweptAppIds);

} // namespace mf
