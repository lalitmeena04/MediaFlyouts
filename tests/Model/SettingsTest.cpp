#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QUrl>

#include "Settings.h"
#include "TestSupport/IsolatedSettings.h"

namespace {
class SettingsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            mftest::clearUserSettings();
        }
};
} // namespace

TEST_F(SettingsTest, StoreLivesInTheIsolatedScratchDirNotTheUserProfile) {
    Settings s;
    const QString dir = QDir::cleanPath(s.configDir());
    EXPECT_TRUE(dir.startsWith(mftest::isolateUserSettings(), Qt::CaseInsensitive)) << dir.toStdString();
    EXPECT_FALSE(dir.contains(QStringLiteral("/AppData/Roaming/"), Qt::CaseInsensitive)) << dir.toStdString();
}

TEST_F(SettingsTest, SortsPeripheralsByDisplayNameWithStableDetectedNameTies) {
    Settings settings;
    settings.setPeripheralDisplayName(QStringLiteral("Mouse"), QStringLiteral("Alpha"));
    settings.setPeripheralDisplayName(QStringLiteral("Keyboard"), QStringLiteral("Alpha"));
    const QVariantList devices{QVariantMap{{QStringLiteral("name"), QStringLiteral("Mouse")}},
                               QVariantMap{{QStringLiteral("name"), QStringLiteral("Headset")}},
                               QVariantMap{{QStringLiteral("name"), QStringLiteral("Keyboard")}}};

    const QVariantList sorted = settings.sortedPeripherals(devices);
    ASSERT_EQ(sorted.size(), 3);
    EXPECT_EQ(sorted[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Keyboard"));
    EXPECT_EQ(sorted[1].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Mouse"));
    EXPECT_EQ(sorted[2].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Headset"));
}

TEST_F(SettingsTest, DraftChangesAreIsolatedUntilSaved) {
    Settings live;
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    EXPECT_FALSE(draft->hasPendingChanges());
    draft->setMediaFlyoutEnabled(false);
    EXPECT_TRUE(draft->hasPendingChanges());
    EXPECT_TRUE(live.mediaFlyoutEnabled());
    EXPECT_TRUE(Settings().mediaFlyoutEnabled());
    EXPECT_EQ(draft->saveDraft(), 0);
    EXPECT_FALSE(draft->hasPendingChanges());
    EXPECT_FALSE(live.mediaFlyoutEnabled());
    EXPECT_FALSE(Settings().mediaFlyoutEnabled());
}

TEST_F(SettingsTest, ReturningAnImplicitDefaultClearsTheDraftChange) {
    Settings live;
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    draft->setMediaFlyoutEnabled(false);
    EXPECT_TRUE(draft->hasPendingChanges());
    draft->setMediaFlyoutEnabled(true);
    EXPECT_FALSE(draft->hasPendingChanges());
}

TEST_F(SettingsTest, DraftPreservesOtherLiveChangesAndDetectsConflicts) {
    Settings live;
    live.setFlyoutDuration(4500);
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    draft->setFlyoutDuration(5000);
    live.setFlyoutDuration(6000);
    live.setMediaFlyoutEnabled(false);
    EXPECT_EQ(draft->saveDraft(), 1);
    EXPECT_TRUE(draft->hasPendingChanges());
    EXPECT_EQ(live.flyoutDuration(), 6000);
    draft->setFlyoutDuration(6000);
    EXPECT_EQ(draft->saveDraft(), 0);
    EXPECT_EQ(live.flyoutDuration(), 6000);
    EXPECT_FALSE(live.mediaFlyoutEnabled());
    EXPECT_FALSE(draft->mediaFlyoutEnabled());
    EXPECT_FALSE(draft->hasPendingChanges());
}

TEST_F(SettingsTest, ImportedValueIsNotTreatedAsAnImplicitDefault) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QUrl path = QUrl::fromLocalFile(dir.filePath(QStringLiteral("import.ini")));
    {
        QSettings imported(path.toLocalFile(), QSettings::IniFormat);
        imported.setValue(QStringLiteral("flyoutDuration"), 7000);
        imported.sync();
        ASSERT_EQ(imported.status(), QSettings::NoError);
    }

    Settings live;
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    ASSERT_TRUE(draft->importFrom(path));
    draft->setFlyoutDuration(5000);
    draft->setFlyoutDuration(7000);
    EXPECT_TRUE(draft->hasPendingChanges());
    EXPECT_EQ(draft->saveDraft(), 0);
    EXPECT_EQ(live.flyoutDuration(), 7000);
}

TEST_F(SettingsTest, HandwrittenStringAndListSettersRestoreImplicitDefaults) {
    Settings live;
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);

    draft->setLanguage(QStringLiteral("de"));
    draft->setLanguage(QString());
    draft->setCustomAccent(QStringLiteral("#FF0000"));
    draft->setCustomAccent(QStringLiteral("#4CC2FF"));
    draft->addFilterEntry(QStringLiteral("Spotify"));
    draft->removeFilterEntry(QStringLiteral("Spotify"));
    draft->setPeripheralSelected(QStringLiteral("Mouse"), false);
    draft->setPeripheralSelected(QStringLiteral("Mouse"), true);

    EXPECT_FALSE(draft->hasPendingChanges());
    EXPECT_EQ(draft->saveDraft(), 0);
    EXPECT_EQ(live.language(), QString());
    EXPECT_EQ(live.customAccent(), QStringLiteral("#4CC2FF"));
    EXPECT_TRUE(live.filterList().isEmpty());
    EXPECT_TRUE(live.peripheralSelected(QStringLiteral("Mouse")));
}

TEST_F(SettingsTest, DiscardingDraftDoesNotChangeLiveSettings) {
    Settings live;
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    draft->setMediaFlyoutEnabled(false);
    draft->resetToDefaults();
    draft->setFlyoutDuration(7000);
    draft->discardDraft();
    EXPECT_EQ(live.flyoutDuration(), 4500);
    EXPECT_TRUE(Settings().mediaFlyoutEnabled());
}

TEST_F(SettingsTest, DraftImportAndResetApplyOnlyAfterSave) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QUrl path = QUrl::fromLocalFile(dir.filePath(QStringLiteral("backup.ini")));
    Settings live;
    live.setFlyoutDuration(7000);
    ASSERT_TRUE(live.exportTo(path));
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    draft->resetToDefaults();
    EXPECT_EQ(draft->flyoutDuration(), 4500);
    EXPECT_EQ(live.flyoutDuration(), 7000);
    ASSERT_TRUE(draft->importFrom(path));
    EXPECT_EQ(draft->flyoutDuration(), 7000);
    draft->resetToDefaults();
    ASSERT_EQ(draft->saveDraft(), 0);
    EXPECT_EQ(live.flyoutDuration(), 4500);
    EXPECT_EQ(Settings().flyoutDuration(), 4500);
}

TEST_F(SettingsTest, Defaults) {
    Settings s;
    EXPECT_TRUE(s.mediaFlyoutEnabled());
    EXPECT_TRUE(s.seekbarEnabled());
    EXPECT_TRUE(s.seekbarInteractive());
    EXPECT_FALSE(s.mediaFlyoutAlwaysDisplay());
    EXPECT_FALSE(s.centerTitleArtist());
    EXPECT_FALSE(s.compactLayout());
    EXPECT_TRUE(s.playerInfoEnabled());
    EXPECT_TRUE(s.repeatEnabled());
    EXPECT_TRUE(s.shuffleEnabled());
    EXPECT_TRUE(s.volumeFlyoutEnabled());
    EXPECT_FALSE(s.volumeFlyoutMixerEnabled());
    EXPECT_TRUE(s.overrideNativeOsd());
    EXPECT_TRUE(s.lockKeysEnabled());
    EXPECT_TRUE(s.lockKeysCapsEnabled());
    EXPECT_TRUE(s.lockKeysNumEnabled());
    EXPECT_TRUE(s.lockKeysScrollEnabled());
    EXPECT_FALSE(s.lockKeysInsertEnabled());
    EXPECT_TRUE(s.lockKeysBoldUi());
    EXPECT_EQ(s.lockKeysDuration(), 2000);
    EXPECT_TRUE(s.nextUpEnabled());
    EXPECT_TRUE(s.disableOnFullscreen());
    EXPECT_TRUE(s.flyoutSwipeDismissEnabled());
    EXPECT_TRUE(s.launchOnStartup());
    EXPECT_FALSE(s.trayIconHidden());
    EXPECT_TRUE(s.trayLeftClickShowsFlyout());
    EXPECT_TRUE(s.taskbarWidgetEnabled());
    EXPECT_FALSE(s.discordVoiceChannelEnabled());
    EXPECT_TRUE(s.taskbarWidgetControlsEnabled());
    EXPECT_FALSE(s.focusMode());
    EXPECT_EQ(s.taskbarWidgetSize(), 1);
    EXPECT_TRUE(s.shortcutPlayPause().isEmpty());
    EXPECT_TRUE(s.shortcutNext().isEmpty());
    EXPECT_TRUE(s.shortcutToggleMute().isEmpty());
    EXPECT_TRUE(s.shortcutOpenFlyout().isEmpty());
    EXPECT_TRUE(s.shortcutToggleWidget().isEmpty());
    EXPECT_TRUE(s.shortcutTogglePeripheralsWidget().isEmpty());
    EXPECT_TRUE(s.shortcutToggleFocusMode().isEmpty());
    EXPECT_EQ(s.flyoutPosition(), 4);
    EXPECT_EQ(s.flyoutMonitor(), 0);
    EXPECT_FALSE(s.flyoutMonitorOverrideEnabled());
    EXPECT_EQ(s.flyoutDuration(), 4500);
    EXPECT_EQ(s.flyoutAnimationSpeed(), 2);
    EXPECT_EQ(s.flyoutAnimationMs(), 300);
    EXPECT_EQ(s.flyoutAnimationEasingStyle(), 3);
    EXPECT_EQ(s.volumeFlyoutDuration(), 1800);
    EXPECT_EQ(s.volumeFlyoutPosition(), 4);
    EXPECT_EQ(s.volumeFlyoutMonitor(), 0);
    EXPECT_EQ(s.nextUpDuration(), 2000);
    EXPECT_EQ(s.nextUpStyle(), 0);
    EXPECT_EQ(s.taskbarWidgetOffset(), 0);
    EXPECT_TRUE(s.taskbarWidgetSide() == 0 || s.taskbarWidgetSide() == 2);
    EXPECT_EQ(s.taskbarWidgetMonitor(), 0);
    EXPECT_EQ(s.taskbarWidgetLayout(), 0);
    EXPECT_TRUE(s.taskbarWidgetShowPauseOverlay());
    EXPECT_TRUE(s.taskbarWidgetScrollingEnabled());
    EXPECT_TRUE(s.taskbarWidgetAdaptiveColors());
    EXPECT_FALSE(s.taskbarWidgetPauseAllEnabled());
    EXPECT_TRUE(s.taskbarWidgetPlayAllEnabled());
    EXPECT_FALSE(s.taskbarVisualizerEnabled());
    EXPECT_TRUE(s.taskbarVisualizerCentered());
    EXPECT_EQ(s.visualizerStyle(), 0);
    EXPECT_EQ(s.proIconStyle(), 0);
    EXPECT_FALSE(s.onboardingCompleted());
    EXPECT_FALSE(s.accentFromArt());
    EXPECT_TRUE(s.accentFromArtAppWide());
    EXPECT_EQ(s.accentMode(), 0);
    EXPECT_EQ(s.customAccent(), QStringLiteral("#4CC2FF"));
    EXPECT_EQ(s.appTheme(), 0);
    EXPECT_EQ(s.filterMode(), 0);
    EXPECT_TRUE(s.filterList().isEmpty());
    EXPECT_FALSE(s.autoCheckUpdates());
    EXPECT_TRUE(s.skippedUpdateVersion().isEmpty());
    EXPECT_TRUE(s.language().isEmpty()); // Empty follows the system language.
    EXPECT_FALSE(s.peripheralFlyoutEnabled());
    EXPECT_EQ(s.peripheralFlyoutDuration(), 3000);
    EXPECT_EQ(s.peripheralFlyoutPosition(), 4);
    EXPECT_EQ(s.peripheralFlyoutMonitor(), 0);
    EXPECT_TRUE(s.peripheralFlyoutOnConnect());
    EXPECT_TRUE(s.peripheralFlyoutOnDisconnect());
    EXPECT_TRUE(s.peripheralFlyoutOnLowBattery());
    EXPECT_FALSE(s.peripheralFlyoutOnCharging());
    EXPECT_TRUE(s.peripheralLowBatteryToast());
    EXPECT_FALSE(s.peripheralFlyoutOnWired());
    EXPECT_FALSE(s.peripheralsWidgetWiredEnabled());
    EXPECT_FALSE(s.peripheralsWidgetSeparatePages());
    EXPECT_FALSE(s.chargerFlyoutEnabled());
    EXPECT_TRUE(s.chargerFlyoutOnPlug());
    EXPECT_TRUE(s.chargerFlyoutOnUnplug());
    EXPECT_EQ(s.chargerFlyoutDuration(), 3000);
    EXPECT_EQ(s.chargerFlyoutPosition(), 4);
    EXPECT_EQ(s.chargerFlyoutMonitor(), 0);
}

TEST_F(SettingsTest, DiscordVoiceChannelPreferencePersists) {
    {
        Settings first;
        first.setDiscordVoiceChannelEnabled(true);
    }

    Settings restored;
    EXPECT_TRUE(restored.discordVoiceChannelEnabled());
}

TEST_F(SettingsTest, PeripheralPageGroupingPersistsAndResetsToOneRow) {
    {
        Settings first;
        first.setPeripheralsWidgetSeparatePages(true);
    }
    Settings restored;
    EXPECT_TRUE(restored.peripheralsWidgetSeparatePages());
    restored.resetToDefaults();
    EXPECT_FALSE(restored.peripheralsWidgetSeparatePages());
}

TEST_F(SettingsTest, SkippedUpdateVersionIsStoredAndRestorable) {
    {
        Settings s;
        QSignalSpy spy(&s, &Settings::changed);
        s.setSkippedUpdateVersion(QStringLiteral("v1.5.0"));
        s.setSkippedUpdateVersion(QStringLiteral("v1.5.0"));
        EXPECT_EQ(spy.count(), 1);
        EXPECT_EQ(s.skippedUpdateVersion(), QStringLiteral("v1.5.0"));
    }
    Settings reloaded;
    EXPECT_EQ(reloaded.skippedUpdateVersion(), QStringLiteral("v1.5.0"));
}

TEST_F(SettingsTest, LanguageIsStoredAndRestorable) {
    {
        Settings s;
        QSignalSpy spy(&s, &Settings::changed);
        s.setLanguage(QStringLiteral("pt_BR"));
        s.setLanguage(QStringLiteral("pt_BR"));
        EXPECT_EQ(spy.count(), 1);
        EXPECT_EQ(s.language(), QStringLiteral("pt_BR"));
    }
    Settings reloaded;
    EXPECT_EQ(reloaded.language(), QStringLiteral("pt_BR"));

    // Empty goes back to following the system.
    reloaded.setLanguage(QString());
    EXPECT_TRUE(reloaded.language().isEmpty());
    Settings again;
    EXPECT_TRUE(again.language().isEmpty());
}

TEST_F(SettingsTest, PeripheralNameFallsBackToTheDetectedName) {
    Settings s;
    EXPECT_EQ(s.peripheralDisplayName(QStringLiteral("2.4G Wireless Receiver")),
              QStringLiteral("2.4G Wireless Receiver"));
    EXPECT_TRUE(s.peripheralNames().isEmpty());
}

TEST_F(SettingsTest, PeripheralRenameIsStoredAndRestorable) {
    Settings s;
    QSignalSpy spy(&s, &Settings::changed);

    s.setPeripheralDisplayName(QStringLiteral("2.4G Wireless Receiver"), QStringLiteral("AULA F75"));
    EXPECT_EQ(s.peripheralDisplayName(QStringLiteral("2.4G Wireless Receiver")), QStringLiteral("AULA F75"));
    EXPECT_EQ(spy.count(), 1);

    s.setPeripheralDisplayName(QStringLiteral("2.4G Wireless Receiver"), QStringLiteral("AULA F75"));
    EXPECT_EQ(spy.count(), 1);

    s.setPeripheralDisplayName(QStringLiteral("2.4G Wireless Receiver"), QString());
    EXPECT_EQ(s.peripheralDisplayName(QStringLiteral("2.4G Wireless Receiver")),
              QStringLiteral("2.4G Wireless Receiver"));
    EXPECT_TRUE(s.peripheralNames().isEmpty());
    EXPECT_EQ(spy.count(), 2);
}

TEST_F(SettingsTest, PeripheralRenameMatchingTheDetectedNameStoresNothing) {
    Settings s;
    s.setPeripheralDisplayName(QStringLiteral("Gaming Keyboard"), QStringLiteral("  Gaming Keyboard  "));
    EXPECT_TRUE(s.peripheralNames().isEmpty());
}

TEST_F(SettingsTest, PeripheralRenameSurvivesReloadAndAwkwardNames) {
    const QString awkward = QStringLiteral("Owl Lite / Audio = [main]");
    {
        Settings first;
        first.setPeripheralDisplayName(awkward, QStringLiteral("Webcam"));
    }
    Settings second;
    EXPECT_EQ(second.peripheralDisplayName(awkward), QStringLiteral("Webcam"));
}

TEST_F(SettingsTest, PeripheralRenameIgnoresEmptyDeviceAndCapsLength) {
    Settings s;
    s.setPeripheralDisplayName(QString(), QStringLiteral("nothing"));
    EXPECT_TRUE(s.peripheralNames().isEmpty());

    s.setPeripheralDisplayName(QStringLiteral("Mouse"), QString(200, QLatin1Char('x')));
    EXPECT_EQ(s.peripheralDisplayName(QStringLiteral("Mouse")).size(), 64);
}

TEST_F(SettingsTest, SetterUpdatesValueAndEmitsChanged) {
    Settings s;
    QSignalSpy spy(&s, &Settings::changed);
    s.setMediaFlyoutEnabled(false);
    EXPECT_FALSE(s.mediaFlyoutEnabled());
    EXPECT_EQ(spy.count(), 1);
}

TEST_F(SettingsTest, SettingSameValueDoesNotEmit) {
    Settings s;
    QSignalSpy spy(&s, &Settings::changed);
    s.setMediaFlyoutEnabled(true);
    EXPECT_EQ(spy.count(), 0);
}

TEST_F(SettingsTest, EachToggleIsIndependent) {
    Settings s;
    s.setVolumeFlyoutEnabled(false);
    s.setLaunchOnStartup(true);
    EXPECT_FALSE(s.volumeFlyoutEnabled());
    EXPECT_TRUE(s.launchOnStartup());
    EXPECT_TRUE(s.mediaFlyoutEnabled());
    EXPECT_TRUE(s.overrideNativeOsd());
}

TEST_F(SettingsTest, SchemaBackedSettingsPersistAndReload) {
    QVariantMap expected;
    {
        Settings first;
#define CHANGE_BOOL_SETTING(name, setter, defaultValue) \
    { \
        const bool value = !first.name(); \
        first.setter(value); \
        expected.insert(QStringLiteral(#name), value); \
    }
        MF_BOOL_SETTINGS(CHANGE_BOOL_SETTING)
#undef CHANGE_BOOL_SETTING

#define CHANGE_INT_SETTING(name, setter, defaultValue) \
    { \
        const int value = first.name() + 1; \
        first.setter(value); \
        expected.insert(QStringLiteral(#name), value); \
    }
        MF_INT_SETTINGS(CHANGE_INT_SETTING)
#undef CHANGE_INT_SETTING
    }

    QSettings store(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("MediaFlyouts"),
                    QStringLiteral("MediaFlyouts"));
    for(auto it = expected.cbegin(); it != expected.cend(); ++it)
        EXPECT_TRUE(store.contains(it.key())) << it.key().toStdString();

    Settings restored;
#define CHECK_BOOL_SETTING(name, setter, defaultValue) \
    EXPECT_EQ(restored.name(), expected.value(QStringLiteral(#name)).toBool());
    MF_BOOL_SETTINGS(CHECK_BOOL_SETTING)
#undef CHECK_BOOL_SETTING

#define CHECK_INT_SETTING(name, setter, defaultValue) \
    EXPECT_EQ(restored.name(), expected.value(QStringLiteral(#name)).toInt());
    MF_INT_SETTINGS(CHECK_INT_SETTING)
#undef CHECK_INT_SETTING
}

TEST_F(SettingsTest, FlyoutMonitorOverrideUsesCommonMonitor) {
    Settings s;
    s.setVolumeFlyoutMonitor(1);
    s.setPeripheralFlyoutMonitor(2);
    s.setChargerFlyoutMonitor(3);
    s.setFlyoutMonitor(4);

    EXPECT_EQ(s.volumeFlyoutMonitor(), 1);
    EXPECT_EQ(s.peripheralFlyoutMonitor(), 2);
    EXPECT_EQ(s.chargerFlyoutMonitor(), 3);

    s.setFlyoutMonitorOverrideEnabled(true);
    EXPECT_EQ(s.volumeFlyoutMonitor(), 4);
    EXPECT_EQ(s.peripheralFlyoutMonitor(), 4);
    EXPECT_EQ(s.chargerFlyoutMonitor(), 4);

    s.setFlyoutMonitorOverrideEnabled(false);
    EXPECT_EQ(s.volumeFlyoutMonitor(), 1);
    EXPECT_EQ(s.peripheralFlyoutMonitor(), 2);
    EXPECT_EQ(s.chargerFlyoutMonitor(), 3);
}

TEST_F(SettingsTest, CommonPositionPreservesIndependentPositionsAndLegacyDefaults) {
    Settings live;
    live.setFlyoutPosition(2);
    EXPECT_FALSE(live.flyoutPositionOverrideEnabled());
    EXPECT_EQ(live.effectiveFlyoutPosition(live.mediaFlyoutPosition()), 2);
    EXPECT_EQ(live.effectiveFlyoutPosition(live.lockKeysFlyoutPosition()), 2);
    live.setMediaFlyoutPosition(1);
    live.setLockKeysFlyoutPosition(3);
    live.setVolumeFlyoutPosition(4);
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    draft->setFlyoutPositionOverrideEnabled(true);
    draft->setFlyoutPosition(6);
    EXPECT_EQ(live.effectiveFlyoutPosition(live.mediaFlyoutPosition()), 1);
    for(int position : {draft->mediaFlyoutPosition(), draft->lockKeysFlyoutPosition(),
                        draft->volumeFlyoutPosition(), draft->peripheralFlyoutPosition(),
                        draft->chargerFlyoutPosition()})
        EXPECT_EQ(draft->effectiveFlyoutPosition(position), 6);
    ASSERT_EQ(draft->saveDraft(), 0);
    Settings restored;
    EXPECT_TRUE(restored.flyoutPositionOverrideEnabled());
    EXPECT_EQ(restored.effectiveFlyoutPosition(restored.lockKeysFlyoutPosition()), 6);
    restored.setFlyoutPositionOverrideEnabled(false);
    EXPECT_EQ(restored.effectiveFlyoutPosition(restored.mediaFlyoutPosition()), 1);
    EXPECT_EQ(restored.effectiveFlyoutPosition(restored.lockKeysFlyoutPosition()), 3);
    EXPECT_EQ(restored.effectiveFlyoutPosition(restored.volumeFlyoutPosition()), 4);
}

TEST_F(SettingsTest, ChangingCommonPositionPreservesInheritedLegacyPositions) {
    Settings s;
    s.setFlyoutPosition(1);
    s.setFlyoutPositionOverrideEnabled(true);
    s.setFlyoutPosition(6);
    s.setFlyoutPositionOverrideEnabled(false);
    EXPECT_EQ(s.effectiveFlyoutPosition(s.mediaFlyoutPosition()), 1);
    EXPECT_EQ(s.effectiveFlyoutPosition(s.lockKeysFlyoutPosition()), 1);
    Settings restored;
    EXPECT_EQ(restored.effectiveFlyoutPosition(restored.mediaFlyoutPosition()), 1);
    EXPECT_EQ(restored.effectiveFlyoutPosition(restored.lockKeysFlyoutPosition()), 1);
}

TEST_F(SettingsTest, WidgetDockedFlyoutsUseWidgetMonitorRegardlessOfOverride) {
    Settings s;
    s.setFlyoutMonitor(4);
    s.setVolumeFlyoutMonitor(1);
    s.setPeripheralFlyoutMonitor(2);
    s.setChargerFlyoutMonitor(3);
    s.setTaskbarWidgetMonitor(5);

    for(bool useCommon : {false, true}) {
        s.setFlyoutMonitorOverrideEnabled(useCommon);
        for(int position = 0; position < 6; ++position) {
            EXPECT_EQ(s.effectiveFlyoutMonitor(position, s.flyoutMonitor()), 4);
            EXPECT_EQ(s.effectiveFlyoutMonitor(position, s.volumeFlyoutMonitor()), useCommon ? 4 : 1);
            EXPECT_EQ(s.effectiveFlyoutMonitor(position, s.peripheralFlyoutMonitor()), useCommon ? 4 : 2);
            EXPECT_EQ(s.effectiveFlyoutMonitor(position, s.chargerFlyoutMonitor()), useCommon ? 4 : 3);
        }
        EXPECT_EQ(s.effectiveFlyoutMonitor(6, s.flyoutMonitor()), 5);
        EXPECT_EQ(s.effectiveFlyoutMonitor(6, s.volumeFlyoutMonitor()), 5);
        EXPECT_EQ(s.effectiveFlyoutMonitor(6, s.peripheralFlyoutMonitor()), 5);
        EXPECT_EQ(s.effectiveFlyoutMonitor(6, s.chargerFlyoutMonitor()), 5);
    }

    s.setTaskbarWidgetMonitor(7);
    EXPECT_EQ(s.effectiveFlyoutMonitor(6, s.flyoutMonitor()), 7);
}

TEST_F(SettingsTest, VolumeMonitorFollowsEffectiveCommonPosition) {
    Settings s;
    s.setVolumeFlyoutMonitor(1);
    s.setTaskbarWidgetMonitor(5);
    s.setFlyoutPositionOverrideEnabled(true);
    auto volumeMonitor = [&s] {
        return s.effectiveFlyoutMonitor(s.effectiveFlyoutPosition(s.volumeFlyoutPosition()),
                                        s.volumeFlyoutMonitor());
    };

    s.setVolumeFlyoutPosition(1);
    s.setFlyoutPosition(6);
    EXPECT_EQ(volumeMonitor(), 5);
    s.setVolumeFlyoutPosition(6);
    s.setFlyoutPosition(1);
    EXPECT_EQ(volumeMonitor(), 1);
}

TEST_F(SettingsTest, ValuesPersistAcrossInstances) {
    {
        Settings first;
        first.setOverrideNativeOsd(false);
        first.setLaunchOnStartup(true);
        first.setFlyoutSwipeDismissEnabled(false);
    }
    Settings second;
    EXPECT_FALSE(second.overrideNativeOsd());
    EXPECT_TRUE(second.launchOnStartup());
    EXPECT_FALSE(second.flyoutSwipeDismissEnabled());
}

TEST_F(SettingsTest, PhaseOnePreferencesPersistAndWidgetSizeIsBounded) {
    {
        Settings first;
        first.setFocusMode(true);
        first.setReduceMotion(true);
        first.setTaskbarWidgetSize(0);
        first.setShortcutPlayPause(QStringLiteral("Ctrl+Alt+P"));
        first.setShortcutNext(QStringLiteral("Ctrl+Alt+N"));
        first.setShortcutToggleMute(QStringLiteral("Ctrl+Alt+M"));
        first.setShortcutOpenFlyout(QStringLiteral("Ctrl+Alt+O"));
        first.setShortcutToggleWidget(QStringLiteral("Ctrl+Alt+W"));
        first.setShortcutTogglePeripheralsWidget(QStringLiteral("Ctrl+Alt+P"));
        first.setShortcutToggleFocusMode(QStringLiteral("Ctrl+Alt+F"));
        first.setTaskbarWidgetSize(-1);
        EXPECT_EQ(first.taskbarWidgetSize(), 0);
        first.setTaskbarWidgetSize(3);
        EXPECT_EQ(first.taskbarWidgetSize(), 2);
    }

    Settings restored;
    EXPECT_TRUE(restored.focusMode());
    EXPECT_TRUE(restored.reduceMotion());
    EXPECT_EQ(restored.taskbarWidgetSize(), 2);
    EXPECT_EQ(restored.shortcutPlayPause(), QStringLiteral("Ctrl+Alt+P"));
    EXPECT_EQ(restored.shortcutNext(), QStringLiteral("Ctrl+Alt+N"));
    EXPECT_EQ(restored.shortcutToggleMute(), QStringLiteral("Ctrl+Alt+M"));
    EXPECT_EQ(restored.shortcutOpenFlyout(), QStringLiteral("Ctrl+Alt+O"));
    EXPECT_EQ(restored.shortcutToggleWidget(), QStringLiteral("Ctrl+Alt+W"));
    EXPECT_EQ(restored.shortcutTogglePeripheralsWidget(), QStringLiteral("Ctrl+Alt+P"));
    EXPECT_EQ(restored.shortcutToggleFocusMode(), QStringLiteral("Ctrl+Alt+F"));
}

TEST_F(SettingsTest, TaskbarWidgetSideIsSeededOnceThenPinned) {
    int seeded = -1;
    {
        Settings first;
        seeded = first.taskbarWidgetSide();
        first.setTaskbarWidgetSide(seeded == 1 ? 0 : 1);
    }
    Settings second;
    EXPECT_EQ(second.taskbarWidgetSide(), seeded == 1 ? 0 : 1);
}

TEST_F(SettingsTest, ExportImportRoundTrip) {
    const QString path = QDir::temp().filePath(QStringLiteral("mf_settings_export.ini"));
    QFile::remove(path);
    {
        Settings s;
        s.setMediaFlyoutEnabled(false);
        s.setFlyoutDuration(7000);
        s.setLanguage(QStringLiteral("ko"));
        EXPECT_TRUE(s.exportTo(QUrl::fromLocalFile(path)));
    }
    mftest::clearUserSettings();
    Settings restored;
    EXPECT_TRUE(restored.mediaFlyoutEnabled());
    EXPECT_TRUE(restored.importFrom(QUrl::fromLocalFile(path)));
    EXPECT_FALSE(restored.mediaFlyoutEnabled());
    EXPECT_EQ(restored.flyoutDuration(), 7000);
    EXPECT_EQ(restored.language(), QStringLiteral("ko"));
    QFile::remove(path);
}

TEST_F(SettingsTest, ResetToDefaultsDropsEveryValueButKeepsOnboardingDone) {
    {
        Settings s;
        s.setOnboardingCompleted(true);
        s.setMediaFlyoutEnabled(false);
        s.setFlyoutDuration(7000);
        s.setFilterMode(1);
        s.addFilterEntry(QStringLiteral("chrome"));
        s.setPeripheralDisplayName(QStringLiteral("Mouse"), QStringLiteral("Desk mouse"));
        s.setTaskbarWidgetSide(1);
        s.setLanguage(QStringLiteral("fr"));
    }
    Settings s;
    QSignalSpy spy(&s, &Settings::changed);
    s.resetToDefaults();
    EXPECT_EQ(spy.count(), 1);

    EXPECT_TRUE(s.onboardingCompleted());
    EXPECT_TRUE(s.mediaFlyoutEnabled());
    EXPECT_EQ(s.flyoutDuration(), 4500);
    EXPECT_EQ(s.filterMode(), 0);
    EXPECT_TRUE(s.filterList().isEmpty());
    EXPECT_TRUE(s.peripheralNames().isEmpty());
    // Back to following the system language.
    EXPECT_TRUE(s.language().isEmpty());
    // The first-run side seeding runs again.
    EXPECT_TRUE(s.taskbarWidgetSide() == 0 || s.taskbarWidgetSide() == 2);

    // The reset is on disk. Only the kept flag and the re-seeded side remain.
    Settings again;
    EXPECT_TRUE(again.onboardingCompleted());
    EXPECT_TRUE(again.mediaFlyoutEnabled());
    EXPECT_EQ(again.flyoutDuration(), 4500);
    const QStringList keys = QSettings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("MediaFlyouts"),
                                       QStringLiteral("MediaFlyouts"))
                                 .allKeys();
    EXPECT_TRUE(keys.contains(QStringLiteral("onboardingCompleted")));
    EXPECT_TRUE(keys.contains(QStringLiteral("taskbarWidgetSide")));
    EXPECT_EQ(keys.size(), 2) << keys.join(QLatin1Char(',')).toStdString();
}

TEST_F(SettingsTest, ResetBeforeOnboardingLeavesOnboardingPending) {
    Settings s;
    s.setFlyoutDuration(7000);
    s.resetToDefaults();
    EXPECT_FALSE(s.onboardingCompleted());
    EXPECT_EQ(s.flyoutDuration(), 4500);
}

TEST_F(SettingsTest, FilterOffAllowsEveryPlayer) {
    Settings s;
    s.addFilterEntry(QStringLiteral("Spotify"));
    EXPECT_EQ(s.filterMode(), 0);
    EXPECT_TRUE(s.playerAllowed(QStringLiteral("Spotify")));
    EXPECT_TRUE(s.playerAllowed(QStringLiteral("chrome")));
}

TEST_F(SettingsTest, BlacklistHidesListedPlayers) {
    Settings s;
    s.setFilterMode(1);
    s.addFilterEntry(QStringLiteral("chrome"));
    EXPECT_FALSE(s.playerAllowed(QStringLiteral("chrome")));
    EXPECT_FALSE(s.playerAllowed(QStringLiteral("Chrome")));
    EXPECT_TRUE(s.playerAllowed(QStringLiteral("Spotify")));
}

TEST_F(SettingsTest, FiltersMatchTheDisplayedBrowserSiteName) {
    Settings s;
    s.setFilterMode(1);
    s.addFilterEntry(QStringLiteral("YouTube Music"));
    EXPECT_FALSE(s.playerAllowed(QStringLiteral("Brave._crx_abcdefghijklmnopabcdefghijklmnop"),
                                 QStringLiteral("YouTube Music")));
    EXPECT_TRUE(s.playerAllowed(QStringLiteral("Brave._crx_abcdefghijklmnopabcdefghijklmnop"),
                                QStringLiteral("Brave")));
}

TEST_F(SettingsTest, WhitelistShowsOnlyListedPlayers) {
    Settings s;
    s.setFilterMode(2);
    s.addFilterEntry(QStringLiteral("Spotify"));
    EXPECT_TRUE(s.playerAllowed(QStringLiteral("Spotify")));
    EXPECT_FALSE(s.playerAllowed(QStringLiteral("chrome")));
}

TEST_F(SettingsTest, FilterEntriesAreUniqueAndRemovable) {
    Settings s;
    s.addFilterEntry(QStringLiteral("Spotify"));
    s.addFilterEntry(QStringLiteral("spotify"));
    s.addFilterEntry(QStringLiteral("  "));
    EXPECT_EQ(s.filterList().size(), 1);

    s.removeFilterEntry(QStringLiteral("SPOTIFY"));
    EXPECT_TRUE(s.filterList().isEmpty());
}
