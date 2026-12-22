#include "Settings.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSignalBlocker>

#include <algorithm>

#include "Logging.h"
#include "MonitorMapper.h"

#ifdef Q_OS_WIN
#include <Windows.h>
#endif

namespace {

constexpr int kAboveTaskbarWidgetPosition = 6;
constexpr const char* kMonitorKeys[] = {
    "flyoutMonitor", "taskbarWidgetMonitor", "volumeFlyoutMonitor",
    "peripheralFlyoutMonitor", "chargerFlyoutMonitor",
};

QVariantMap settingsSnapshot(const QSettings& store) {
    QVariantMap values;
    for(const QString& key : store.allKeys())
        values.insert(key, store.value(key));
    return values;
}

bool systemPrefersReducedMotion() {
#ifdef Q_OS_WIN
    BOOL animationsEnabled = TRUE;
    if(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animationsEnabled, 0))
        return animationsEnabled == FALSE;
#endif
    return false;
}

// Device names carry separators that an ini key would need to escape. One JSON blob avoids that.
QVariantMap parseNameMap(const QString& json) {
    QVariantMap names;
    if(json.trimmed().isEmpty())
        return names;
    const QJsonObject object = QJsonDocument::fromJson(json.toUtf8()).object();
    for(auto it = object.begin(); it != object.end(); ++it) {
        const QString custom = it.value().toString().trimmed();
        if(!it.key().isEmpty() && !custom.isEmpty())
            names.insert(it.key(), custom);
    }
    return names;
}

QString serializeNameMap(const QVariantMap& names) {
    QJsonObject object;
    for(auto it = names.begin(); it != names.end(); ++it)
        object.insert(it.key(), it.value().toString());
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

// Centered taskbar seeds the left side, left-aligned seeds the right. Windows 10 always reports left.
int systemTaskbarSide() {
#ifdef Q_OS_WIN
    const QSettings explorer(
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced"),
        QSettings::NativeFormat);
    return explorer.value(QStringLiteral("TaskbarAl"), 0).toInt() == 1 ? 0 : 2;
#else
    return 2;
#endif
}

} // namespace

Settings::Settings(QObject* parent)
    : QObject(parent), m_store(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("MediaFlyouts"),
                               QStringLiteral("MediaFlyouts")) {
    reload();
}

Settings::Settings(const QString& fileName, QObject* parent)
    : QObject(parent), m_store(fileName, QSettings::IniFormat) {
    reload();
}

void Settings::setMonitorMapper(MonitorMapper* monitors) {
    if(m_monitors == monitors)
        return;
    if(m_monitors)
        disconnect(m_monitors, nullptr, this, nullptr);
    m_monitors = monitors;
    if(!m_monitors)
        return;
    connect(m_monitors, &MonitorMapper::changed, this, [this] {
        bindMissingMonitorIdentities();
        emit changed();
    });
    bindMissingMonitorIdentities();
}

void Settings::bindMissingMonitorIdentities() {
    if(!m_monitors)
        return;
    const struct {
        const char* key;
        int index;
        QString* id;
    } selections[] = {
        {"flyoutMonitorId", m_flyoutMonitor, &m_flyoutMonitorId},
        {"taskbarWidgetMonitorId", m_taskbarWidgetMonitor, &m_taskbarWidgetMonitorId},
        {"volumeFlyoutMonitorId", m_volumeFlyoutMonitor, &m_volumeFlyoutMonitorId},
        {"peripheralFlyoutMonitorId", m_peripheralFlyoutMonitor, &m_peripheralFlyoutMonitorId},
        {"chargerFlyoutMonitorId", m_chargerFlyoutMonitor, &m_chargerFlyoutMonitorId},
    };
    bool updated = false;
    for(const auto& selection : selections) {
        if(!selection.id->isEmpty())
            continue;
        const QString id = m_monitors->idAt(selection.index);
        if(id.isEmpty())
            continue;
        const QString idKey = QString::fromLatin1(selection.key);
        if(m_liveSettings) {
            const QString indexKey = idKey.left(idKey.size() - 2);
            if(m_draftBaseline.value(idKey).toString().isEmpty()
               && m_store.contains(indexKey) == m_draftBaseline.contains(indexKey)
               && m_store.value(indexKey) == m_draftBaseline.value(indexKey)
               && m_liveSettings->m_store.value(idKey).toString() == id)
                m_draftBaseline.insert(idKey, id);
        }
        *selection.id = id;
        m_store.setValue(idKey, id);
        updated = true;
    }
    if(updated) {
        m_store.sync();
        if(m_store.status() != QSettings::NoError)
            LOG_ERROR("settings: cannot save monitor identities (status={})", static_cast<int>(m_store.status()));
    }
}

QObject* Settings::createDraft() {
    if(m_liveSettings) {
        LOG_WARN("settings: cannot create a draft from another draft");
        return nullptr;
    }
    m_store.sync();
    if(m_store.status() != QSettings::NoError) {
        LOG_ERROR("settings: cannot read settings for draft (status={})", static_cast<int>(m_store.status()));
        return nullptr;
    }
    auto dir = std::make_unique<QTemporaryDir>();
    if(!dir->isValid()) {
        LOG_ERROR("settings: cannot create draft folder: {}", dir->errorString().toStdString());
        return nullptr;
    }
    const QString fileName = dir->filePath(QStringLiteral("settings.ini"));
    const QVariantMap values = settingsSnapshot(m_store);
    {
        QSettings draftStore(fileName, QSettings::IniFormat);
        for(auto it = values.cbegin(); it != values.cend(); ++it)
            draftStore.setValue(it.key(), it.value());
        draftStore.sync();
        if(draftStore.status() != QSettings::NoError) {
            LOG_ERROR("settings: cannot initialize draft (status={})", static_cast<int>(draftStore.status()));
            return nullptr;
        }
    }
    auto* draft = new Settings(fileName, this);
    draft->m_draftDir = std::move(dir);
    draft->m_liveSettings = this;
    draft->setMonitorMapper(m_monitors);
    draft->m_draftBaseline = settingsSnapshot(draft->m_store);
    LOG_DEBUG("settings: opened draft with {} keys", draft->m_draftBaseline.size());
    return draft;
}

bool Settings::hasPendingChanges() const {
    return m_liveSettings && settingsSnapshot(m_store) != m_draftBaseline;
}

int Settings::saveDraft() {
    if(!m_liveSettings) {
        LOG_WARN("settings: cannot save without a live settings store");
        return 2;
    }
    m_store.sync();
    if(m_store.status() != QSettings::NoError) {
        LOG_ERROR("settings: cannot read draft (status={})", static_cast<int>(m_store.status()));
        return 2;
    }
    Settings* live = m_liveSettings.data();
    live->m_store.sync();
    if(live->m_store.status() != QSettings::NoError) {
        LOG_ERROR("settings: cannot read live settings (status={})", static_cast<int>(live->m_store.status()));
        return 2;
    }
    const QVariantMap edited = settingsSnapshot(m_store);
    const QVariantMap current = settingsSnapshot(live->m_store);
    QSet<QString> keys;
    for(auto it = m_draftBaseline.cbegin(); it != m_draftBaseline.cend(); ++it)
        keys.insert(it.key());
    for(auto it = edited.cbegin(); it != edited.cend(); ++it)
        keys.insert(it.key());
    QStringList changedKeys;
    for(const QString& key : keys) {
        const bool changed = m_draftBaseline.contains(key) != edited.contains(key)
            || m_draftBaseline.value(key) != edited.value(key);
        if(!changed)
            continue;
        const bool liveChanged = m_draftBaseline.contains(key) != current.contains(key)
            || m_draftBaseline.value(key) != current.value(key);
        const bool sameResult = current.contains(key) == edited.contains(key)
            && current.value(key) == edited.value(key);
        if(liveChanged && !sameResult) {
            LOG_WARN("settings: draft conflicts with a live change for {}", key.toStdString());
            return 1;
        }
        changedKeys.append(key);
    }
    for(const QString& key : changedKeys) {
        if(edited.contains(key))
            live->m_store.setValue(key, edited.value(key));
        else
            live->m_store.remove(key);
    }
    live->m_store.sync();
    if(live->m_store.status() != QSettings::NoError) {
        LOG_ERROR("settings: cannot save draft (status={})", static_cast<int>(live->m_store.status()));
        for(const QString& key : changedKeys) {
            if(current.contains(key))
                live->m_store.setValue(key, current.value(key));
            else
                live->m_store.remove(key);
        }
        live->m_store.sync();
        live->reload();
        emit live->changed();
        return 2;
    }
    live->reload();
    const QVariantMap merged = settingsSnapshot(live->m_store);
    m_store.clear();
    for(auto it = merged.cbegin(); it != merged.cend(); ++it)
        m_store.setValue(it.key(), it.value());
    m_store.sync();
    if(m_store.status() != QSettings::NoError) {
        LOG_ERROR("settings: cannot refresh draft after save (status={})", static_cast<int>(m_store.status()));
        emit live->changed();
        return 2;
    }
    reload();
    m_draftBaseline = settingsSnapshot(m_store);
    m_draftImplicitValues.clear();
    emit live->changed();
    emit changed();
    LOG_INFO("settings: saved {} draft keys", changedKeys.size());
    return 0;
}

void Settings::discardDraft() {
    if(!m_liveSettings) {
        LOG_WARN("settings: cannot discard a live settings store");
        return;
    }
    deleteLater();
}

void Settings::reload() {
#define MF_LOAD_BOOL(name, setter, defaultValue) \
    m_##name = m_store.value(QStringLiteral(#name), defaultValue).toBool();
    MF_BOOL_SETTINGS(MF_LOAD_BOOL)
#undef MF_LOAD_BOOL

#define MF_LOAD_INT(name, setter, defaultValue) \
    m_##name = m_store.value(QStringLiteral(#name), defaultValue).toInt();
    MF_INT_SETTINGS(MF_LOAD_INT)
#undef MF_LOAD_INT

    m_taskbarWidgetSize = qBound(0, m_store.value(QStringLiteral("taskbarWidgetSize"), 1).toInt(), 2);
    m_shortcutPlayPause = m_store.value(QStringLiteral("shortcutPlayPause")).toString();
    m_shortcutNext = m_store.value(QStringLiteral("shortcutNext")).toString();
    m_shortcutToggleMute = m_store.value(QStringLiteral("shortcutToggleMute")).toString();
    m_shortcutOpenFlyout = m_store.value(QStringLiteral("shortcutOpenFlyout")).toString();
    m_shortcutToggleWidget = m_store.value(QStringLiteral("shortcutToggleWidget")).toString();
    m_shortcutTogglePeripheralsWidget = m_store.value(QStringLiteral("shortcutTogglePeripheralsWidget")).toString();
    m_shortcutToggleFocusMode = m_store.value(QStringLiteral("shortcutToggleFocusMode")).toString();
    m_volumeFlyoutMonitor = m_store.value(QStringLiteral("volumeFlyoutMonitor"), 0).toInt();
    m_flyoutMonitorId = m_store.value(QStringLiteral("flyoutMonitorId")).toString();
    m_taskbarWidgetMonitorId = m_store.value(QStringLiteral("taskbarWidgetMonitorId")).toString();
    m_volumeFlyoutMonitorId = m_store.value(QStringLiteral("volumeFlyoutMonitorId")).toString();
    m_peripheralFlyoutMonitorId = m_store.value(QStringLiteral("peripheralFlyoutMonitorId")).toString();
    m_chargerFlyoutMonitorId = m_store.value(QStringLiteral("chargerFlyoutMonitorId")).toString();
    // Widget side. 0 = left. 1 = center. 2 = right.
    if(!m_store.contains(QStringLiteral("taskbarWidgetSide")))
        m_store.setValue(QStringLiteral("taskbarWidgetSide"), systemTaskbarSide());
    m_taskbarWidgetSide = m_store.value(QStringLiteral("taskbarWidgetSide"), 0).toInt();
    m_peripheralsWidgetExcluded = m_store.value(QStringLiteral("peripheralsWidgetExcluded")).toStringList();
    m_peripheralNames = parseNameMap(m_store.value(QStringLiteral("peripheralNames")).toString());
    m_peripheralFlyoutMonitor = m_store.value(QStringLiteral("peripheralFlyoutMonitor"), 0).toInt();
    m_chargerFlyoutMonitor = m_store.value(QStringLiteral("chargerFlyoutMonitor"), 0).toInt();
    m_customAccent = m_store.value(QStringLiteral("customAccent"), QStringLiteral("#4CC2FF")).toString();
    m_filterList = m_store.value(QStringLiteral("filterList")).toStringList();
    m_skippedUpdateVersion = m_store.value(QStringLiteral("skippedUpdateVersion")).toString();
    m_lastSeenVersion = m_store.value(QStringLiteral("lastSeenVersion")).toString();
    m_language = m_store.value(QStringLiteral("language")).toString();
    bindMissingMonitorIdentities();
}

bool Settings::exportTo(const QUrl& file) const {
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    QSettings out(path, QSettings::IniFormat);
    if(out.status() != QSettings::NoError) {
        LOG_WARN("settings: export target not writable: {}", path.toStdString());
        return false;
    }
    const QStringList keys = m_store.allKeys();
    for(const QString& key : keys)
        out.setValue(key, m_store.value(key));
    out.sync();
    const bool ok = out.status() == QSettings::NoError;
    if(ok)
        LOG_INFO("settings: exported {} keys to {}", keys.size(), path.toStdString());
    else
        LOG_WARN("settings: export sync failed (status={})", static_cast<int>(out.status()));
    return ok;
}

QString Settings::configDir() const {
    return QFileInfo(m_store.fileName()).absolutePath();
}

#define MF_DEFINE_BOOL_GETTER(name, setter, defaultValue) \
    bool Settings::name() const { \
        return m_##name; \
    }
MF_BOOL_SETTINGS(MF_DEFINE_BOOL_GETTER)
#undef MF_DEFINE_BOOL_GETTER

#define MF_DEFINE_INT_GETTER(name, setter, defaultValue) \
    int Settings::name() const { \
        return m_##name; \
    }
MF_OTHER_INT_SETTINGS(MF_DEFINE_INT_GETTER)
MF_DEFINE_INT_GETTER(flyoutPosition, setFlyoutPosition, 4)
#undef MF_DEFINE_INT_GETTER

bool Settings::importFrom(const QUrl& file) {
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    QSettings in(path, QSettings::IniFormat);
    if(in.status() != QSettings::NoError) {
        LOG_WARN("settings: import source unreadable: {}", path.toStdString());
        return false;
    }
    const QStringList keys = in.allKeys();
    for(const QString& key : keys)
        m_store.setValue(key, in.value(key));
    for(const char* key : kMonitorKeys) {
        const QString indexKey = QString::fromLatin1(key);
        const QString idKey = indexKey + QStringLiteral("Id");
        if(!in.contains(indexKey) || in.contains(idKey))
            continue;
        const QString id = m_monitors ? m_monitors->idAt(in.value(indexKey).toInt()) : QString();
        if(id.isEmpty())
            m_store.remove(idKey);
        else
            m_store.setValue(idKey, id);
    }
    m_store.sync();
    if(m_store.status() != QSettings::NoError) {
        LOG_ERROR("settings: import sync failed (status={})", static_cast<int>(m_store.status()));
        return false;
    }
    reload();
    LOG_INFO("settings: imported {} keys from {}", keys.size(), path.toStdString());
    emit changed();
    return true;
}

void Settings::resetToDefaults() {
    const int dropped = m_store.allKeys().size();
    const bool onboarded = m_onboardingCompleted;
    m_store.clear();
    // The user is already past the wizard. A reset must not bring it back.
    if(onboarded)
        m_store.setValue(QStringLiteral("onboardingCompleted"), true);
    m_store.sync();
    reload();
    LOG_INFO("settings: reset to defaults, dropped {} keys (onboardingCompleted={})", dropped, onboarded);
    emit changed();
}

template <typename T>
void Settings::assign(const char* key, T& field, const T& value) {
    if(field == value)
        return;
    const QString name = QString::fromLatin1(key);
    if(m_liveSettings && !m_draftBaseline.contains(name) && !m_store.contains(name)
       && !m_draftImplicitValues.contains(name))
        m_draftImplicitValues.insert(name, QVariant::fromValue(field));
    field = value;
    if(m_draftImplicitValues.contains(name) && m_draftImplicitValues.value(name) == QVariant::fromValue(value))
        m_store.remove(name);
    else
        m_store.setValue(name, value);
    emit changed();
}

void Settings::assignString(const char* key, QString& field, const QString& v) {
    assign(key, field, v);
}

int Settings::resolvedMonitor(int index, const QString& id) const {
    if(!m_monitors)
        return index;
    if(!id.isEmpty()) {
        const int matched = m_monitors->indexOfId(id);
        return matched >= 0 ? matched : 0;
    }
    return m_monitors->clampIndex(index);
}

void Settings::assignMonitor(const char* key, int& index, QString& id, int value) {
    const QString selectedId = m_monitors ? m_monitors->idAt(value) : QString();
    if(m_monitors && (value < 0 || value >= m_monitors->count())) {
        LOG_WARN("settings: invalid monitor index {} for {}", value, key);
        return;
    }
    if((!selectedId.isEmpty() && selectedId == id) || (id.isEmpty() && selectedId.isEmpty() && index == value))
        return;
    const QByteArray idKey = QByteArray(key) + "Id";
    const QString idName = QString::fromLatin1(idKey);
    if(m_liveSettings && !selectedId.isEmpty() && m_draftBaseline.value(idName).toString() == selectedId)
        value = m_draftBaseline.value(QString::fromLatin1(key), 0).toInt();
    {
        const QSignalBlocker blocker(this);
        assign(key, index, value);
        assign(idKey.constData(), id, selectedId);
    }
    emit changed();
}

void Settings::assignStringList(const char* key, QStringList& field, const QStringList& value) {
    assign(key, field, value);
}

void Settings::assignSerializedMap(const char* key, QVariantMap& field, const QVariantMap& value) {
    if(field == value)
        return;
    const QString name = QString::fromLatin1(key);
    if(m_liveSettings && !m_draftBaseline.contains(name) && !m_store.contains(name)
       && !m_draftImplicitValues.contains(name))
        m_draftImplicitValues.insert(name, serializeNameMap(field));
    field = value;
    if(m_draftImplicitValues.contains(name)
       && m_draftImplicitValues.value(name).toString() == serializeNameMap(value))
        m_store.remove(name);
    else
        m_store.setValue(name, serializeNameMap(value));
    emit changed();
}

int Settings::taskbarWidgetSize() const {
    return m_taskbarWidgetSize;
}
QString Settings::shortcutPlayPause() const {
    return m_shortcutPlayPause;
}
QString Settings::shortcutNext() const {
    return m_shortcutNext;
}
QString Settings::shortcutToggleMute() const {
    return m_shortcutToggleMute;
}
QString Settings::shortcutOpenFlyout() const {
    return m_shortcutOpenFlyout;
}
QString Settings::shortcutToggleWidget() const {
    return m_shortcutToggleWidget;
}
QString Settings::shortcutTogglePeripheralsWidget() const {
    return m_shortcutTogglePeripheralsWidget;
}
QString Settings::shortcutToggleFocusMode() const {
    return m_shortcutToggleFocusMode;
}

int Settings::flyoutMonitor() const {
    return resolvedMonitor(m_flyoutMonitor, m_flyoutMonitorId);
}

int Settings::taskbarWidgetMonitor() const {
    return resolvedMonitor(m_taskbarWidgetMonitor, m_taskbarWidgetMonitorId);
}

int Settings::volumeFlyoutMonitor() const {
    return m_flyoutMonitorOverrideEnabled ? flyoutMonitor()
                                          : resolvedMonitor(m_volumeFlyoutMonitor, m_volumeFlyoutMonitorId);
}

int Settings::effectiveFlyoutPosition(int position) const {
    return m_flyoutPositionOverrideEnabled || position < 0 ? m_flyoutPosition : position;
}

int Settings::effectiveFlyoutMonitor(int position, int monitor) const {
    return position == kAboveTaskbarWidgetPosition ? taskbarWidgetMonitor() : monitor;
}

int Settings::flyoutAnimationMs() const {
    switch(m_flyoutAnimationSpeed) {
    case 0:
        return 0; // off
    case 1:
        return 150; // 0.5x
    case 2:
        return 300; // 1x
    case 3:
        return 450; // 1.5x
    case 4:
        return 600; // 2x
    default:
        return 900; // 3x
    }
}

QStringList Settings::filterList() const {
    return m_filterList;
}

QString Settings::skippedUpdateVersion() const {
    return m_skippedUpdateVersion;
}
QString Settings::lastSeenVersion() const {
    return m_lastSeenVersion;
}
QString Settings::language() const {
    return m_language;
}
bool Settings::playerAllowed(const QString& player, const QString& displayName) const {
    if(m_filterMode == 0)
        return true;
    bool listed = false;
    for(const QString& e : m_filterList) {
        const auto matches = [&e](const QString& name) {
            return !name.isEmpty() &&
                   (name.compare(e, Qt::CaseInsensitive) == 0 || name.contains(e, Qt::CaseInsensitive));
        };
        if(matches(player) || matches(displayName)) {
            listed = true;
            break;
        }
    }
    return m_filterMode == 1 ? !listed : listed;
}
int Settings::taskbarWidgetSide() const {
    return m_taskbarWidgetSide;
}

QStringList Settings::peripheralsWidgetExcluded() const {
    return m_peripheralsWidgetExcluded;
}
bool Settings::peripheralSelected(const QString& name) const {
    return !m_peripheralsWidgetExcluded.contains(name, Qt::CaseInsensitive);
}
void Settings::setPeripheralSelected(const QString& name, bool selected) {
    const bool alreadySelected = !m_peripheralsWidgetExcluded.contains(name, Qt::CaseInsensitive);
    if(selected == alreadySelected)
        return;

    QStringList value = m_peripheralsWidgetExcluded;
    if(selected) {
        for(int i = value.size() - 1; i >= 0; --i)
            if(value.at(i).compare(name, Qt::CaseInsensitive) == 0)
                value.removeAt(i);
    } else {
        value.append(name);
    }
    assignStringList("peripheralsWidgetExcluded", m_peripheralsWidgetExcluded, value);
}
QVariantMap Settings::peripheralNames() const {
    return m_peripheralNames;
}
QString Settings::peripheralDisplayName(const QString& name) const {
    const QString custom = m_peripheralNames.value(name).toString();
    return custom.isEmpty() ? name : custom;
}
QVariantList Settings::sortedPeripherals(const QVariantList& devices) const {
    QVariantList sorted = devices;
    std::stable_sort(sorted.begin(), sorted.end(), [this](const QVariant& left, const QVariant& right) {
        const QString leftName = left.toMap().value(QStringLiteral("name")).toString();
        const QString rightName = right.toMap().value(QStringLiteral("name")).toString();
        const int displayOrder = QString::compare(peripheralDisplayName(leftName), peripheralDisplayName(rightName),
                                                  Qt::CaseInsensitive);
        if(displayOrder != 0)
            return displayOrder < 0;
        const int nameOrder = QString::compare(leftName, rightName, Qt::CaseInsensitive);
        return nameOrder == 0 ? leftName < rightName : nameOrder < 0;
    });
    return sorted;
}
void Settings::setPeripheralDisplayName(const QString& name, const QString& custom) {
    if(name.isEmpty())
        return;

    const QString trimmed = custom.trimmed().left(64);
    const QString previous = m_peripheralNames.value(name).toString();
    const QString next = (trimmed == name) ? QString() : trimmed;
    if(next == previous)
        return;

    QVariantMap value = m_peripheralNames;
    if(next.isEmpty())
        value.remove(name);
    else
        value.insert(name, next);
    assignSerializedMap("peripheralNames", m_peripheralNames, value);
}

int Settings::peripheralFlyoutMonitor() const {
    return m_flyoutMonitorOverrideEnabled ? flyoutMonitor()
                                          : resolvedMonitor(m_peripheralFlyoutMonitor, m_peripheralFlyoutMonitorId);
}

int Settings::chargerFlyoutMonitor() const {
    return m_flyoutMonitorOverrideEnabled ? flyoutMonitor()
                                          : resolvedMonitor(m_chargerFlyoutMonitor, m_chargerFlyoutMonitorId);
}

QString Settings::customAccent() const {
    return m_customAccent;
}

void Settings::setTaskbarWidgetSize(int v) {
    assign("taskbarWidgetSize", m_taskbarWidgetSize, qBound(0, v, 2));
}
void Settings::setShortcutPlayPause(const QString& v) {
    assignString("shortcutPlayPause", m_shortcutPlayPause, v.trimmed());
}
void Settings::setShortcutNext(const QString& v) {
    assignString("shortcutNext", m_shortcutNext, v.trimmed());
}
void Settings::setShortcutToggleMute(const QString& v) {
    assignString("shortcutToggleMute", m_shortcutToggleMute, v.trimmed());
}
void Settings::setShortcutOpenFlyout(const QString& v) {
    assignString("shortcutOpenFlyout", m_shortcutOpenFlyout, v.trimmed());
}
void Settings::setShortcutToggleWidget(const QString& v) {
    assignString("shortcutToggleWidget", m_shortcutToggleWidget, v.trimmed());
}
void Settings::setShortcutTogglePeripheralsWidget(const QString& v) {
    assignString("shortcutTogglePeripheralsWidget", m_shortcutTogglePeripheralsWidget, v.trimmed());
}
void Settings::setShortcutToggleFocusMode(const QString& v) {
    assignString("shortcutToggleFocusMode", m_shortcutToggleFocusMode, v.trimmed());
}

void Settings::setVolumeFlyoutMonitor(int v) {
    assignMonitor("volumeFlyoutMonitor", m_volumeFlyoutMonitor, m_volumeFlyoutMonitorId, v);
}

void Settings::setFlyoutMonitor(int v) {
    assignMonitor("flyoutMonitor", m_flyoutMonitor, m_flyoutMonitorId, v);
}

void Settings::setTaskbarWidgetMonitor(int v) {
    assignMonitor("taskbarWidgetMonitor", m_taskbarWidgetMonitor, m_taskbarWidgetMonitorId, v);
}

void Settings::setSkippedUpdateVersion(const QString& v) {
    assignString("skippedUpdateVersion", m_skippedUpdateVersion, v);
}
void Settings::setLastSeenVersion(const QString& v) {
    LOG_INFO("settings: lastSeenVersion {} -> {}", m_lastSeenVersion.toStdString(), v.toStdString());
    assignString("lastSeenVersion", m_lastSeenVersion, v);
}
void Settings::setLanguage(const QString& v) {
    LOG_INFO("settings: language {} -> {}", m_language.toStdString(), v.toStdString());
    assignString("language", m_language, v);
}
void Settings::addFilterEntry(const QString& name) {
    const QString trimmed = name.trimmed();
    if(trimmed.isEmpty())
        return;
    for(const QString& e : m_filterList)
        if(e.compare(trimmed, Qt::CaseInsensitive) == 0)
            return;
    QStringList value = m_filterList;
    value.append(trimmed);
    assignStringList("filterList", m_filterList, value);
}
void Settings::removeFilterEntry(const QString& name) {
    QStringList value = m_filterList;
    bool removed = false;
    for(int i = value.size() - 1; i >= 0; --i)
        if(value.at(i).compare(name, Qt::CaseInsensitive) == 0) {
            value.removeAt(i);
            removed = true;
        }
    if(!removed)
        return;
    assignStringList("filterList", m_filterList, value);
}
void Settings::setTaskbarWidgetSide(int v) {
    assign("taskbarWidgetSide", m_taskbarWidgetSide, v);
}

void Settings::setPeripheralFlyoutMonitor(int v) {
    assignMonitor("peripheralFlyoutMonitor", m_peripheralFlyoutMonitor, m_peripheralFlyoutMonitorId, v);
}

void Settings::setChargerFlyoutMonitor(int v) {
    assignMonitor("chargerFlyoutMonitor", m_chargerFlyoutMonitor, m_chargerFlyoutMonitorId, v);
}

void Settings::setCustomAccent(const QString& v) {
    assignString("customAccent", m_customAccent, v);
}

#define MF_DEFINE_BOOL_SETTER(name, setter, defaultValue) \
    void Settings::setter(bool value) { \
        assign(#name, m_##name, value); \
    }
MF_BOOL_SETTINGS(MF_DEFINE_BOOL_SETTER)
#undef MF_DEFINE_BOOL_SETTER

#define MF_DEFINE_INT_SETTER(name, setter, defaultValue) \
    void Settings::setter(int value) { \
        assign(#name, m_##name, value); \
    }
MF_OTHER_INT_SETTINGS(MF_DEFINE_INT_SETTER)
#undef MF_DEFINE_INT_SETTER

void Settings::setFlyoutPosition(int value) {
    if(value != m_flyoutPosition && m_flyoutPositionOverrideEnabled) {
        // Keep legacy positions when the common position changes.
        if(m_mediaFlyoutPosition < 0)
            setMediaFlyoutPosition(m_flyoutPosition);
        if(m_lockKeysFlyoutPosition < 0)
            setLockKeysFlyoutPosition(m_flyoutPosition);
    }
    assign("flyoutPosition", m_flyoutPosition, value);
}
