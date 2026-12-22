#include <gtest/gtest.h>

#include <memory>
#include <cmath>
#include <sstream>
#include <utility>

#include <spdlog/sinks/ostream_sink.h>

#include <QColor>
#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QJSEngine>
#include <QQmlAbstractUrlInterceptor>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QWheelEvent>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QString>
#include <QTest>
#include <QUrl>

#include "AppIcon.h"
#include "MonitorMapper.h"
#include "NowPlaying.h"
#include "Settings.h"
#include "TestSupport/IsolatedSettings.h"
#include "ThemeController.h"
#include "DiscordVoiceController.h"
#include "ProGate.h"
#include "QmlLogger.h"

namespace {

class SourceUrls : public QQmlAbstractUrlInterceptor {
    public:
        QUrl intercept(const QUrl& url, DataType) override {
            const QString prefix = QStringLiteral("/qt/qml/MediaFlyouts/");
            if(url.scheme() == QStringLiteral("qrc") && url.path().startsWith(prefix)) {
                QString relative = url.path().mid(prefix.size());
                if(relative.startsWith(QStringLiteral("assets/")))
                    relative.prepend(QStringLiteral("Views/"));
                return QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/") + relative);
            }
            return url;
        }
};

QString loadSource(const char* relativePath) {
    QFile file(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR) + QLatin1Char('/') + QString::fromLatin1(relativePath));
    EXPECT_TRUE(file.open(QIODevice::ReadOnly | QIODevice::Text));
    return QString::fromUtf8(file.readAll());
}

void expectContains(const QString& source, const QString& expected) {
    EXPECT_TRUE(source.contains(expected)) << "Missing QML contract: " << expected.toStdString();
}

QQuickItem* findVisualItem(QQuickItem* parent, const QString& name) {
    if(parent->objectName() == name)
        return parent;
    for(auto* child : parent->childItems()) {
        if(auto* found = findVisualItem(child, name))
            return found;
    }
    return nullptr;
}

// Stands in for every context object the dashboard reads.
const char kDashboardMockQml[] = R"(import QtQuick
        QtObject {
            property var devices: []
            property var names: ["Display 1"]
            property var languages: [{code: "", name: "System"}]
            property var locked: ({nowPlayingStyles: false, perAppMixer: false,
                peripheralBattery: false, taskbarWidgetOptions: false, visualizer: false})
            property var unavailableNames: []
            property bool degraded: false
            property bool audioAvailable: true
            property bool chargerAvailable: true
            property bool lockKeysAvailable: true
            property bool mediaSessionAvailable: true
            property bool discordVoiceChannelEnabled: false
            property bool configured: false
            property bool connected: false
            property bool connectionBusy: false
            property bool voiceControlsAuthorized: false
            property bool developmentAvailable: false
            property bool available: false
            property bool licensed: false
            property bool gatingEnabled: false
            property bool isPro: false
            property bool isTrial: false
            property bool canPurchase: false
            property bool purchasing: false
            property bool storeAvailable: false
            property bool refreshing: false
            property bool checking: false
            property bool updateAvailable: false
            property string status: ""
            property string controlError: ""
            property string price: ""
            property string currentVersion: ""
            property string latestVersion: ""
            property string installKind: ""
            property string installKindLabel: ""
            property string lastReportPath: ""
            property string proAddOnStoreId: ""
            property int trialDaysLeft: 0
            property int quitCount: 0
            property int restartCount: 0
            signal changed()
            signal purchaseFinished(bool ok, string statusId, string storeId)
            function setDarkFrame(window, dark) {}
            function event(category, message) {}
            function info(message) {}
            function debug(message) {}
            function widgetFits(monitor) { return true }
            function canInstall(browser) { return false }
            function manualSetupAvailable(browser) { return false }
            function quitApplication() { quitCount++ }
            function restart() { restartCount++ }
        })";

struct DashboardHarness {
        Settings settings;
        NowPlaying nowPlaying;
        ThemeController theme{&settings, &nowPlaying};
        SourceUrls sourceUrls;
        QQmlEngine engine;
        std::unique_ptr<QObject> mock;
        std::unique_ptr<QObject> root;
        QObject* dashboard = nullptr;
        QQuickWindow* window = nullptr;

        // Returns the QML error text. Empty means the dashboard exists.
        QString create() {
            engine.addUrlInterceptor(&sourceUrls);
            engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
            QQmlComponent mockComponent(&engine);
            mockComponent.setData(kDashboardMockQml, QUrl());
            mock.reset(mockComponent.create());
            if(!mock)
                return mockComponent.errorString();
            for(const char* name : {"batteryStatus", "monitors", "i18n", "entitlement", "capabilities", "pro",
                                    "discordVoice", "browserIntegration", "donate", "updateChecker", "errorReporter",
                                    "restarter", "tray", "whatsNew", "globalShortcuts", "taskbar", "log",
                                    "windowEffects"})
                engine.rootContext()->setContextProperty(QString::fromLatin1(name), mock.get());
            engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
            engine.rootContext()->setContextProperty(QStringLiteral("nowPlaying"), &nowPlaying);
            engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
            engine.rootContext()->setContextProperty(QStringLiteral("userGuideText"), QString());
            QQmlComponent component(&engine);
            component.setData(R"(import QtQuick
        QtObject {
            id: app
            property var liveSettings: settings
            property Dashboard dashboard: Dashboard { liveSettings: app.liveSettings }
        })", QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/DashboardTest.qml")));
            root.reset(component.create());
            if(!root)
                return component.errorString();
            dashboard = root->property("dashboard").value<QObject*>();
            window = qobject_cast<QQuickWindow*>(dashboard);
            return window ? QString() : QStringLiteral("The dashboard is not a window.");
        }

        Settings* draft() const {
            return qobject_cast<Settings*>(dashboard->property("draftSettings").value<QObject*>());
        }

        int count(const char* name) const {
            return mock->property(name).toInt();
        }

        bool popupOpen(const char* name) const {
            const QObject* popup = dashboard->findChild<QObject*>(QString::fromLatin1(name));
            return popup && popup->property("opened").toBool();
        }

        bool requestShutdown(const char* action) {
            return QMetaObject::invokeMethod(dashboard, "requestShutdown",
                                             Q_ARG(QVariant, QString::fromLatin1(action)))
                && QTest::qWaitFor([this] { return popupOpen("closeSettingsDialog"); });
        }

        bool click(const char* name) {
            auto* button = dashboard->findChild<QQuickItem*>(QString::fromLatin1(name));
            if(!button || !button->isVisible())
                return false;
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              button->mapToItem(window->contentItem(), button->boundingRect().center()).toPoint());
            return true;
        }
};

} // namespace

TEST(QmlContractTest, DashboardCompilesWithoutQmlErrors) {
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    QQmlComponent component(&engine,
                            QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/Dashboard.qml")),
                            QQmlComponent::PreferSynchronous);
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
}

TEST(QmlContractTest, PeripheralSortingAcceptsJavascriptAlertArrays) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setPeripheralDisplayName(QStringLiteral("Mouse"), QStringLiteral("A mouse"));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    QQmlComponent component(&engine);
    component.setData(R"(import QtQuick
        QtObject {
            property var sorted: settings.sortedPeripherals([
                {name: "Keyboard", event: "connected"},
                {name: "Mouse", event: "disconnected"}
            ])
        })", QUrl());
    std::unique_ptr<QObject> object(component.create());
    ASSERT_TRUE(object) << component.errorString().toStdString();
    const QVariantList sorted = object->property("sorted").toList();
    ASSERT_EQ(sorted.size(), 2);
    EXPECT_EQ(sorted[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Mouse"));
    EXPECT_EQ(sorted[1].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Keyboard"));
}

TEST(QmlContractTest, DashboardShowsPageContentAndActionsWithinTheWindow) {
    mftest::clearUserSettings();
    DashboardHarness harness;
    Settings& settings = harness.settings;
    ThemeController& theme = harness.theme;
    settings.setReduceMotion(true);
    settings.setAppTheme(2);
    settings.setAccentMode(1);
    theme.setSystemAccent(QColor("#1C262B"));
    const QString error = harness.create();
    ASSERT_TRUE(error.isEmpty()) << error.toStdString();
    QObject* const mock = harness.mock.get();
    QObject* dashboard = harness.dashboard;
    EXPECT_EQ(dashboard->property("liveSettings").value<QObject*>(), &settings);
    mock->setProperty("devices", QVariantList{
        QVariantMap{{QStringLiteral("name"), QStringLiteral("Mouse")},
                    {QStringLiteral("connectionKind"), QStringLiteral("wireless")}},
        QVariantMap{{QStringLiteral("name"), QStringLiteral("Keyboard")},
                    {QStringLiteral("connectionKind"), QStringLiteral("wireless")}}});
    auto alphabeticalDevices = [&dashboard] { return dashboard->property("alphabeticalDevices").toList(); };
    ASSERT_EQ(alphabeticalDevices().size(), 2);
    EXPECT_EQ(alphabeticalDevices()[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Keyboard"));
    settings.setPeripheralDisplayName(QStringLiteral("Mouse"), QStringLiteral("A mouse"));
    ASSERT_EQ(alphabeticalDevices().size(), 2);
    EXPECT_EQ(alphabeticalDevices()[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Mouse"));
    settings.setPeripheralDisplayName(QStringLiteral("Mouse"), QString());
    mock->setProperty("devices", QVariantList{});
    auto* window = qobject_cast<QQuickWindow*>(dashboard);
    ASSERT_NE(window, nullptr);
    window->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window));
    QCoreApplication::processEvents();
    auto* scroll = findVisualItem(window->contentItem(), QStringLiteral("dashboardPageScroll"));
    auto* content = findVisualItem(window->contentItem(), QStringLiteral("dashboardPageContent"));
    auto* home = findVisualItem(window->contentItem(), QStringLiteral("dashboardHomePage"));
    auto* actions = findVisualItem(window->contentItem(), QStringLiteral("dashboardSettingsActions"));
    auto* actionSpacer = findVisualItem(window->contentItem(), QStringLiteral("dashboardActionSpacer"));
    auto* discard = findVisualItem(window->contentItem(), QStringLiteral("discardSettingsButton"));
    auto* save = findVisualItem(window->contentItem(), QStringLiteral("saveSettingsButton"));
    ASSERT_NE(scroll, nullptr);
    ASSERT_NE(content, nullptr);
    ASSERT_NE(home, nullptr);
    ASSERT_NE(actions, nullptr);
    ASSERT_NE(actionSpacer, nullptr);
    ASSERT_NE(discard, nullptr);
    ASSERT_NE(save, nullptr);
    EXPECT_EQ(discard->property("text").toString(), QStringLiteral("Cancel"));
    EXPECT_EQ(scroll->parentItem(), actions->parentItem());
    EXPECT_EQ(discard->parentItem(), save->parentItem());
    EXPECT_EQ(discard->parentItem()->parentItem(), actions);
    EXPECT_GT(scroll->height(), 200);
    EXPECT_GT(content->height(), 0);
    EXPECT_TRUE(home->isVisible());
    EXPECT_GT(actions->height(), 0);
    EXPECT_TRUE(scroll->isEnabled());
    EXPECT_FALSE(actions->isVisible());
    EXPECT_FALSE(discard->isVisible());
    EXPECT_FALSE(save->isVisible());
    EXPECT_EQ(actionSpacer->height(), 0);
    auto* mediaIcon = findVisualItem(window->contentItem(), QStringLiteral("homeFeatureIcon-media"));
    auto* mediaCard = findVisualItem(window->contentItem(), QStringLiteral("homeFeatureCard-media"));
    ASSERT_NE(mediaIcon, nullptr);
    ASSERT_NE(mediaCard, nullptr);
    EXPECT_EQ(mediaIcon->property("color").value<QColor>(), theme.accent());

    auto* flickable = scroll->property("contentItem").value<QObject*>();
    ASSERT_NE(flickable, nullptr);
    const QPoint wheelPoint = scroll->mapToItem(window->contentItem(),
                                                QPointF(scroll->width() / 2, scroll->height() / 2)).toPoint();
    QWheelEvent wheel(wheelPoint, window->mapToGlobal(wheelPoint), {}, QPoint(0, -120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(window, &wheel);
    EXPECT_TRUE(QTest::qWaitFor([flickable] { return flickable->property("contentY").toReal() > 0; }));
    flickable->setProperty("contentY", 0);
    QCoreApplication::processEvents();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      mediaCard->mapToItem(window->contentItem(), mediaCard->boundingRect().center()).toPoint());
    EXPECT_EQ(dashboard->property("currentIndex").toInt(), 1);
    QCoreApplication::processEvents();
    EXPECT_FALSE(home->isVisible());
    EXPECT_GT(scroll->height(), 200);

    auto* draft = qobject_cast<Settings*>(dashboard->property("draftSettings").value<QObject*>());
    ASSERT_NE(draft, nullptr);
    QTest::qWait(30);
    flickable->setProperty("contentY", 0);
    QCoreApplication::processEvents();
    const qreal viewportHeight = scroll->height();
    auto* fullscreenRow = findVisualItem(window->contentItem(), QStringLiteral("fullscreenSetting"));
    ASSERT_NE(fullscreenRow, nullptr);
    auto* fullscreenToggle = findVisualItem(fullscreenRow, QStringLiteral("settingToggle"));
    ASSERT_NE(fullscreenToggle, nullptr);
    EXPECT_TRUE(draft->disableOnFullscreen());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      fullscreenToggle->mapToItem(window->contentItem(),
                                                  fullscreenToggle->boundingRect().center()).toPoint());
    EXPECT_FALSE(draft->disableOnFullscreen());
    EXPECT_TRUE(settings.disableOnFullscreen());
    EXPECT_TRUE(actions->isVisible());
    EXPECT_TRUE(discard->isVisible());
    EXPECT_TRUE(save->isVisible());
    auto* progressFill = findVisualItem(discard, QStringLiteral("discardSettingsProgress"));
    auto* progressTextClip = findVisualItem(discard, QStringLiteral("discardSettingsProgressTextClip"));
    auto* progressText = findVisualItem(discard, QStringLiteral("discardSettingsProgressText"));
    auto* saveBackground = findVisualItem(save, QStringLiteral("saveSettingsBackground"));
    auto* saveText = save->property("contentItem").value<QObject*>();
    ASSERT_NE(progressFill, nullptr);
    ASSERT_NE(progressTextClip, nullptr);
    ASSERT_NE(progressText, nullptr);
    ASSERT_NE(saveBackground, nullptr);
    ASSERT_NE(saveText, nullptr);
    for(const QColor& accent : {QColor("#1C262B"), QColor("#C00000"), QColor("#F0E040")}) {
        theme.setSystemAccent(accent);
        EXPECT_EQ(progressFill->property("color").value<QColor>(), theme.accentControl());
        EXPECT_EQ(saveBackground->property("color").value<QColor>(), theme.accentControl());
        EXPECT_EQ(progressText->property("color").value<QColor>(), theme.accentControlText());
        EXPECT_EQ(saveText->property("color").value<QColor>(), theme.accentControlText());
    }
    discard->setProperty("progress", 0.5);
    EXPECT_NEAR(progressFill->width(), discard->width() * 0.5, 0.1);
    EXPECT_GT(progressTextClip->width(), 0);
    EXPECT_LT(progressTextClip->width(), progressText->width());
    discard->setProperty("progress", 0.0);
    EXPECT_TRUE(QTest::qWaitFor([save, discard] { return save->x() >= discard->x() + discard->width(); }));
    EXPECT_GT(actionSpacer->height(), actions->height());
    const QPointF actionBottom = actions->mapToItem(window->contentItem(), QPointF(0, actions->height()));
    EXPECT_LE(actionBottom.y(), window->height());
    EXPECT_EQ(scroll->height(), viewportHeight);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      save->mapToItem(window->contentItem(), save->boundingRect().center()).toPoint());
    EXPECT_FALSE(settings.disableOnFullscreen());
    EXPECT_FALSE(draft->hasPendingChanges());
    EXPECT_FALSE(actions->isVisible());
    EXPECT_EQ(actionSpacer->height(), 0);

    dashboard->setProperty("currentIndex", 4);
    draft->setAccentMode(2);
    draft->setCustomAccent(QStringLiteral("#D14981"));
    QCoreApplication::processEvents();
    auto* swatch = findVisualItem(window->contentItem(), QStringLiteral("customAccentSwatch"));
    auto* chooseAccent = findVisualItem(window->contentItem(), QStringLiteral("chooseCustomAccent"));
    auto* accentDialog = dashboard->findChild<QObject*>(QStringLiteral("customAccentDialog"));
    ASSERT_NE(swatch, nullptr);
    ASSERT_NE(chooseAccent, nullptr);
    ASSERT_NE(accentDialog, nullptr);
    EXPECT_EQ(swatch->property("color").value<QColor>(), QColor("#D14981"));
    EXPECT_NE(theme.accent(), QColor("#D14981"));
    ASSERT_TRUE(QMetaObject::invokeMethod(chooseAccent, "click"));
    EXPECT_EQ(accentDialog->property("selectedColor").value<QColor>().rgb(), QColor("#D14981").rgb());
    ASSERT_TRUE(QMetaObject::invokeMethod(accentDialog, "close"));
    ASSERT_TRUE(QMetaObject::invokeMethod(save, "click"));
    EXPECT_EQ(theme.accent(), QColor("#D14981"));
    EXPECT_FALSE(actions->isVisible());
    dashboard->setProperty("currentIndex", 1);
    QCoreApplication::processEvents();

    settings.setReduceMotion(false);
    draft->setFlyoutDuration(5000);
    EXPECT_TRUE(actions->isVisible());
    EXPECT_LT(actions->property("reveal").toReal(), 1);
    EXPECT_TRUE(QTest::qWaitFor([actions] { return actions->property("reveal").toReal() > 0.99; }));
    const QPoint discardPoint = discard->mapToItem(window->contentItem(), discard->boundingRect().center()).toPoint();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, discardPoint);
    EXPECT_TRUE(draft->hasPendingChanges());
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, discardPoint);
    QTest::qWait(900);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, discardPoint);
    EXPECT_TRUE(QTest::qWaitFor([actions] { return !actions->isVisible(); }));
    draft = qobject_cast<Settings*>(dashboard->property("draftSettings").value<QObject*>());
    ASSERT_NE(draft, nullptr);
    EXPECT_FALSE(draft->hasPendingChanges());
    EXPECT_EQ(draft->flyoutDuration(), 4500);
    settings.setReduceMotion(true);

    draft->setPeripheralFlyoutEnabled(true);
    draft->setChargerFlyoutEnabled(true);
    for(const char* section : {"media", "volume", "lockKeys", "peripheral", "charger"})
        ASSERT_TRUE(QMetaObject::invokeMethod(dashboard, "openSettings", Q_ARG(QVariant, 1),
                                              Q_ARG(QVariant, QString::fromLatin1(section))));
    QCoreApplication::processEvents();
    auto* commonPosition = findVisualItem(window->contentItem(), QStringLiteral("commonFlyoutPosition"));
    auto* commonMonitor = findVisualItem(window->contentItem(), QStringLiteral("commonFlyoutMonitor"));
    auto* monitorToggle = findVisualItem(window->contentItem(), QStringLiteral("commonFlyoutMonitorToggle"));
    ASSERT_NE(commonPosition, nullptr);
    ASSERT_NE(commonMonitor, nullptr);
    ASSERT_NE(monitorToggle, nullptr);
    auto* combo = findVisualItem(commonPosition, QStringLiteral("settingDropDown"));
    auto* toggle = findVisualItem(commonPosition, QStringLiteral("settingComboToggle"));
    ASSERT_NE(combo, nullptr);
    ASSERT_NE(toggle, nullptr);
    EXPECT_TRUE(toggle->isVisible());
    EXPECT_FALSE(combo->isEnabled());
    for(const char* name : {"mediaFlyoutPosition", "volumeFlyoutPosition", "lockKeysFlyoutPosition",
                            "peripheralFlyoutPosition", "chargerFlyoutPosition"}) {
        auto* item = findVisualItem(window->contentItem(), QString::fromLatin1(name));
        ASSERT_NE(item, nullptr) << name;
        EXPECT_TRUE(item->isVisible()) << name;
    }

    draft->setFlyoutPosition(6);
    ASSERT_TRUE(QMetaObject::invokeMethod(toggle, "click"));
    QCoreApplication::processEvents();
    EXPECT_TRUE(draft->flyoutPositionOverrideEnabled());
    EXPECT_FALSE(settings.flyoutPositionOverrideEnabled());
    EXPECT_TRUE(combo->isEnabled());
    EXPECT_FALSE(commonMonitor->isVisible());
    EXPECT_FALSE(monitorToggle->isVisible());
    for(const char* name : {"mediaFlyoutPosition", "volumeFlyoutPosition", "lockKeysFlyoutPosition",
                            "peripheralFlyoutPosition", "chargerFlyoutPosition", "volumeFlyoutMonitor",
                            "peripheralFlyoutMonitor", "chargerFlyoutMonitor"}) {
        auto* item = findVisualItem(window->contentItem(), QString::fromLatin1(name));
        ASSERT_NE(item, nullptr) << name;
        EXPECT_FALSE(item->isVisible()) << name;
    }
    ASSERT_TRUE(QMetaObject::invokeMethod(toggle, "click"));
    EXPECT_FALSE(draft->flyoutPositionOverrideEnabled());
    draft->setFlyoutMonitorOverrideEnabled(true);
    QCoreApplication::processEvents();
    EXPECT_TRUE(commonMonitor->isVisible());
    EXPECT_TRUE(monitorToggle->isVisible());
    draft->setVolumeFlyoutPosition(6);
    draft->setPeripheralFlyoutPosition(6);
    draft->setChargerFlyoutPosition(6);
    QCoreApplication::processEvents();
    EXPECT_FALSE(commonMonitor->isVisible());
    EXPECT_FALSE(monitorToggle->isVisible());
    draft->setMediaFlyoutPosition(4);
    QCoreApplication::processEvents();
    EXPECT_TRUE(commonMonitor->isVisible());
    EXPECT_FALSE(monitorToggle->isVisible());
    draft->setMediaFlyoutPosition(6);
    draft->setLockKeysFlyoutPosition(4);
    QCoreApplication::processEvents();
    EXPECT_TRUE(commonMonitor->isVisible());
    draft->setLockKeysFlyoutPosition(6);
    draft->setFlyoutMonitorOverrideEnabled(false);
    draft->setVolumeFlyoutPosition(4);
    QCoreApplication::processEvents();
    EXPECT_FALSE(commonMonitor->isVisible());
    EXPECT_TRUE(monitorToggle->isVisible());
    auto* volumeMonitor = findVisualItem(window->contentItem(), QStringLiteral("volumeFlyoutMonitor"));
    ASSERT_NE(volumeMonitor, nullptr);
    EXPECT_TRUE(volumeMonitor->isVisible());
}

TEST(QmlContractTest, DashboardShutdownSavesPendingEditsOnlyWhenTheSaveSucceeds) {
    mftest::clearUserSettings();
    DashboardHarness harness;
    harness.settings.setReduceMotion(true);
    const QString error = harness.create();
    ASSERT_TRUE(error.isEmpty()) << error.toStdString();
    harness.window->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(harness.window));
    Settings* draft = harness.draft();
    ASSERT_NE(draft, nullptr);
    const int duration = harness.settings.flyoutDuration();
    draft->setDisableOnFullscreen(false);
    draft->setFlyoutDuration(duration + 500);
    // A different live value for the same key makes the save fail.
    harness.settings.setFlyoutDuration(duration + 1000);

    ASSERT_TRUE(harness.requestShutdown("quit"));
    ASSERT_TRUE(harness.click("closeSettingsSave"));
    EXPECT_TRUE(QTest::qWaitFor([&] { return harness.popupOpen("settingsErrorDialog"); }));
    EXPECT_TRUE(harness.popupOpen("closeSettingsDialog"));
    EXPECT_EQ(harness.count("quitCount"), 0);
    EXPECT_TRUE(harness.window->isVisible());
    EXPECT_EQ(harness.draft(), draft);
    EXPECT_TRUE(draft->hasPendingChanges());
    EXPECT_TRUE(harness.settings.disableOnFullscreen());
    EXPECT_EQ(harness.settings.flyoutDuration(), duration + 1000);

    auto* errorDialog = harness.dashboard->findChild<QObject*>(QStringLiteral("settingsErrorDialog"));
    ASSERT_NE(errorDialog, nullptr);
    ASSERT_TRUE(QMetaObject::invokeMethod(errorDialog, "close"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return !harness.popupOpen("settingsErrorDialog"); }));
    harness.settings.setFlyoutDuration(duration + 500);
    ASSERT_TRUE(harness.click("closeSettingsSave"));
    EXPECT_TRUE(QTest::qWaitFor([&] { return !harness.window->isVisible(); }));
    EXPECT_FALSE(harness.popupOpen("closeSettingsDialog"));
    EXPECT_EQ(harness.count("quitCount"), 1);
    EXPECT_EQ(harness.count("restartCount"), 0);
    EXPECT_EQ(harness.draft(), nullptr);
    EXPECT_FALSE(harness.settings.disableOnFullscreen());
    EXPECT_EQ(harness.settings.flyoutDuration(), duration + 500);
}

TEST(QmlContractTest, DashboardShutdownDiscardLeavesLiveSettingsUnchanged) {
    mftest::clearUserSettings();
    DashboardHarness harness;
    harness.settings.setReduceMotion(true);
    const QString error = harness.create();
    ASSERT_TRUE(error.isEmpty()) << error.toStdString();
    harness.window->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(harness.window));
    Settings* draft = harness.draft();
    ASSERT_NE(draft, nullptr);
    draft->setDisableOnFullscreen(false);

    ASSERT_TRUE(harness.requestShutdown("restart"));
    ASSERT_TRUE(harness.click("closeSettingsDiscard"));
    EXPECT_TRUE(QTest::qWaitFor([&] { return !harness.window->isVisible(); }));
    EXPECT_FALSE(harness.popupOpen("closeSettingsDialog"));
    EXPECT_EQ(harness.count("restartCount"), 1);
    EXPECT_EQ(harness.count("quitCount"), 0);
    EXPECT_EQ(harness.draft(), nullptr);
    EXPECT_TRUE(harness.settings.disableOnFullscreen());
    Settings stored;
    EXPECT_TRUE(stored.disableOnFullscreen());
}

TEST(QmlContractTest, DashboardShutdownStaysOpenOnKeepEditingOrEscape) {
    mftest::clearUserSettings();
    DashboardHarness harness;
    harness.settings.setReduceMotion(true);
    const QString error = harness.create();
    ASSERT_TRUE(error.isEmpty()) << error.toStdString();
    harness.window->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(harness.window));
    Settings* draft = harness.draft();
    ASSERT_NE(draft, nullptr);
    draft->setDisableOnFullscreen(false);
    auto expectStillEditing = [&] {
        EXPECT_FALSE(harness.popupOpen("closeSettingsDialog"));
        EXPECT_TRUE(harness.window->isVisible());
        EXPECT_EQ(harness.count("quitCount"), 0);
        EXPECT_EQ(harness.count("restartCount"), 0);
        EXPECT_EQ(harness.draft(), draft);
        EXPECT_TRUE(draft->hasPendingChanges());
        EXPECT_TRUE(harness.settings.disableOnFullscreen());
    };

    harness.window->close();
    ASSERT_TRUE(QTest::qWaitFor([&] { return harness.popupOpen("closeSettingsDialog"); }));
    ASSERT_TRUE(harness.click("closeSettingsKeepEditing"));
    EXPECT_TRUE(QTest::qWaitFor([&] { return !harness.popupOpen("closeSettingsDialog"); }));
    expectStillEditing();

    ASSERT_TRUE(harness.requestShutdown("quit"));
    QTest::keyClick(harness.window, Qt::Key_Escape);
    EXPECT_TRUE(QTest::qWaitFor([&] { return !harness.popupOpen("closeSettingsDialog"); }));
    expectStillEditing();

    // The declined quit must not run on a later plain close.
    draft->setDisableOnFullscreen(true);
    ASSERT_FALSE(draft->hasPendingChanges());
    harness.window->close();
    EXPECT_TRUE(QTest::qWaitFor([&] { return !harness.window->isVisible(); }));
    EXPECT_EQ(harness.count("quitCount"), 0);
    EXPECT_EQ(harness.count("restartCount"), 0);
}

TEST(QmlContractTest, DashboardSeekbarRespectsInteractiveSettingAndSeeks) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("enabled: nowPlaying.canSeek && settings.seekbarInteractive"));
    expectContains(dashboard, QStringLiteral("nowPlaying.seekToFraction(fraction)"));
    expectContains(dashboard, QStringLiteral("dashboardSeekTrack.dragFraction = fraction"));
}

TEST(QmlContractTest, TaskbarShowcaseIncludesMusicAndDiscordWidgets) {
    const QString scene = loadSource("tools/store/showcase/qml/SceneWidget.qml");
    expectContains(scene, QStringLiteral("name: \"widget-bars\""));
    expectContains(scene, QStringLiteral("name: \"discord-widget\""));
}

TEST(QmlContractTest, DiscordVoiceChannelCanShowInWidgetWithoutMedia) {
    const QString widget = loadSource("Views/DiscordWidget.qml");
    expectContains(widget, QStringLiteral("pro.discordVoiceChannelEnabled"));
    expectContains(widget, QStringLiteral("discordVoice.channelActive && !settings.focusMode"));
    expectContains(widget, QStringLiteral("model: discordVoice.participants"));
    EXPECT_FALSE(widget.contains(QStringLiteral("settings.taskbarWidgetEnabled")));
    EXPECT_FALSE(widget.contains(QStringLiteral("nowPlaying")));
    EXPECT_FALSE(loadSource("Views/TaskbarWidget.qml").contains(QStringLiteral("discordVoice")));
    expectContains(loadSource("Views/App.qml"), QStringLiteral("property DiscordWidget discordWidget"));
}

TEST(QmlContractTest, DisabledDiscordSettingsHideConnectionUiButKeepAuthorizationRemoval) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    const int start = dashboard.indexOf(QStringLiteral("id: discordWidgetSection"));
    const int end = dashboard.indexOf(QStringLiteral("id: peripheralWidgetSection"), start);
    ASSERT_GE(start, 0);
    ASSERT_GT(end, start);
    const QString card = dashboard.mid(start, end - start);
    expectContains(card, QStringLiteral("connectionEnabled: discordVoice.configured && pro.discordVoiceChannelEnabled"));
    expectContains(card, QStringLiteral("visible: discordWidgetSection.connectionEnabled && discordVoice.status.length > 0"));
    expectContains(card, QStringLiteral("visible: discordWidgetSection.connectionEnabled && discordVoice.controlError.length > 0"));
    expectContains(card, QStringLiteral("visible: discordWidgetSection.connectionEnabled && !discordVoice.voiceControlsAuthorized"));
    expectContains(card, QStringLiteral("qsTr(\"Turn on Discord Widget to connect.\")"));
    expectContains(card, QStringLiteral("visible: discordVoice.configured\n"
                                       "                                    glyph: Fluent.dismiss\n"
                                       "                                    text: qsTr(\"Forget Discord authorization\")"));
    expectContains(card, QStringLiteral("onClicked: dash.discordControlsRequested()"));
    expectContains(loadSource("Views/App.qml"),
                   QStringLiteral("onDiscordControlsRequested: discordWidget.openAccessibleControls(dashboard)"));
}

TEST(QmlContractTest, DiscordWidgetIsIndependentAndUpdatesSpeakingRingWithoutReplacingAvatar) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setOnboardingCompleted(true);
    settings.setTaskbarWidgetEnabled(false);
    settings.setReduceMotion(true);
    settings.setAppTheme(2);
    ThemeController widgetTheme(&settings);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    QQmlComponent platform(&engine);
    platform.setData(R"(import QtQuick
        QtObject {
            property bool discordVoiceChannelEnabled: true
            property bool taskbarWidgetAdaptiveColors: false
            property int taskbarWidgetLayout: 0
            property bool peripheralsWidgetSeparatePages: true
            property bool taskbarAbove: false
            property string events: ""
            property color accent: "#5865F2"
            property color border: "#333333"
            signal changed()
            function widgetPosition(monitor, side, offset, width, height) {
                return Qt.point((side === 1 ? (1920 - width) / 2 : 0) + offset, 100)
            }
            function geometry(monitor) { return Qt.rect(0, 0, 1920, 1080) }
            function pinAboveTaskbar(widget) { var wasAbove = taskbarAbove; taskbarAbove = false; return wasAbove }
            function debug(text) {}
            function event(category, text) { events += category + ": " + text + "\n" }
            function isLocked() { return false }
            function isFullscreen(monitor) { return false }
            function widgetFits(monitor) { return true }
        })", QUrl());
    std::unique_ptr<QObject> mock(platform.create());
    ASSERT_TRUE(mock) << platform.errorString().toStdString();
    for(const char* name : {"pro", "taskbar", "log", "fullscreen", "monitors", "taskbarBackdrop"})
        engine.rootContext()->setContextProperty(QString::fromLatin1(name), mock.get());
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &widgetTheme);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    DiscordParticipantModel participants;
    QVector<mf::DiscordVoiceParticipant> members{{"1", "Member", "", false, false, false}};
    participants.setParticipants(members);
    QQmlComponent voiceComponent(&engine);
    voiceComponent.setData(R"(import QtQuick
        QtObject {
            property bool channelActive: true
            property string channelName: "General"
            property string guildName: "Server"
            property var participants
            property bool connected: true
            property bool connectionBusy: false
            property bool voiceControlsAuthorized: false
            property bool canControlVoice: false
            property bool voiceSettingsKnown: true
            property bool selfMuted: false
            property bool selfDeafened: false
            property string currentUserId: "self"
            property int leaveRequests: 0
            property int combinedUnmuteRequests: 0
            property string muteTarget: ""
            property bool requestedMute: false
            signal controlErrorOccurred(string message)
            function authorizeVoiceControls() { voiceControlsAuthorized = true; canControlVoice = true }
            function reconnect() { connected = true }
            function setSelfMuted(muted) { selfMuted = muted }
            function setSelfDeafened(deafened) { selfDeafened = deafened }
            function unmuteAndUndeafen() { combinedUnmuteRequests++; selfMuted = false; selfDeafened = false }
            function setParticipantMuted(userId, muted) { muteTarget = userId; requestedMute = muted }
            function leaveVoiceChannel() { leaveRequests++ }
        })", QUrl());
    std::unique_ptr<QObject> voice(voiceComponent.create());
    ASSERT_TRUE(voice) << voiceComponent.errorString().toStdString();
    voice->setProperty("participants", QVariant::fromValue<QObject*>(&participants));
    engine.rootContext()->setContextProperty(QStringLiteral("discordVoice"), voice.get());
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/DiscordWidget.qml")),
                            QQmlComponent::PreferSynchronous);
    std::unique_ptr<QObject> widget(component.create());
    ASSERT_TRUE(widget) << component.errorString().toStdString();
    EXPECT_TRUE(widget->property("visible").toBool());
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "updatePosition"));
    mock->setProperty("events", QString());
    settings.setTaskbarWidgetOffset(30);
    expectContains(mock->property("events").toString(), QStringLiteral("DiscordWidget.position:"));
    mock->setProperty("events", QString());
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "updatePosition"));
    EXPECT_TRUE(mock->property("events").toString().isEmpty());
    mock->setProperty("taskbarAbove", true);
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "updatePosition"));
    expectContains(mock->property("events").toString(),
                   QStringLiteral("DiscordWidget.stacking: taskbar was above widget; re-pin requested"));
    EXPECT_FALSE(settings.taskbarWidgetEnabled());
    auto* window = qobject_cast<QQuickWindow*>(widget.get());
    ASSERT_TRUE(window);
    auto* avatar = findVisualItem(window->contentItem(), QStringLiteral("discordParticipant-1"));
    ASSERT_TRUE(avatar);
    auto* channelControl = findVisualItem(window->contentItem(), QStringLiteral("discordChannelControl"));
    auto* participantControl = findVisualItem(avatar, QStringLiteral("discordParticipantControl-1"));
    ASSERT_TRUE(channelControl);
    ASSERT_TRUE(participantControl);
    auto* accessibleChannel = QAccessible::queryAccessibleInterface(channelControl);
    auto* accessibleParticipant = QAccessible::queryAccessibleInterface(participantControl);
    ASSERT_TRUE(accessibleChannel);
    ASSERT_TRUE(accessibleParticipant);
    EXPECT_EQ(accessibleChannel->role(), QAccessible::Button);
    EXPECT_EQ(accessibleChannel->text(QAccessible::Name), QStringLiteral("Server - General"));
    EXPECT_EQ(accessibleParticipant->role(), QAccessible::Button);
    EXPECT_EQ(accessibleParticipant->text(QAccessible::Name), QStringLiteral("Member"));
    ASSERT_TRUE(accessibleChannel->actionInterface());
    ASSERT_TRUE(accessibleParticipant->actionInterface());
    EXPECT_TRUE(accessibleChannel->actionInterface()->actionNames().contains(QAccessibleActionInterface::pressAction()));
    EXPECT_TRUE(accessibleParticipant->actionInterface()->actionNames().contains(QAccessibleActionInterface::pressAction()));
    EXPECT_TRUE(window->flags().testFlag(Qt::WindowDoesNotAcceptFocus));
    QObject* ring = avatar->findChild<QObject*>(QStringLiteral("speakingRing"));
    ASSERT_TRUE(ring);
    members[0].speaking = true;
    participants.setParticipants(members);
    EXPECT_EQ(findVisualItem(window->contentItem(), QStringLiteral("discordParticipant-1")), avatar);
    EXPECT_EQ(QQmlProperty(ring, QStringLiteral("border.color")).read().value<QColor>(), QColor("#43B581"));
    EXPECT_EQ(QQmlProperty(ring, QStringLiteral("border.width")).read().toInt(), 2);
    members[0].speaking = false;
    participants.setParticipants(members);
    EXPECT_EQ(QQmlProperty(ring, QStringLiteral("border.width")).read().toInt(), 1);
    participants.upsertParticipant({"2", "New member", "", false, false, false});
    EXPECT_EQ(findVisualItem(window->contentItem(), QStringLiteral("discordParticipant-1")), avatar);
    EXPECT_NE(findVisualItem(window->contentItem(), QStringLiteral("discordParticipant-2")), nullptr);
    participants.removeParticipant("2");
    EXPECT_EQ(findVisualItem(window->contentItem(), QStringLiteral("discordParticipant-1")), avatar);
    auto* menu = widget->findChild<QObject*>(QStringLiteral("discordControlsMenu"));
    auto* selfMute = widget->findChild<QObject*>(QStringLiteral("selfMuteControl"));
    auto* selfDeafen = widget->findChild<QObject*>(QStringLiteral("selfDeafenControl"));
    auto* combinedUnmute = widget->findChild<QObject*>(QStringLiteral("unmuteAndUndeafenControl"));
    auto* localMute = widget->findChild<QObject*>(QStringLiteral("participantMuteControl"));
    auto* leave = widget->findChild<QObject*>(QStringLiteral("leaveVoiceControl"));
    auto* authorize = widget->findChild<QObject*>(QStringLiteral("authorizeVoiceControls"));
    ASSERT_TRUE(menu);
    ASSERT_TRUE(selfMute);
    ASSERT_TRUE(selfDeafen);
    ASSERT_TRUE(combinedUnmute);
    ASSERT_TRUE(localMute);
    ASSERT_TRUE(leave);
    ASSERT_TRUE(authorize);
    EXPECT_FALSE(selfMute->property("enabled").toBool());
    EXPECT_FALSE(selfDeafen->property("enabled").toBool());
    EXPECT_FALSE(combinedUnmute->property("enabled").toBool());
    EXPECT_FALSE(leave->property("enabled").toBool());
    QQuickWindow returnWindow;
    returnWindow.resize(200, 100);
    returnWindow.show();
    returnWindow.requestActivate();
    ASSERT_TRUE(QTest::qWaitFor([&returnWindow] { return returnWindow.isActive(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "openAccessibleControls",
                                         Q_ARG(QVariant, QVariant::fromValue<QObject*>(&returnWindow))));
    auto* menuContent = menu->property("contentItem").value<QQuickItem*>();
    ASSERT_TRUE(menuContent);
    ASSERT_TRUE(QTest::qWaitFor([menuContent, window] {
        return menuContent->window() && menuContent->window() != window && menuContent->window()->isVisible();
    }));
    EXPECT_GT(menuContent->window()->height(), window->height());
    auto* controlsWindow = widget->findChild<QQuickWindow*>(QStringLiteral("discordControlsWindow"));
    ASSERT_TRUE(controlsWindow);
    EXPECT_EQ(menuContent->window(), controlsWindow);
    auto* participantsMenu = widget->findChild<QObject*>(QStringLiteral("discordParticipantsMenu"));
    auto* participantMenu = widget->findChild<QObject*>(QStringLiteral("discordParticipantMenu-1"));
    auto* participantAction = widget->findChild<QQuickItem*>(QStringLiteral("discordParticipantMenuAction-1"));
    ASSERT_TRUE(participantsMenu);
    ASSERT_TRUE(participantMenu);
    ASSERT_TRUE(participantAction);
    EXPECT_TRUE(menu->property("selfContext").toBool());
    voice->setProperty("voiceControlsAuthorized", true);
    voice->setProperty("canControlVoice", true);
    ASSERT_TRUE(QTest::qWaitFor([controlsWindow] { return controlsWindow->isActive(); }));
    QTest::keyClick(controlsWindow, Qt::Key_Down);
    const int firstMenuIndex = menu->property("currentIndex").toInt();
    QTest::keyClick(controlsWindow, Qt::Key_Down);
    const int secondMenuIndex = menu->property("currentIndex").toInt();
    QTest::keyClick(controlsWindow, Qt::Key_Return);
    ASSERT_TRUE(QTest::qWaitFor([&voice] { return voice->property("selfMuted").toBool(); }))
        << "first=" << firstMenuIndex << " second=" << secondMenuIndex
        << " deaf=" << voice->property("selfDeafened").toBool()
        << " authorized=" << voice->property("voiceControlsAuthorized").toBool()
        << " focus=" << controlsWindow->activeFocusItem();
    ASSERT_TRUE(QTest::qWaitFor([controlsWindow] { return !controlsWindow->isVisible(); }));
    ASSERT_TRUE(QTest::qWaitFor([&returnWindow] { return returnWindow.isActive(); }));
    voice->setProperty("selfMuted", false);
    voice->setProperty("voiceControlsAuthorized", false);
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "openAccessibleControls",
                                         Q_ARG(QVariant, QVariant::fromValue<QObject*>(&returnWindow))));
    ASSERT_TRUE(QTest::qWaitFor([controlsWindow] { return controlsWindow->isActive(); }));
    QTest::keyClick(controlsWindow, Qt::Key_Down);
    QTest::keyClick(controlsWindow, Qt::Key_Right);
    ASSERT_TRUE(QTest::qWaitFor([participantsMenu] { return participantsMenu->property("visible").toBool(); }))
        << "index=" << menu->property("currentIndex").toInt()
        << " focus=" << controlsWindow->activeFocusItem()
        << " visible=" << menu->property("visible").toBool()
        << " window=" << controlsWindow->isVisible()
        << " active=" << controlsWindow->isActive();
    auto* participantsContent = participantsMenu->property("contentItem").value<QQuickItem*>();
    ASSERT_TRUE(participantsContent);
    const QPointF participantsOrigin = participantsContent->mapToScene(QPointF(0, 0));
    EXPECT_GE(participantsOrigin.x(), 0);
    EXPECT_GE(participantsOrigin.y(), 0);
    EXPECT_LE(participantsOrigin.x() + participantsContent->width(), controlsWindow->width());
    EXPECT_LE(participantsOrigin.y() + participantsContent->height(), controlsWindow->height());
    QTest::keyClick(controlsWindow, Qt::Key_Down);
    QTest::keyClick(controlsWindow, Qt::Key_Right);
    ASSERT_TRUE(QTest::qWaitFor([participantMenu] { return participantMenu->property("visible").toBool(); }));
    QTest::keyClick(controlsWindow, Qt::Key_Down);
    QTest::keyClick(controlsWindow, Qt::Key_Return);
    ASSERT_TRUE(QTest::qWaitFor([&voice] { return voice->property("muteTarget").toString() == QStringLiteral("1"); }));
    EXPECT_TRUE(voice->property("requestedMute").toBool());
    ASSERT_TRUE(QTest::qWaitFor([&returnWindow] { return returnWindow.isActive(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "openAccessibleControls",
                                         Q_ARG(QVariant, QVariant::fromValue<QObject*>(&returnWindow))));
    ASSERT_TRUE(QTest::qWaitFor([controlsWindow] { return controlsWindow->isActive(); }));
    QQuickWindow otherWindow;
    otherWindow.resize(200, 100);
    otherWindow.show();
    otherWindow.requestActivate();
    ASSERT_TRUE(QTest::qWaitFor([&otherWindow, controlsWindow] {
        return otherWindow.isActive() && !controlsWindow->isVisible();
    }));
    otherWindow.hide();
    returnWindow.hide();
    voice->setProperty("canControlVoice", false);
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "openControls",
                                         Q_ARG(QVariant, QVariant::fromValue<QObject*>(avatar))));
    const QString widgetSource = loadSource("Views/DiscordWidget.qml");
    EXPECT_FALSE(widgetSource.contains(QStringLiteral("popupType:")));
    EXPECT_FALSE(widgetSource.contains(QStringLiteral("Popup.Window")));
    voice->setProperty("channelName", "<b>General</b>");
    voice->setProperty("guildName", "<i>Server</i>");
    for(const char* name : {"discordChannelName", "discordGuildName", "widgetTooltipText"}) {
        auto* label = widget->findChild<QObject*>(QString::fromLatin1(name));
        ASSERT_TRUE(label) << name;
        EXPECT_EQ(label->property("textFormat").toInt(), 0); // Text.PlainText.
    }
    auto* separator = widget->findChild<QObject*>(QStringLiteral("selfControlsSeparator"));
    ASSERT_TRUE(separator);
    const auto expectSelfControls = [&](bool shown) {
        for(auto* action : {selfMute, selfDeafen, combinedUnmute, leave, separator}) {
            EXPECT_EQ(action->property("visible").toBool(), shown);
            if(shown)
                EXPECT_GT(action->property("height").toDouble(), 0);
            else
                EXPECT_EQ(action->property("height").toDouble(), 0);
        }
    };
    expectSelfControls(false);
    EXPECT_TRUE(localMute->property("visible").toBool());
    voice->setProperty("currentUserId", "1");
    expectSelfControls(true);
    EXPECT_FALSE(localMute->property("visible").toBool());
    voice->setProperty("currentUserId", "");
    expectSelfControls(false);
    EXPECT_FALSE(localMute->property("visible").toBool());
    voice->setProperty("currentUserId", "self");
    menu->setProperty("targetParticipant", QVariant::fromValue<QObject*>(nullptr));
    expectSelfControls(true);
    EXPECT_FALSE(localMute->property("visible").toBool());
    const auto luminance = [](const QColor& color) {
        const auto linear = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
    };
    const auto verifyContrast = [&] {
        QObject* background = widget->findChild<QObject*>(QStringLiteral("voiceMenuBackground"));
        ASSERT_TRUE(background);
        const double back = luminance(background->property("color").value<QColor>());
        for(auto* action : {selfMute, selfDeafen, combinedUnmute, leave, authorize}) {
            QObject* label = action->findChild<QObject*>(QStringLiteral("menuActionLabel"));
            ASSERT_TRUE(label);
            const double foreground = luminance(label->property("color").value<QColor>());
            EXPECT_GE((qMax(back, foreground) + 0.05) / (qMin(back, foreground) + 0.05), 4.5);
            EXPECT_EQ(label->property("opacity").toDouble(), 1.0);
        }
    };
    verifyContrast();
    settings.setAppTheme(1);
    verifyContrast();
    QMetaObject::invokeMethod(menu, "close");
    EXPECT_FALSE(controlsWindow->isVisible());
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "openAccessibleControls",
                                         Q_ARG(QVariant, QVariant::fromValue<QObject*>(nullptr))));
    ASSERT_TRUE(QTest::qWaitFor([controlsWindow] { return controlsWindow->isVisible(); }))
        << "eligible=" << widget->property("eligible").toBool()
        << " widgetVisible=" << window->isVisible()
        << " pageActive=" << widget->property("pageActive").toBool()
        << " menuVisible=" << menu->property("visible").toBool();
    EXPECT_TRUE(window->flags().testFlag(Qt::WindowDoesNotAcceptFocus));
    QMetaObject::invokeMethod(menu, "close");
    voice->setProperty("connected", false);
    voice->setProperty("connectionBusy", true);
    EXPECT_FALSE(authorize->property("enabled").toBool());
    voice->setProperty("connectionBusy", false);
    EXPECT_TRUE(authorize->property("enabled").toBool());
    EXPECT_EQ(authorize->property("text").toString(), QStringLiteral("Reconnect"));
    QMetaObject::invokeMethod(authorize, "triggered");
    EXPECT_TRUE(voice->property("connected").toBool());
    QMetaObject::invokeMethod(authorize, "triggered");
    EXPECT_TRUE(selfMute->property("enabled").toBool());
    EXPECT_TRUE(selfDeafen->property("enabled").toBool());
    for(bool muted : {false, true}) {
        for(bool deafened : {false, true}) {
            voice->setProperty("selfMuted", muted);
            voice->setProperty("selfDeafened", deafened);
            EXPECT_EQ(combinedUnmute->property("enabled").toBool(), muted && deafened);
        }
    }
    voice->setProperty("voiceSettingsKnown", false);
    EXPECT_FALSE(combinedUnmute->property("enabled").toBool());
    voice->setProperty("voiceSettingsKnown", true);
    voice->setProperty("canControlVoice", false);
    EXPECT_FALSE(combinedUnmute->property("enabled").toBool());
    voice->setProperty("canControlVoice", true);
    QMetaObject::invokeMethod(combinedUnmute, "triggered");
    EXPECT_EQ(voice->property("combinedUnmuteRequests").toInt(), 1);
    EXPECT_FALSE(voice->property("selfMuted").toBool());
    EXPECT_FALSE(voice->property("selfDeafened").toBool());
    EXPECT_FALSE(combinedUnmute->property("enabled").toBool());
    QMetaObject::invokeMethod(selfDeafen, "triggered");
    EXPECT_TRUE(voice->property("selfDeafened").toBool());
    EXPECT_EQ(selfDeafen->property("text").toString(), QStringLiteral("Undeafen myself"));
    QMetaObject::invokeMethod(selfDeafen, "triggered");
    EXPECT_FALSE(voice->property("selfDeafened").toBool());
    verifyContrast();
    settings.setAppTheme(2);
    verifyContrast();
    QMetaObject::invokeMethod(selfMute, "triggered");
    EXPECT_TRUE(voice->property("selfMuted").toBool());
    EXPECT_EQ(selfMute->property("text").toString(), QStringLiteral("Unmute microphone"));
    menu->setProperty("targetParticipant", QVariant::fromValue<QObject*>(avatar));
    voice->setProperty("selfMuted", true);
    voice->setProperty("selfDeafened", true);
    EXPECT_FALSE(combinedUnmute->property("enabled").toBool());
    EXPECT_FALSE(selfMute->property("enabled").toBool());
    EXPECT_FALSE(selfDeafen->property("enabled").toBool());
    EXPECT_FALSE(leave->property("enabled").toBool());
    EXPECT_EQ(localMute->property("text").toString(), QStringLiteral("Mute for me"));
    QMetaObject::invokeMethod(localMute, "triggered");
    EXPECT_EQ(voice->property("muteTarget").toString(), QStringLiteral("1"));
    EXPECT_TRUE(voice->property("requestedMute").toBool());
    participants.setLocallyMuted("1", true);
    EXPECT_EQ(localMute->property("text").toString(), QStringLiteral("Unmute for me"));
    menu->setProperty("targetParticipant", QVariant::fromValue<QObject*>(nullptr));
    QMetaObject::invokeMethod(leave, "triggered");
    EXPECT_EQ(voice->property("leaveRequests").toInt(), 1);
    QQmlPropertyMap media;
    media.insert("visible", true);
    media.insert("width", 180);
    media.insert("precedingWidth", 0);
    media.insert("eligible", true);
    media.insert("naturalWidth", 180);
    media.insert("naturalHeight", 40);
    QQmlPropertyMap peripheral;
    peripheral.insert("visible", true);
    peripheral.insert("width", 60);
    peripheral.insert("precedingWidth", 188);
    peripheral.insert("eligible", true);
    peripheral.insert("widestSectionWidth", 60);
    peripheral.insert("naturalHeight", 32);
    peripheral.insert("deviceSections", QVariantList{QVariantMap{{"label", "Bluetooth"}}});
    widget->setProperty("mediaWidget", QVariant::fromValue<QObject*>(&media));
    widget->setProperty("peripheralsWidget", QVariant::fromValue<QObject*>(&peripheral));
    EXPECT_EQ(widget->property("precedingWidth").toInt(), 256);
    for(int i = 2; i <= 8; ++i)
        participants.upsertParticipant({QString::number(i), QStringLiteral("Member %1").arg(i), ""});
    media.insert("visible", false);
    peripheral.insert("width", 54);
    peripheral.insert("precedingWidth", 0);
    settings.setTaskbarWidgetSide(1);
    EXPECT_EQ(widget->property("naturalWidth").toInt(), 388);
    const int peripheralX = (1920 - 54) / 2 + settings.taskbarWidgetOffset();
    EXPECT_EQ(widget->property("x").toInt(), peripheralX + 54 + 8);
    media.insert("visible", true);
    media.insert("width", 240);
    peripheral.insert("precedingWidth", (240 + 54) / 2 + 8);
    EXPECT_EQ(widget->property("x").toInt(), peripheralX + peripheral.value("precedingWidth").toInt() + 54 + 8);
    settings.setTaskbarWidgetSide(0);
    media.insert("width", 180);
    peripheral.insert("width", 60);
    peripheral.insert("precedingWidth", 188);
    QQmlComponent stackComponent(&engine,
        QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/WidgetStack.qml")));
    std::unique_ptr<QObject> stack(stackComponent.create());
    ASSERT_TRUE(stack) << stackComponent.errorString().toStdString();
    stack->setProperty("mediaWidget", QVariant::fromValue<QObject*>(&media));
    stack->setProperty("peripheralsWidget", QVariant::fromValue<QObject*>(&peripheral));
    stack->setProperty("discordWidget", QVariant::fromValue<QObject*>(widget.get()));
    widget->setProperty("stack", QVariant::fromValue<QObject*>(stack.get()));
    mock->setProperty("taskbarWidgetLayout", 1);
    EXPECT_EQ(stack->property("pages").value<QJSValue>().toVariant().toStringList(),
              (QStringList{"media", "discord", "Bluetooth"}));
    EXPECT_EQ(stack->property("current").toString(), QStringLiteral("media"));
    EXPECT_EQ(widget->property("precedingWidth").toInt(), 0);
    ASSERT_TRUE(QTest::qWaitFor([&widget] { return !widget->property("visible").toBool(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(stack.get(), "cycle", Q_ARG(QVariant, 1)));
    EXPECT_EQ(stack->property("current").toString(), QStringLiteral("discord"));
    EXPECT_TRUE(stack->property("activeSection").toString().isEmpty());
    ASSERT_TRUE(QTest::qWaitFor([&widget] { return widget->property("visible").toBool(); }));
    EXPECT_EQ(widget->property("height").toInt(), 40);
    EXPECT_EQ(widget->property("x").toInt(), settings.taskbarWidgetOffset());
    for(int i = 2; i <= 9; ++i)
        participants.upsertParticipant({QString::number(i), QStringLiteral("Member %1").arg(i), ""});
    EXPECT_GT(widget->property("naturalWidth").toInt(), media.value("naturalWidth").toInt());
    EXPECT_EQ(stack->property("frameWidth").toInt(), widget->property("naturalWidth").toInt());
    EXPECT_EQ(widget->property("width").toInt(), stack->property("frameWidth").toInt());
    auto* viewport = findVisualItem(window->contentItem(), QStringLiteral("discordAvatarViewport"));
    ASSERT_TRUE(viewport);
    ASSERT_TRUE(QTest::qWaitFor([&stack] { return !stack->property("cooldown").toBool(); }));
    const auto wheelOverAvatars = [window](const QPoint& delta) {
        const QPoint point(150, window->height() / 2);
        QTest::mouseMove(window, point);
        QWheelEvent event(point, window->mapToGlobal(point), {}, delta,
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &event);
    };
    wheelOverAvatars(QPoint(-120, 0));
    EXPECT_EQ(stack->property("current").toString(), QStringLiteral("discord"));
    ASSERT_TRUE(QTest::qWaitFor([viewport] { return viewport->property("contentX").toDouble() > 0; }));
    wheelOverAvatars(QPoint(0, -120));
    EXPECT_EQ(stack->property("current").toString(), QStringLiteral("Bluetooth"));
    EXPECT_EQ(stack->property("activeSection").toString(), QStringLiteral("Bluetooth"));
    ASSERT_TRUE(QTest::qWaitFor([&widget] { return !widget->property("visible").toBool(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(widget.get(), "openAccessibleControls",
                                         Q_ARG(QVariant, QVariant::fromValue<QObject*>(nullptr))));
    EXPECT_EQ(stack->property("current").toString(), QStringLiteral("discord"));
    EXPECT_TRUE(controlsWindow->isVisible());
    QMetaObject::invokeMethod(menu, "close");
    media.insert("eligible", false);
    peripheral.insert("eligible", false);
    EXPECT_EQ(stack->property("current").toString(), QStringLiteral("discord"));
    ASSERT_TRUE(QTest::qWaitFor([&widget] { return widget->property("visible").toBool(); }));
    voice->setProperty("channelActive", false);
    EXPECT_TRUE(stack->property("current").toString().isEmpty());
    EXPECT_FALSE(widget->property("visible").toBool());
    voice->setProperty("channelActive", true);
    ASSERT_TRUE(QTest::qWaitFor([&widget] { return widget->property("visible").toBool(); }));
    mock->setProperty("taskbarWidgetLayout", 0);
    EXPECT_EQ(widget->property("precedingWidth").toInt(), 256);
    EXPECT_EQ(widget->property("width").toInt(), widget->property("naturalWidth").toInt());
    EXPECT_TRUE(widget->property("visible").toBool());
    mock->setProperty("discordVoiceChannelEnabled", false);
    EXPECT_FALSE(widget->property("visible").toBool());
    mock->setProperty("discordVoiceChannelEnabled", true);
    settings.setFocusMode(true);
    EXPECT_FALSE(widget->property("visible").toBool());
    settings.setFocusMode(false);
    accessibleChannel->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    EXPECT_TRUE(menu->property("selfContext").toBool());
    QMetaObject::invokeMethod(menu, "close");
    accessibleParticipant->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    EXPECT_EQ(menu->property("targetParticipant").value<QObject*>(), avatar);
    QMetaObject::invokeMethod(menu, "close");
    voice->setProperty("channelActive", false);
    EXPECT_FALSE(widget->property("visible").toBool());
    widget->setProperty("stack", QVariant::fromValue<QObject*>(nullptr));
    for(const auto& record : warnings) {
        for(const auto& error : record[0].value<QList<QQmlError>>())
            ADD_FAILURE() << error.toString().toStdString();
    }
}

TEST(QmlContractTest, MediaEventsSwitchOneFlyoutAndRespectTriggerSettings) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setOnboardingCompleted(true);
    settings.setReduceMotion(false);
    settings.setFlyoutPosition(6);
    settings.setFlyoutMonitor(1);
    settings.setTaskbarWidgetMonitor(2);
    NowPlaying player;
    ThemeController theme(&settings, &player);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    QQmlComponent platform(&engine);
    platform.setData(R"(import QtQuick
        QtObject {
            property bool mediaSessionAvailable: true
            property int nextUpStyle: 1
            property int lastMonitor: -1
            property string events: ""
            function shouldBlock(enabled, monitor) { lastMonitor = monitor; return false }
            function event(category, message) { events += category + ": " + message + "\n" }
        })", QUrl());
    std::unique_ptr<QObject> platformObject(platform.create());
    ASSERT_TRUE(platformObject) << platform.errorString().toStdString();
    for(const char* name : {"capabilities", "fullscreen", "pro", "log"})
        engine.rootContext()->setContextProperty(QString::fromLatin1(name), platformObject.get());
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    engine.rootContext()->setContextProperty(QStringLiteral("nowPlaying"), &player);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    QQmlComponent component(&engine);
    component.setData(R"(import QtQuick
        import MediaFlyouts
        MediaFlyout {
            property int presentations: 0
            property string lastReason: ""
            property bool cardLeftWindow: false
            function present(reason) { visible = true; presentations++; lastReason = reason }
            onMorphChanged: if(frameWidth > windowWidth || frameHeight > windowHeight) cardLeftWindow = true
        })", QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/tests/MediaTest.qml")));
    std::unique_ptr<QObject> flyout(component.create());
    ASSERT_TRUE(flyout) << component.errorString().toStdString();
    auto* window = qobject_cast<QQuickWindow*>(flyout.get());
    ASSERT_TRUE(window);
    auto* card = flyout->findChild<QQuickItem*>(QStringLiteral("card"));
    auto* cover = flyout->findChild<QQuickItem*>(QStringLiteral("cover"));
    ASSERT_TRUE(card);
    ASSERT_TRUE(cover);
    flyout->setProperty("anchorY", 1.0);
    const auto morphing = [&flyout] { return flyout->property("morphing").toBool(); };
    player.applyTrack({});
    mf::TrackInfo track;
    track.title = QStringLiteral("First");
    track.sourceApp = QStringLiteral("Player.exe");
    track.state = mf::PlaybackState::Playing;
    player.applyTrack(track);
    EXPECT_EQ(platformObject->property("lastMonitor").toInt(), 2);
    EXPECT_TRUE(flyout->property("showingNowPlaying").toBool());
    EXPECT_EQ(flyout->property("lastReason").toString(), QStringLiteral("next-up"));
    EXPECT_EQ(flyout->property("height").toInt(), 64);
    EXPECT_FALSE(morphing());
    EXPECT_EQ(cover->width(), 36);
    EXPECT_GT(cover->x(), 14);
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window));
    player.seekDetected();
    EXPECT_EQ(flyout->property("presentations").toInt(), 1);
    settings.setFlyoutPosition(4);
    track.state = mf::PlaybackState::Paused;
    player.applyTrack(track);
    EXPECT_EQ(platformObject->property("lastMonitor").toInt(), 1);
    EXPECT_FALSE(flyout->property("showingNowPlaying").toBool());
    EXPECT_EQ(flyout->property("lastReason").toString(), QStringLiteral("playback"));
    // The window takes both sizes at once. The card starts as the pill and keeps its bottom edge.
    EXPECT_TRUE(morphing());
    EXPECT_EQ(window->width(), 380);
    EXPECT_GE(window->height(), 150);
    EXPECT_EQ(card->height(), 48);
    EXPECT_EQ(card->y() + card->height(), window->height() - 8);
    ASSERT_TRUE(QTest::qWaitFor([&morphing] { return !morphing(); }, 2000));
    EXPECT_EQ(flyout->property("morph").toDouble(), 1.0);
    EXPECT_EQ(cover->x(), 14);
    EXPECT_EQ(cover->width(), 76);
    ASSERT_TRUE(QTest::qWaitFor([window] { return window->contentItem()->size() == QSizeF(window->size()); }, 2000));
    auto* mediaDetails = flyout->findChild<QQuickItem*>(QStringLiteral("mediaDetails"));
    ASSERT_TRUE(mediaDetails);
    ASSERT_TRUE(QTest::qWaitFor([mediaDetails] { return mediaDetails->isVisible() && mediaDetails->height() > 0; }, 2000));
    const auto detailsBounds = mediaDetails->mapRectToScene(mediaDetails->boundingRect());
    EXPECT_GE(detailsBounds.top(), 22);
    EXPECT_LE(detailsBounds.bottom(), window->height() - 22);
    track.title = QStringLiteral("Second");
    track.state = mf::PlaybackState::Playing;
    player.applyTrack(track);
    EXPECT_TRUE(flyout->property("showingNowPlaying").toBool());
    EXPECT_TRUE(morphing());
    EXPECT_GE(window->height(), 150);
    ASSERT_TRUE(QTest::qWaitFor([window] { return window->height() == 64; }, 2000));
    EXPECT_EQ(cover->width(), 36);
    EXPECT_FALSE(flyout->property("cardLeftWindow").toBool());
    settings.setMediaFlyoutOnPlayback(false);
    player.trackUpdated();
    EXPECT_TRUE(flyout->property("showingNowPlaying").toBool());
    settings.setMediaFlyoutOnSeek(true);
    player.seekDetected();
    EXPECT_FALSE(flyout->property("showingNowPlaying").toBool());
    EXPECT_EQ(flyout->property("lastReason").toString(), QStringLiteral("seek"));
    settings.setMediaFlyoutAlwaysDisplay(true);
    player.nextUpRequested();
    EXPECT_FALSE(flyout->property("showingNowPlaying").toBool());
    EXPECT_EQ(flyout->property("presentations").toInt(), 5);
    expectContains(platformObject->property("events").toString(), QStringLiteral("MediaFlyout.trigger: event=next-up"));
    expectContains(platformObject->property("events").toString(), QStringLiteral("MediaFlyout.trigger: event=seek"));
    settings.setFocusMode(true);
    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "showFlyout", Q_ARG(QVariant, false),
                                          Q_ARG(QVariant, false), Q_ARG(QVariant, QStringLiteral("playback"))));
    EXPECT_EQ(flyout->property("presentations").toInt(), 5);
    expectContains(platformObject->property("events").toString(),
                   QStringLiteral("MediaFlyout.blocked: reason=focus-mode trigger=playback"));
}

TEST(QmlContractTest, CanceledMediaSeekResumesAutoHideUnlessPinned) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setOnboardingCompleted(true);
    settings.setReduceMotion(true);
    settings.setMediaFlyoutOnPlayback(false);
    NowPlaying player;
    mf::TrackInfo track;
    track.title = QStringLiteral("Track");
    track.sourceApp = QStringLiteral("Player.exe");
    track.state = mf::PlaybackState::Paused;
    track.canSeek = true;
    player.applyTrack(track);
    ThemeController theme(&settings, &player);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    QQmlComponent platform(&engine);
    platform.setData(R"(import QtQuick
        QtObject {
            property bool mediaSessionAvailable: true
            property int nextUpStyle: 1
            property string events: ""
            function shouldBlock(enabled, monitor) { return false }
            function pinTopmost(window) {}
            function debug(message) {}
            function event(category, message) { events += category + ": " + message + "\n" }
        })", QUrl());
    std::unique_ptr<QObject> platformObject(platform.create());
    ASSERT_TRUE(platformObject) << platform.errorString().toStdString();
    for(const char* name : {"capabilities", "fullscreen", "pro", "log", "windowEffects", "taskbar"})
        engine.rootContext()->setContextProperty(QString::fromLatin1(name), platformObject.get());
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    engine.rootContext()->setContextProperty(QStringLiteral("nowPlaying"), &player);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    QQmlComponent component(&engine);
    component.setData(R"(import QtQuick
        import MediaFlyouts
        MediaFlyout { hideInterval: 150; homeX: -3000; homeY: -3000 })",
        QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/tests/MediaSeekTest.qml")));
    std::unique_ptr<QObject> flyout(component.create());
    ASSERT_TRUE(flyout) << component.errorString().toStdString();
    auto* seek = flyout->findChild<QObject*>(QStringLiteral("mediaSeekArea"));
    auto* seekTrack = flyout->findChild<QObject*>(QStringLiteral("mediaSeekTrack"));
    ASSERT_TRUE(seek);
    ASSERT_TRUE(seekTrack);
    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "showFlyout", Q_ARG(QVariant, false),
                                          Q_ARG(QVariant, false), Q_ARG(QVariant, QStringLiteral("test"))));
    ASSERT_TRUE(QMetaObject::invokeMethod(seek, "scrubStarted", Q_ARG(double, 0.5)));
    EXPECT_EQ(seekTrack->property("dragFraction").toDouble(), 0.5);
    QTest::qWait(300);
    EXPECT_TRUE(flyout->property("visible").toBool());
    ASSERT_TRUE(QMetaObject::invokeMethod(seek, "scrubCanceled"));
    EXPECT_EQ(seekTrack->property("dragFraction").toDouble(), -1);
    ASSERT_TRUE(QTest::qWaitFor([&flyout] { return !flyout->property("visible").toBool(); }, 2000));
    expectContains(platformObject->property("events").toString(), QStringLiteral("reason=seek-canceled"));

    settings.setMediaFlyoutAlwaysDisplay(true);
    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "showFlyout", Q_ARG(QVariant, false),
                                          Q_ARG(QVariant, false), Q_ARG(QVariant, QStringLiteral("test"))));
    ASSERT_TRUE(QMetaObject::invokeMethod(seek, "scrubStarted", Q_ARG(double, 0.5)));
    ASSERT_TRUE(QMetaObject::invokeMethod(seek, "scrubCanceled"));
    EXPECT_EQ(seekTrack->property("dragFraction").toDouble(), -1);
    QTest::qWait(300);
    EXPECT_TRUE(flyout->property("visible").toBool());
    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "stopAutoHide",
                                          Q_ARG(QVariant, QStringLiteral("test-end"))));
    flyout->setProperty("visible", false);
}

TEST(QmlContractTest, ResizingFlyoutKeepsItsScreenEdge) {
    const QString app = loadSource("Views/App.qml");
    const int start = app.indexOf(QStringLiteral("function anchorFor(posIndex)"));
    const int end = app.indexOf(QStringLiteral("function restack()"), start);
    ASSERT_GE(start, 0);
    ASSERT_GT(end, start);
    QJSEngine js;
    const QJSValue setup = js.evaluate(
        QStringLiteral("var Qt = { point: function(x, y) { return [x, y]; } };") + app.mid(start, end - start));
    ASSERT_FALSE(setup.isError()) << setup.toString().toStdString();
    const QStringList anchors{QStringLiteral("0,0"), QStringLiteral("0.5,0"), QStringLiteral("1,0"),
                               QStringLiteral("0,1"), QStringLiteral("0.5,1"), QStringLiteral("1,1"),
                               QStringLiteral("0.5,1")};
    for(int position = 0; position < anchors.size(); ++position)
        EXPECT_EQ(js.evaluate(QStringLiteral("anchorFor(%1).join()").arg(position)).toString(), anchors[position]);
    expectContains(app, QStringLiteral("f.anchorX = edge.x"));
    expectContains(app, QStringLiteral("f.anchorY = edge.y"));

    mftest::clearUserSettings();
    Settings settings;
    settings.setReduceMotion(false);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    QQmlComponent component(&engine);
    component.setData(R"(import QtQuick
        import MediaFlyouts
        FlyoutBase {
            width: 100
            height: 100
            snapOnResize: true
            function move(height, top) {
                base.height = height
                placeAt(10, top)
                positioned = true
                return y
            }
            id: base
        })", QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/tests/BaseTest.qml")));
    std::unique_ptr<QObject> flyout(component.create());
    ASSERT_TRUE(flyout) << component.errorString().toStdString();
    const auto move = [&flyout](int height, int top) {
        QVariant y;
        QMetaObject::invokeMethod(flyout.get(), "move", Q_RETURN_ARG(QVariant, y), Q_ARG(QVariant, height),
                                  Q_ARG(QVariant, top));
        return y.toInt();
    };
    EXPECT_EQ(move(100, 500), 500);
    // Same size: the stack moved it, so it slides.
    EXPECT_NE(move(100, 300), 300);
    // Own resize: no slide, the anchored edge must not move.
    EXPECT_EQ(move(200, 200), 200);
}

TEST(QmlContractTest, FlyoutsAboveWidgetShareStackDespiteDifferentMonitorSettings) {
    const QString app = loadSource("Views/App.qml");
    const int start = app.indexOf(QStringLiteral("function positionIndexFor(f)"));
    const int end = app.indexOf(QStringLiteral("property Connections settingsConnection"), start);
    ASSERT_GE(start, 0);
    ASSERT_GT(end, start);
    QJSEngine js;
    const QJSValue setup = js.evaluate(R"(
        var Qt = { point: function(x, y) { return {x: x, y: y}; } };
        var settings = { flyoutPosition: 6, flyoutPositionOverrideEnabled: false,
                         mediaFlyoutPosition: 6, lockKeysFlyoutPosition: 1,
                         volumeFlyoutPosition: 2, chargerFlyoutPosition: 3, flyoutMonitor: 0,
                         peripheralFlyoutPosition: 6, peripheralFlyoutMonitor: 2,
                         taskbarWidgetMonitor: 2, taskbarWidgetSide: 0, taskbarWidgetOffset: 0,
                         effectiveFlyoutPosition: function(position) {
                             return this.flyoutPositionOverrideEnabled || position < 0 ? this.flyoutPosition : position;
                         },
                         effectiveFlyoutMonitor: function(position, monitor) {
                             return position === 6 ? this.taskbarWidgetMonitor : monitor;
                         } };
        function makeFlyout(width, height) {
            return { visible: true, width: width, height: height,
                     placeAt: function(x, y) { this.x = x; this.y = y; } };
        }
        var flyout = makeFlyout(380, 160);
        var peripheralFlyout = makeFlyout(192, 90);
        var volumeFlyout = {}, chargerFlyout = {}, lockKeysFlyout = {};
        var flyoutStack = [flyout, peripheralFlyout];
        var taskbarWidget = {width: 220, height: 40};
        var taskbar = {widgetPosition: function() { return Qt.point(100, 1000); }};
        var monitors = {geometry: function() { return {x: 0, width: 1920}; }};
        var placement = {positionAt: function(w, h, p, m) { return Qt.point(m * 1000, 1000); }};
    )" + app.mid(start, end - start));
    ASSERT_FALSE(setup.isError()) << setup.toString().toStdString();
    const QJSValue above = js.evaluate(
        QStringLiteral("restack(); [flyout.x, flyout.y, peripheralFlyout.x, peripheralFlyout.y].join()"));
    ASSERT_FALSE(above.isError()) << above.toString().toStdString();
    EXPECT_EQ(above.toString(), QStringLiteral("20,828,114,728"));

    const QJSValue separate = js.evaluate(
        QStringLiteral("settings.mediaFlyoutPosition = 4; settings.peripheralFlyoutPosition = 4;"
                       "restack(); [flyout.x, flyout.y, peripheralFlyout.x, peripheralFlyout.y].join()"));
    ASSERT_FALSE(separate.isError()) << separate.toString().toStdString();
    EXPECT_EQ(separate.toString(), QStringLiteral("0,1000,2000,1000"));
    const QJSValue positions = js.evaluate(QStringLiteral(
        "settings.flyoutPositionOverrideEnabled = true;"
        "[positionIndexFor(flyout), positionIndexFor(lockKeysFlyout), positionIndexFor(volumeFlyout),"
        " positionIndexFor(peripheralFlyout), positionIndexFor(chargerFlyout)].join()"));
    ASSERT_FALSE(positions.isError()) << positions.toString().toStdString();
    EXPECT_EQ(positions.toString(), QStringLiteral("6,6,6,6,6"));
    const QJSValue individual = js.evaluate(QStringLiteral(
        "settings.flyoutPositionOverrideEnabled = false;"
        "[positionIndexFor(flyout), positionIndexFor(lockKeysFlyout), positionIndexFor(volumeFlyout),"
        " positionIndexFor(peripheralFlyout), positionIndexFor(chargerFlyout)].join()"));
    ASSERT_FALSE(individual.isError()) << individual.toString().toStdString();
    EXPECT_EQ(individual.toString(), QStringLiteral("4,1,2,4,3"));
}

TEST(QmlContractTest, SharedClickAndTransportComponentsReplaceInlineControls) {
    const char* clickConsumers[] = {
        "Views/Dashboard.qml",
        "Views/MediaFlyout.qml",
        "Views/TaskbarWidget.qml",
        "Views/VolumeFlyout.qml",
        "Views/PeripheralRow.qml",
        "Views/VolumeMixerWindow.qml",
    };
    for(const char* path : clickConsumers) {
        const QString source = loadSource(path);
        EXPECT_TRUE(source.contains(QStringLiteral("ClickArea {"))) << path;
        EXPECT_FALSE(source.contains(QStringLiteral("cursorShape: Qt.PointingHandCursor"))) << path;
    }

    EXPECT_TRUE(loadSource("Views/MediaFlyout.qml").contains(QStringLiteral("TransportButton {")));
    const QString dashboard = loadSource("Views/Dashboard.qml");
    EXPECT_TRUE(dashboard.contains(QStringLiteral("TransportButton {")));
    EXPECT_TRUE(dashboard.contains(QStringLiteral("Card {")));
    EXPECT_TRUE(loadSource("Views/WidgetButton.qml").contains(QStringLiteral("TransportButton {")));
}

TEST(QmlContractTest, SectionSeparatesExpansionFromItsMasterToggleAndRespectsLocks) {
    QQmlPropertyMap palette;
    palette.insert(QStringLiteral("card"), QColor("#232323"));
    palette.insert(QStringLiteral("cardHover"), QColor("#2A2A2A"));
    palette.insert(QStringLiteral("border"), QColor("#2E2E2E"));
    palette.insert(QStringLiteral("accent"), QColor("#FFFFFF"));
    palette.insert(QStringLiteral("accentBadge"), QColor("#26333D"));
    palette.insert(QStringLiteral("accentSoft"), QColor("#FFFFFF"));
    palette.insert(QStringLiteral("textPrimary"), QColor("#FFFFFF"));
    palette.insert(QStringLiteral("textSecondary"), QColor("#B8B8B8"));
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &palette);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import MediaFlyouts
        SettingSection {
            width: 440
            text: "Media Widget"
            description: "Playback controls and browser artwork."
            glyph: Fluent.musicNote
            property bool featureEnabled: true
            value: featureEnabled
            onToggled: featureEnabled = value
            unavailableNote: "No media available."
            Rectangle {
                objectName: "settingControl"
                width: parent.width
                height: 40
            }
        }
    )", QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/tests/SectionTest.qml")));
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    QQuickWindow window;
    std::unique_ptr<QObject> object(component.create());
    ASSERT_TRUE(object) << component.errorString().toStdString();
    auto* section = qobject_cast<QQuickItem*>(object.get());
    ASSERT_NE(section, nullptr);
    auto* header = section->findChild<QQuickItem*>(QStringLiteral("sectionHeader"));
    ASSERT_NE(header, nullptr);
    auto* control = section->findChild<QQuickItem*>(QStringLiteral("settingControl"));
    ASSERT_NE(control, nullptr);
    auto* master = section->findChild<QQuickItem*>(QStringLiteral("sectionToggle"));
    ASSERT_NE(master, nullptr);
    section->setParentItem(window.contentItem());
    window.resize(440, 200);
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    QSignalSpy toggled(header, SIGNAL(toggled()));
    ASSERT_TRUE(toggled.isValid());
    QSignalSpy featureToggled(section, SIGNAL(toggled(bool)));
    ASSERT_TRUE(featureToggled.isValid());
    EXPECT_TRUE(section->property("expanded").toBool());
    const qreal expandedHeight = section->height();
    EXPECT_GT(expandedHeight, header->height());
    EXPECT_TRUE(control->isVisible());
    ASSERT_NE(control->parentItem(), nullptr);
    EXPECT_EQ(control->parentItem()->childItems().size(), 1);
    EXPECT_TRUE(section->boundingRect().contains(control->mapRectToItem(section, control->boundingRect())));

    header->forceActiveFocus();
    QTest::keyClick(&window, Qt::Key_Space);
    EXPECT_FALSE(section->property("expanded").toBool());
    EXPECT_FALSE(control->isVisible());
    EXPECT_EQ(section->height(), header->height());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(220, 30));
    EXPECT_TRUE(section->property("expanded").toBool());
    EXPECT_TRUE(control->isVisible());
    EXPECT_EQ(section->height(), expandedHeight);
    EXPECT_EQ(toggled.size(), 2);

    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                     master->mapToItem(window.contentItem(), master->boundingRect().center()).toPoint());
    EXPECT_FALSE(section->property("featureEnabled").toBool());
    EXPECT_TRUE(section->property("expanded").toBool());
    EXPECT_EQ(toggled.size(), 2);
    ASSERT_EQ(featureToggled.size(), 1);
    EXPECT_FALSE(featureToggled.last().first().toBool());

    header->forceActiveFocus();
    QTest::keyClick(&window, Qt::Key_Space);
    ASSERT_FALSE(section->property("expanded").toBool());
    EXPECT_TRUE(master->isVisible());
    master->forceActiveFocus();
    QTest::keyClick(&window, Qt::Key_Space);
    EXPECT_TRUE(section->property("featureEnabled").toBool());
    EXPECT_FALSE(section->property("expanded").toBool());
    EXPECT_EQ(featureToggled.size(), 2);
    EXPECT_EQ(toggled.size(), 3);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                     master->mapToItem(window.contentItem(), master->boundingRect().center()).toPoint());
    EXPECT_FALSE(section->property("featureEnabled").toBool());
    EXPECT_FALSE(section->property("expanded").toBool());
    EXPECT_EQ(featureToggled.size(), 3);
    EXPECT_EQ(toggled.size(), 3);

    ASSERT_TRUE(section->setProperty("featureEnabled", true));
    EXPECT_TRUE(master->property("checked").toBool());
    EXPECT_EQ(featureToggled.size(), 3);
    ASSERT_TRUE(section->setProperty("available", false));
    EXPECT_FALSE(master->isEnabled());
    EXPECT_EQ(section->property("detail").toString(), QStringLiteral("No media available."));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                     master->mapToItem(window.contentItem(), master->boundingRect().center()).toPoint());
    EXPECT_TRUE(section->property("featureEnabled").toBool());
    EXPECT_EQ(featureToggled.size(), 3);

    ASSERT_TRUE(section->setProperty("available", true));
    ASSERT_TRUE(section->setProperty("locked", true));
    EXPECT_FALSE(master->isEnabled());
    auto* badge = section->findChild<QQuickItem*>(QStringLiteral("sectionProBadge"));
    ASSERT_NE(badge, nullptr);
    EXPECT_TRUE(badge->isVisible());
    EXPECT_EQ(section->property("detail").toString(),
              QStringLiteral("Pro feature. Get Pro on the Home page to use it."));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                     master->mapToItem(window.contentItem(), master->boundingRect().center()).toPoint());
    EXPECT_TRUE(section->property("featureEnabled").toBool());
    EXPECT_EQ(featureToggled.size(), 3);
    ASSERT_TRUE(section->setProperty("expanded", false));
    header->forceActiveFocus();
    QTest::keyClick(&window, Qt::Key_Space);
    EXPECT_TRUE(section->property("expanded").toBool());
    ASSERT_TRUE(section->setProperty("locked", false));
    EXPECT_TRUE(master->isEnabled());
    EXPECT_FALSE(badge->isVisible());
}

TEST(QmlContractTest, EverySettingsCardKeepsItsMasterSettingAndGuardsInTheHeader) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    const struct {
        const char* section;
        const char* setting;
        const char* guard;
    } cards[] = {
        {"mediaFlyoutSection", "mediaFlyoutEnabled", "available: capabilities.mediaSessionAvailable"},
        {"volumeFlyoutSection", "volumeFlyoutEnabled", "available: capabilities.audioAvailable"},
        {"lockKeysFlyoutSection", "lockKeysEnabled", "available: capabilities.lockKeysAvailable"},
        {"peripheralFlyoutSection", "peripheralFlyoutEnabled", "locked: entitlement.locked.peripheralBattery"},
        {"chargerFlyoutSection", "chargerFlyoutEnabled", "available: capabilities.chargerAvailable"},
        {"mediaWidgetSection", "taskbarWidgetEnabled", ""},
        {"discordWidgetSection", "discordVoiceChannelEnabled", "locked: entitlement.locked.taskbarWidgetOptions"},
        {"peripheralWidgetSection", "peripheralsWidgetEnabled", "locked: entitlement.locked.peripheralBattery"}
    };
    for(const auto& card : cards) {
        const int start = dashboard.indexOf(QStringLiteral("id: ") + QLatin1String(card.section));
        ASSERT_GE(start, 0);
        const int body = dashboard.indexOf(QStringLiteral("Column {"), start);
        ASSERT_GT(body, start);
        const QString header = dashboard.mid(start, body - start);
        const QString value = QStringLiteral("value: settings.") + QLatin1String(card.setting);
        const QString handler = QStringLiteral("onToggled: settings.%1 = value").arg(QLatin1String(card.setting));
        expectContains(header, value);
        expectContains(header, handler);
        EXPECT_EQ(dashboard.count(value), 1);
        EXPECT_EQ(dashboard.count(handler), 1);
        if(card.guard[0] != '\0')
            expectContains(header, QLatin1String(card.guard));
    }
}

TEST(QmlContractTest, RegistersAndStacksThePeripheralFlyout) {
    const QString source = loadSource("Views/App.qml");

    expectContains(source, QStringLiteral("property PeripheralFlyout peripheralFlyout"));
    expectContains(source, QStringLiteral("flyoutStack: [flyout, volumeFlyout, lockKeysFlyout, peripheralFlyout, chargerFlyout]"));
    expectContains(source, QStringLiteral("settings.peripheralFlyoutPosition"));
    expectContains(source, QStringLiteral("settings.peripheralFlyoutMonitor"));
}

TEST(QmlContractTest, RegistersAndStacksTheChargerFlyout) {
    const QString source = loadSource("Views/App.qml");

    expectContains(source, QStringLiteral("property ChargerFlyout chargerFlyout"));
    expectContains(source, QStringLiteral("settings.chargerFlyoutPosition"));
    expectContains(source, QStringLiteral("settings.chargerFlyoutMonitor"));
}

TEST(QmlContractTest, ChargerFlyoutGatesOnCapabilityAndEventSettings) {
    const QString source = loadSource("Views/ChargerFlyout.qml");

    expectContains(source, QStringLiteral("target: powerStatus"));
    expectContains(source, QStringLiteral("function onChargerChanged(pluggedIn)"));
    expectContains(source, QStringLiteral("capabilities.chargerAvailable"));
    expectContains(source, QStringLiteral("settings.chargerFlyoutEnabled"));
    expectContains(source, QStringLiteral("settings.chargerFlyoutOnPlug"));
    expectContains(source, QStringLiteral("settings.chargerFlyoutOnUnplug"));
    expectContains(source, QStringLiteral("settings.chargerFlyoutDuration"));
}

TEST(QmlContractTest, DashboardHidesTheChargerPageOnSystemsWithNoBattery) {
    const QString source = loadSource("Views/Dashboard.qml");

    expectContains(source, QStringLiteral("available: capabilities.chargerAvailable"));
    expectContains(source, QStringLiteral("settings.chargerFlyoutEnabled = value"));
}

TEST(QmlContractTest, DashboardOffersBrowserArtworkSetup) {
    const QString source = loadSource("Views/Dashboard.qml");
    expectContains(source, QStringLiteral("browserIntegration.canInstall(dash.browserIds[dash.browserIndex])"));
    expectContains(source, QStringLiteral("browserIntegration.install(dash.browserIds[dash.browserIndex])"));
    expectContains(source, QStringLiteral("browserIntegration.manualSetupAvailable(dash.browserIds[dash.browserIndex])"));
    expectContains(source, QStringLiteral("browserIntegration.openExtensionSetup(dash.browserIds[dash.browserIndex])"));
    expectContains(source, QStringLiteral("text: qsTr(\"How to install\")"));
    expectContains(source, QStringLiteral("onClicked: browserGuideDialog.open()"));
    const int flyoutPage = source.indexOf(QStringLiteral("visible: dash.currentIndex === 1"));
    const int taskbarPage = source.indexOf(QStringLiteral("id: taskbarWidgetPage"));
    const int browserSetting =
        source.indexOf(QStringLiteral("label: qsTr(\"Browser artwork\")"), flyoutPage);
    EXPECT_GT(browserSetting, taskbarPage);
    expectContains(source, QStringLiteral("text: qsTr(\"Browser extension guide\")"));
    expectContains(source, QStringLiteral("text: qsTr(\"Chrome, Edge, and Brave (manual setup)"));
    expectContains(source, QStringLiteral("Firefox"));
    const int aboutPage = source.indexOf(QStringLiteral("visible: dash.currentIndex === 6"));
    const int aboutGuideButton = source.indexOf(QStringLiteral("text: qsTr(\"User guide\")"), aboutPage);
    EXPECT_GT(aboutGuideButton, aboutPage);
    expectContains(source, QStringLiteral("id: browserGuideDialog"));
    expectContains(source, QStringLiteral("modal: true"));
    expectContains(source, QStringLiteral("id: userGuideDialog"));
    expectContains(source, QStringLiteral("userGuideContent = userGuideText"));
    expectContains(source, QStringLiteral("Could not load the bundled user guide."));
    EXPECT_EQ(source.count(QStringLiteral("XMLHttpRequest")), 0);
    expectContains(source, QStringLiteral("textFormat: Text.MarkdownText"));
}

TEST(QmlContractTest, OnboardingOffersBrowserExtensionSetup) {
    const QString source = loadSource("Views/OnboardingWindow.qml");
    expectContains(source, QStringLiteral("browserIntegration.canInstall(root.browserIds[root.browserIndex])"));
    expectContains(source, QStringLiteral("browserIntegration.install(root.browserIds[root.browserIndex])"));
    expectContains(source, QStringLiteral("browserIntegration.manualSetupAvailable(root.browserIds[root.browserIndex])"));
    expectContains(source, QStringLiteral("browserIntegration.openExtensionSetup(root.browserIds[root.browserIndex])"));
}

TEST(QmlContractTest, DashboardBannerNamesUnavailableSubsystems) {
    const QString source = loadSource("Views/Dashboard.qml");

    expectContains(source, QStringLiteral("id: statusBanner"));
    expectContains(source, QStringLiteral("visible: capabilities.degraded"));
    expectContains(source, QStringLiteral("capabilities.unavailableNames.join(\", \")"));
    expectContains(source, QStringLiteral("anchors.top: statusBanner.bottom"));
}

TEST(QmlContractTest, ConnectsTheFlyoutToPeripheralAlertsAndEventSettings) {
    const QString source = loadSource("Views/PeripheralFlyout.qml");

    expectContains(source, QStringLiteral("target: peripheralAlerts"));
    expectContains(source, QStringLiteral("function onAlertsRaised()"));
    expectContains(source, QStringLiteral("settings.peripheralFlyoutOnConnect"));
    expectContains(source, QStringLiteral("settings.peripheralFlyoutOnLowBattery"));
    expectContains(source, QStringLiteral("settings.peripheralFlyoutDuration"));
}

TEST(QmlContractTest, WiredAlertsAreGatedByTheirOwnSetting) {
    const QString source = loadSource("Views/PeripheralFlyout.qml");

    expectContains(source, QStringLiteral("connectionKind === \"usb\""));
    expectContains(source, QStringLiteral("settings.peripheralFlyoutOnWired"));
}

TEST(QmlContractTest, HiddenDevicesAreIgnoredOnEverySurface) {
    expectContains(loadSource("Views/PeripheralFlyout.qml"),
                   QStringLiteral("!settings.peripheralSelected(alert.name)"));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("readonly property var shownDevices"));
    expectContains(dashboard, QStringLiteral("excluded.indexOf(device.name) === -1"));
    expectContains(dashboard, QStringLiteral("model: settings.peripheralsWidgetEnabled ? dash.wirelessDevices : []"));
}

TEST(QmlContractTest, WidgetHidesWiredDevicesUntilEnabled) {
    const QString widget = loadSource("Views/PeripheralsWidget.qml");

    expectContains(widget, QStringLiteral("settings.peripheralsWidgetWiredEnabled"));
    expectContains(widget, QStringLiteral("\"label\": qsTr(\"Wired\")"));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("settings.peripheralsWidgetWiredEnabled = value"));
    expectContains(dashboard, QStringLiteral("dash.wiredDevices"));
    expectContains(dashboard, QStringLiteral("settings.setPeripheralSelected(modelData.name, value)"));
}

TEST(QmlContractTest, WidgetMarksUnknownReceiverConnections) {
    const QString widget = loadSource("Views/PeripheralsWidget.qml");
    expectContains(widget, QStringLiteral("modelData.connectionStateKnown === false"));
    expectContains(widget, QStringLiteral("qsTranslate(\"Dashboard\", \"Unknown\")"));
}

TEST(QmlContractTest, CardUsesAlertCategoryAndTransport) {
    const QString source = loadSource("Views/PeripheralCard.qml");

    expectContains(source, QStringLiteral("card.alert.connectionKind"));
    expectContains(source, QStringLiteral("card.alert.category"));
    expectContains(source, QStringLiteral("DeviceIcons.transport"));
}

TEST(QmlContractTest, DashboardHasTheRequestedPagesInOrder) {
    const QString source = loadSource("Views/Dashboard.qml");
    const QStringList pages{
        QStringLiteral("Home"), QStringLiteral("Flyouts"), QStringLiteral("Taskbar Widget"),
        QStringLiteral("App Filtering"), QStringLiteral("Additional Settings"),
        QStringLiteral("Support"), QStringLiteral("About")};

    int previous = -1;
    for(const QString& page : pages) {
        const int current = source.indexOf(QStringLiteral("\"name\": qsTr(\"") + page + QStringLiteral("\")"));
        EXPECT_GT(current, previous) << "Page is absent or out of order: " << page.toStdString();
        previous = current;
    }
    expectContains(source, QStringLiteral("property bool collapsed"));
    EXPECT_FALSE(source.contains(QStringLiteral("\"key\": \"mediaWidget\"")));
    EXPECT_FALSE(source.contains(QStringLiteral("\"key\": \"peripheralWidget\"")));
    for(const char* oldPage : {"media", "peripheralFlyout", "charger", "volume", "lockKeys"})
        EXPECT_FALSE(source.contains(QStringLiteral("\"key\": \"%1\", \"name\":").arg(QLatin1String(oldPage))));
}

TEST(QmlContractTest, FlyoutsPageKeepsSharedControlsAboveIndependentSections) {
    const QString source = loadSource("Views/Dashboard.qml");
    const int page = source.indexOf(QStringLiteral("id: flyoutsPage"));
    const int nextPage = source.indexOf(QStringLiteral("id: taskbarWidgetPage"), page);
    ASSERT_GE(page, 0);
    ASSERT_GT(nextPage, page);
    const QString flyouts = source.mid(page, nextPage - page);
    const int firstSection = flyouts.indexOf(QStringLiteral("SettingSection {"));
    ASSERT_GT(firstSection, 0);
    const QString shared = flyouts.first(firstSection);
    for(const char* setting : {"disableOnFullscreen", "flyoutSwipeDismissEnabled", "flyoutPosition",
                               "flyoutMonitor", "flyoutAnimationSpeed", "flyoutAnimationEasingStyle"})
        expectContains(shared, QStringLiteral("settings.") + QLatin1String(setting));
    EXPECT_EQ(flyouts.count(QStringLiteral("SettingSection {")), 5);
    EXPECT_EQ(flyouts.count(QStringLiteral("value: settings.disableOnFullscreen")), 1);
    const QStringList sections{QStringLiteral("mediaFlyoutSection"), QStringLiteral("volumeFlyoutSection"),
                                QStringLiteral("lockKeysFlyoutSection"), QStringLiteral("peripheralFlyoutSection"),
                                QStringLiteral("chargerFlyoutSection")};
    int previous = firstSection;
    for(qsizetype i = 0; i < sections.size(); ++i) {
        const int start = flyouts.indexOf(QStringLiteral("id: ") + sections[i], previous);
        ASSERT_GE(start, previous);
        const int end = i + 1 < sections.size()
            ? flyouts.indexOf(QStringLiteral("id: ") + sections[i + 1], start) : flyouts.size();
        ASSERT_GT(end, start);
        const QString block = flyouts.mid(start, end - start);
        expectContains(block, QStringLiteral("expanded: false"));
        const QStringList durations{QStringLiteral("flyoutDuration"), QStringLiteral("volumeFlyoutDuration"),
                                     QStringLiteral("lockKeysDuration"), QStringLiteral("peripheralFlyoutDuration"),
                                     QStringLiteral("chargerFlyoutDuration")};
        expectContains(block, QStringLiteral("value: settings.") + durations[i]);
        previous = start;
    }
    for(const char* prefix : {"volumeFlyout", "peripheralFlyout", "chargerFlyout"}) {
        expectContains(flyouts, QStringLiteral("onActivated: settings.%1Position = index").arg(QLatin1String(prefix)));
        expectContains(flyouts, QStringLiteral("onActivated: settings.%1Monitor = index").arg(QLatin1String(prefix)));
    }
}

TEST(QmlContractTest, FlyoutNavigationExpandsItsSectionAndBoundsTheScrollPosition) {
    const QString source = loadSource("Views/Dashboard.qml");
    const int start = source.indexOf(QStringLiteral("function openSettings(page, section)"));
    const int end = source.indexOf(QStringLiteral("function showUserGuide()"), start);
    ASSERT_GE(start, 0);
    ASSERT_GT(end, start);
    QJSEngine engine;
    const QJSValue setup = engine.evaluate(QStringLiteral(R"(
        var currentIndex = 0;
        var Qt = { callLater: function(callback) { callback(); } };
        var flyoutsPage = { forceLayout: function() {} };
        var pageContent = { forceLayout: function() {} };
        var pageScroll = { availableHeight: 200, contentItem: { contentY: 0, contentHeight: 1200 } };
        function sectionAt(y) {
            return { expanded: false, mapToItem: function() { return { y: y }; } };
        }
        var mediaFlyoutSection = sectionAt(100);
        var volumeFlyoutSection = sectionAt(400);
        var lockKeysFlyoutSection = sectionAt(600);
        var peripheralFlyoutSection = sectionAt(800);
        var chargerFlyoutSection = sectionAt(1500);
    )") + source.mid(start, end - start));
    ASSERT_FALSE(setup.isError()) << setup.toString().toStdString();
    const QStringList keys{QStringLiteral("media"), QStringLiteral("volume"), QStringLiteral("lockKeys"),
                            QStringLiteral("peripheral"), QStringLiteral("charger")};
    const QStringList ids{QStringLiteral("mediaFlyoutSection"), QStringLiteral("volumeFlyoutSection"),
                           QStringLiteral("lockKeysFlyoutSection"), QStringLiteral("peripheralFlyoutSection"),
                           QStringLiteral("chargerFlyoutSection")};
    const QList<int> positions{100, 400, 600, 800, 1000};
    for(qsizetype i = 0; i < keys.size(); ++i) {
        const QJSValue result = engine.evaluate(QStringLiteral("openSettings(1, \"%1\")").arg(keys[i]));
        ASSERT_FALSE(result.isError()) << result.toString().toStdString();
        EXPECT_EQ(engine.globalObject().property(QStringLiteral("currentIndex")).toInt(), 1);
        EXPECT_TRUE(engine.globalObject().property(ids[i]).property(QStringLiteral("expanded")).toBool());
        EXPECT_EQ(engine.evaluate(QStringLiteral("pageScroll.contentItem.contentY")).toInt(), positions[i]);
    }
    EXPECT_FALSE(engine.evaluate(QStringLiteral("openSettings(1)")).isError());
    EXPECT_EQ(engine.evaluate(QStringLiteral("pageScroll.contentItem.contentY")).toInt(), 0);
    EXPECT_EQ(source.count(QStringLiteral("dash.openSettings(modelData.page, modelData.section)")), 3);
    expectContains(source, QStringLiteral("\"label\": qsTr(\"Volume flyout\"), \"page\": 1, \"section\": \"volume\""));
    expectContains(source, QStringLiteral("\"key\": \"charger\", \"page\": 1, \"section\": \"charger\""));
}

TEST(QmlContractTest, TaskbarWidgetPageKeepsSharedSettingsAboveCollapsibleSections) {
    const QString source = loadSource("Views/Dashboard.qml");
    const int page = source.indexOf(QStringLiteral("id: taskbarWidgetPage"));
    const int widgetSide = source.indexOf(QStringLiteral("label: qsTr(\"Widget side\")"), page);
    const int mediaSection = source.indexOf(QStringLiteral("text: qsTr(\"Media Widget\")"), page);
    const int discordSection = source.indexOf(QStringLiteral("text: qsTr(\"Discord Widget\")"), page);
    const int peripheralSection = source.indexOf(QStringLiteral("text: qsTr(\"Peripheral Widget\")"), page);
    ASSERT_GE(page, 0);
    ASSERT_GE(widgetSide, 0);
    ASSERT_GE(mediaSection, 0);
    ASSERT_GE(discordSection, 0);
    ASSERT_GE(peripheralSection, 0);
    EXPECT_LT(widgetSide, mediaSection);
    EXPECT_LT(mediaSection, discordSection);
    EXPECT_LT(discordSection, peripheralSection);
    EXPECT_LT(mediaSection, peripheralSection);
    const QString section = loadSource("Views/SettingSection.qml");
    const int nextPage = source.indexOf(QStringLiteral("visible: dash.currentIndex === 3"), page);
    ASSERT_GT(nextPage, page);
    EXPECT_EQ(source.mid(page, nextPage - page).count(QStringLiteral("SettingSection {")), 3);
    expectContains(section, QStringLiteral("default property alias contentData: body.data"));
    expectContains(section, QStringLiteral("visible: section.expanded"));
    EXPECT_EQ(source.count(QStringLiteral("visible: taskbarWidgetPage.verticalTaskbar")), 1);
}

TEST(QmlContractTest, DashboardResetsScrollPositionWhenPageChanges) {
    const QString source = loadSource("Views/Dashboard.qml");

    expectContains(source, QStringLiteral("id: pageScroll"));
    expectContains(source, QStringLiteral("pageScroll.contentItem.contentY = 0"));
}

TEST(QmlContractTest, AboutPageUsesTheGitHubBrandMark) {
    const QString source = loadSource("Views/Dashboard.qml");

    expectContains(source, QStringLiteral("qrc:/qt/qml/MediaFlyouts/Views/assets/github-mark-light.svg"));
    expectContains(source, QStringLiteral("qrc:/qt/qml/MediaFlyouts/Views/assets/github-mark-dark.svg"));
    expectContains(source, QStringLiteral("https://github.com/lalitmeena04/MediaFlyouts-Releases"));
    EXPECT_FALSE(source.contains(QStringLiteral("glyph: Fluent.link")));
}

TEST(QmlContractTest, AppLogoRendersTheBundledIconBitmap) {
    const QString logo = loadSource("Views/AppLogo.qml");
    expectContains(logo, QStringLiteral(
        "source: entitlement.licensed ? (proLogos[settings.proIconStyle] || proLogos[0]) : \"qrc:/icons/icon-256.png\""));
    // The QML list and mf::kProIconStyles must agree, index for index.
    QStringList expected;
    for(const mf::ProIconStyle& style : mf::kProIconStyles)
        expected << QLatin1Char('"') + style.logo + QLatin1Char('"');
    expectContains(logo, QStringLiteral("readonly property var proLogos: [") + expected.join(QStringLiteral(", "))
                             + QLatin1Char(']'));
    expectContains(logo, QStringLiteral("mipmap: true"));
    expectContains(logo, QStringLiteral("property int size"));
}

TEST(QmlContractTest, EveryWindowHeaderShowsTheAppLogo) {
    // The music-note glyph stays for album-art placeholders only.
    const QRegularExpression accentGlyph(
        QStringLiteral("glyph: Fluent\\.musicNote\\s*\\n\\s*size: \\d+\\s*\\n\\s*color: theme\\.accent"));
    for(const char* path : {"Views/Dashboard.qml", "Views/OnboardingWindow.qml", "Views/UpdateDialog.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("AppLogo {"));
        EXPECT_FALSE(source.contains(accentGlyph)) << path << " still uses the note glyph as the app mark";
    }
}

TEST(QmlContractTest, AboutPageOffersTheDownloadWhenAnUpdateExists) {
    const QString source = loadSource("Views/Dashboard.qml");

    expectContains(source, QStringLiteral("visible: updateChecker.updateAvailable"));
    expectContains(source, QStringLiteral("updateChecker.notifyUpdate()"));
    expectContains(source, QStringLiteral("liveSettings.skippedUpdateVersion = \"\""));
    EXPECT_FALSE(source.contains(QStringLiteral("openReleasePage")));
}

TEST(QmlContractTest, UpdateDialogSkipsOrDownloadsThenInstalls) {
    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("property UpdateDialog updateDialog"));
    expectContains(app, QStringLiteral("function onUpdateFound(version)"));
    expectContains(app, QStringLiteral("version !== settings.skippedUpdateVersion"));

    const QString dialog = loadSource("Views/UpdateDialog.qml");
    expectContains(dialog, QStringLiteral("settings.skippedUpdateVersion = updateChecker.latestVersion"));
    expectContains(dialog, QStringLiteral("anchors.top: intro.bottom"));
    expectContains(dialog, QStringLiteral("id: releaseNotesCard"));
    expectContains(dialog, QStringLiteral("anchors.bottom: status.top"));
    expectContains(dialog, QStringLiteral("color: theme.card"));
    expectContains(dialog, QStringLiteral("text: updateChecker.releaseNotes"));
    expectContains(dialog, QStringLiteral("textFormat: Text.MarkdownText"));
    expectContains(dialog, QStringLiteral("updateChecker.download()"));
    expectContains(dialog, QStringLiteral("updateChecker.install()"));
    expectContains(dialog, QStringLiteral("updateChecker.cancelDownload()"));
    expectContains(dialog, QStringLiteral("updateChecker.downloadProgress"));
    expectContains(dialog, QStringLiteral("updateChecker.openReleasePage()"));
    expectContains(dialog, QStringLiteral("updateChecker.installKind === \"store\""));
    expectContains(dialog, QStringLiteral("updateChecker.installKind === \"portable\""));
    expectContains(dialog, QStringLiteral("updateChecker.openStorePage()"));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("updateChecker.installKindLabel"));
}

TEST(QmlContractTest, OnboardingOffersPeripheralChargerAndUpdateOptions) {
    const QString source = loadSource("Views/OnboardingWindow.qml");

    expectContains(source, QStringLiteral("readonly property int stepCount: 5"));
    expectContains(source, QStringLiteral("visible: root.step === 4"));
    expectContains(source, QStringLiteral("settings.peripheralFlyoutEnabled = value"));
    expectContains(source, QStringLiteral("settings.peripheralsWidgetEnabled = value"));
    expectContains(source, QStringLiteral("settings.chargerFlyoutEnabled = value"));
    expectContains(source, QStringLiteral("available: capabilities.chargerAvailable"));
    expectContains(source, QStringLiteral("settings.autoCheckUpdates = value"));
}

TEST(QmlContractTest, AboutPageOffersErrorReportsAndTrayOpensIt) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("errorReporter.createReport()"));
    expectContains(dashboard, QStringLiteral("errorReporter.revealReport()"));
    expectContains(dashboard, QStringLiteral("errorReporter.openIssuePage()"));
    expectContains(dashboard, QStringLiteral("The issue page opens with a blank template."));
    expectContains(dashboard, QStringLiteral("Nothing is sent until you post the issue."));
    expectContains(dashboard, QStringLiteral("function showPage(key)"));

    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("function onReportBugRequested()"));
    expectContains(app, QStringLiteral("dashboard.showPage(\"about\")"));
}

TEST(QmlContractTest, PagesAreLookedUpByStableKeyNotTranslatedName) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("if(pages[i].key === key)"));
    expectContains(dashboard, QStringLiteral("\"key\": \"about\""));
    expectContains(dashboard, QStringLiteral("\"key\": \"home\""));
    // Page names are translated, so they are not stable identifiers.
    expectContains(dashboard, QStringLiteral("\"name\": qsTr(\"About\")"));
}

TEST(QmlContractTest, LanguagePickerBindsToTranslatorAndSettings) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("id: languageCombo"));
    expectContains(dashboard, QStringLiteral("i18n.languages.map(function(entry) { return entry.code })"));
    expectContains(dashboard, QStringLiteral("entry.code === \"\" ? qsTr(\"System default\") : entry.name"));
    expectContains(dashboard, QStringLiteral("languageCodes.indexOf(settings.language)"));
    expectContains(dashboard, QStringLiteral("onActivated: settings.language = languageCodes[index]"));

    const QString onboarding = loadSource("Views/OnboardingWindow.qml");
    expectContains(onboarding, QStringLiteral("text: qsTr(\"Choose a language and theme\")"));
    expectContains(onboarding, QStringLiteral("entry.code === \"\" ? qsTr(\"System default\") : entry.name"));
    expectContains(onboarding, QStringLiteral("onActivated: settings.language = languageCodes[index]"));
    // The picker sits on the first real step, before the overlay choices.
    EXPECT_LT(onboarding.indexOf(QStringLiteral("settings.language = languageCodes[index]")),
              onboarding.indexOf(QStringLiteral("visible: root.step === 2")));
}

TEST(QmlContractTest, TranslatedTextIsComposedWithArgNotConcatenation) {
    // "qsTr("Version ") + x" cannot be reordered by a translator. Use qsTr("Version %1").arg(x).
    static const QRegularExpression concat(
        QStringLiteral("qsTr\\(\"(?:[^\"\\\\]|\\\\.)*\"\\)\\s*\\+|\\+\\s*qsTr\\("));
    const QDir views(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views"));
    for(const QString& file : views.entryList({QStringLiteral("*.qml")}, QDir::Files)) {
        const QString source = loadSource(QByteArray("Views/" + file.toUtf8()).constData());
        const QRegularExpressionMatch m = concat.match(source);
        EXPECT_FALSE(m.hasMatch()) << file.toStdString() << ": " << m.captured(0).toStdString();
    }
}

TEST(QmlContractTest, UserFacingTextIsWrappedInQsTr) {
    // Plain string literals on text properties bypass the translator. Only the brand name may stay raw.
    static const QRegularExpression rawText(QStringLiteral("^/s*(text|label|title|description|placeholderText|tooltip|"
                                                           "unavailableNote|valueText)/s*:/s*\"([^\"]*)\""),
                                            QRegularExpression::MultilineOption);
    const QDir views(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views"));
    const QStringList files = views.entryList({QStringLiteral("*.qml")}, QDir::Files);
    ASSERT_FALSE(files.isEmpty());
    for(const QString& file : files) {
        const QString source = loadSource(QByteArray("Views/" + file.toUtf8()).constData());
        auto it = rawText.globalMatch(source);
        while(it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const QString literal = m.captured(2);
            const bool hasLetters = literal.contains(QRegularExpression(QStringLiteral("[A-Za-z]")));
            EXPECT_TRUE(!hasLetters || literal == QStringLiteral("MediaFlyouts"))
                << file.toStdString() << ": untranslated literal " << m.captured(0).trimmed().toStdString();
        }
    }
}

TEST(QmlContractTest, AboutPageAndTrayCanRestartTheAppWithAReport) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("restarter.restart()"));
    expectContains(dashboard, QStringLiteral("Save report and restart"));
    expectContains(dashboard, QStringLiteral("text: restarter.status"));
    expectContains(dashboard, QStringLiteral("dash.requestShutdown(\"restart\")"));

    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("function onRestartRequested()"));
    expectContains(app, QStringLiteral("dashboard.requestShutdown(\"restart\")"));
    const QString restarter = loadSource("Controllers/AppRestarter.cpp");
    EXPECT_LT(restarter.indexOf(QStringLiteral("m_reporter->createReport()")),
              restarter.indexOf(QStringLiteral("QProcess::startDetached")));
}

TEST(QmlContractTest, DeviceIconsUseFluentWithFontAwesomeFallbackForMouse) {
    const QString source = loadSource("Views/DeviceIcons.qml");

    expectContains(source, QStringLiteral("import MediaFlyouts"));
    expectContains(source, QStringLiteral("Fluent.keyboard"));
    expectContains(source, QStringLiteral("Fluent.gamepad"));
    expectContains(source, QStringLiteral("Fluent.headset"));
    expectContains(source, QStringLiteral("Fluent.headphones"));

    expectContains(source, QStringLiteral("FontAwesome6-Solid.ttf"));
    expectContains(source, QStringLiteral("\"fa\": true"));
    expectContains(source, QStringLiteral("\\uF8CC")); // Font Awesome computer-mouse
    expectContains(source, QStringLiteral("function family("));
}

TEST(QmlContractTest, FluentDefinesPeripheralGlyphs) {
    const QString source = loadSource("Views/Fluent.qml");

    expectContains(source, QStringLiteral("headphones: \"\\uF476\""));
    expectContains(source, QStringLiteral("headset: \"\\uF478\""));
    expectContains(source, QStringLiteral("gamepad: \"\\uEEB9\""));
    expectContains(source, QStringLiteral("bluetooth: \"\\uE15E\""));
    expectContains(source, QStringLiteral("usbStick: \"\\uF857\""));
    expectContains(source, QStringLiteral("camera: \"\\uF255\""));
}

TEST(QmlContractTest, FluentDefinesNoUnusedGlyphs) {
    const QString fluent = loadSource("Views/Fluent.qml");

    QString usage;
    const QDir views(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR) + QStringLiteral("/Views"));
    for(const QString& file : views.entryList({QStringLiteral("*.qml")}, QDir::Files)) {
        if(file != QStringLiteral("Fluent.qml"))
            usage += loadSource(QStringLiteral("Views/%1").arg(file).toLatin1().constData());
    }
    EXPECT_FALSE(usage.isEmpty());

    const QRegularExpression glyph(QStringLiteral("readonly property string (\\w+): \"\\\\u"));
    auto it = glyph.globalMatch(fluent);
    int glyphs = 0;
    while(it.hasNext()) {
        const QString name = it.next().captured(1);
        ++glyphs;
        EXPECT_TRUE(usage.contains(QStringLiteral("Fluent.") + name)) << "Unused Fluent glyph: " << name.toStdString();
    }
    EXPECT_GT(glyphs, 0);
}

TEST(QmlContractTest, CamerasUseTheCameraGlyph) {
    const QString source = loadSource("Views/DeviceIcons.qml");

    expectContains(source, QStringLiteral("cat === \"camera\""));
    expectContains(source, QStringLiteral("Fluent.camera"));
}

TEST(QmlContractTest, WiredDevicesShowNoBatteryInfo) {
    const QString icons = loadSource("Views/DeviceIcons.qml");
    expectContains(icons, QStringLiteral("function hasBattery(connectionKind, percent)"));
    expectContains(icons, QStringLiteral("connectionKind !== \"usb\" || percent >= 0"));

    const QString bring = loadSource("Views/BatteryRing.qml");
    expectContains(bring, QStringLiteral("property bool showGauge"));
    expectContains(bring, QStringLiteral("property color outlineColor"));
    expectContains(bring, QStringLiteral("if(!ring.showGauge)"));

    const QString widget = loadSource("Views/PeripheralsWidget.qml");
    expectContains(widget,
                   QStringLiteral("showGauge: DeviceIcons.hasBattery(modelData.connectionKind, modelData.percent)"));
    expectContains(widget,
                   QStringLiteral("if(DeviceIcons.hasBattery(modelData.connectionKind, modelData.percent))"));

    expectContains(loadSource("Views/PeripheralCard.qml"),
                   QStringLiteral("showGauge: DeviceIcons.hasBattery(card.alert.connectionKind, card.alert.percent)"));
    expectContains(loadSource("Views/Dashboard.qml"),
                   QStringLiteral("DeviceIcons.hasBattery(modelData.connectionKind, modelData.percent)"));
}

TEST(QmlContractTest, BatteryRingShowsChargingSweepAndBadge) {
    const QString ring = loadSource("Views/BatteryRing.qml");
    expectContains(ring, QStringLiteral("property bool charging: false"));
    expectContains(ring, QStringLiteral("property color badgeBackground"));
    expectContains(ring, QStringLiteral("readonly property bool chargingShown: charging && showGauge"));
    expectContains(ring, QStringLiteral("NumberAnimation on sweep"));
    expectContains(ring, QStringLiteral("running: ring.chargingShown && ring.visible"));
    expectContains(ring, QStringLiteral("loops: Animation.Infinite"));
    expectContains(ring, QStringLiteral("id: chargeBadge"));
    expectContains(ring, QStringLiteral("visible: ring.chargingShown"));
    expectContains(ring, QStringLiteral("anchors.verticalCenter: parent.bottom"));
    expectContains(ring, QStringLiteral("text: Fluent.flash"));

    expectContains(loadSource("Views/PeripheralsWidget.qml"), QStringLiteral("charging: modelData.charging"));
    expectContains(loadSource("Views/Dashboard.qml"), QStringLiteral("charging: modelData.charging"));
    const QString card = loadSource("Views/PeripheralCard.qml");
    expectContains(card, QStringLiteral("charging: card.alert.charging === true"));
    expectContains(card, QStringLiteral("badgeBackground: theme.flyout"));
}

TEST(QmlContractTest, WiredWidgetToggleIsSeparatedFromWirelessDevices) {
    const QString source = loadSource("Views/Dashboard.qml");
    const int separator = source.indexOf(QStringLiteral("color: theme.border"),
                                         source.indexOf(QStringLiteral("dash.wirelessDevices")));
    const int wiredToggle = source.indexOf(QStringLiteral("settings.peripheralsWidgetWiredEnabled = value"));

    EXPECT_GT(separator, 0);
    EXPECT_GT(wiredToggle, separator) << "Wired toggle must sit below the separator.";
}

TEST(QmlContractTest, PeripheralRowRenamesWithoutLosingTheDetectedName) {
    const QString row = loadSource("Views/PeripheralRow.qml");

    expectContains(row, QStringLiteral("required property string deviceName"));
    expectContains(row, QStringLiteral("settings.peripheralNames[row.deviceName] || row.deviceName"));
    expectContains(row, QStringLiteral("settings.setPeripheralDisplayName(row.deviceName, text)"));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("delegate: PeripheralRow"));
    expectContains(dashboard, QStringLiteral("settings.setPeripheralSelected(modelData.name, value)"));
}

TEST(QmlContractTest, RenamedDevicesShowTheirNewNameEverywhere) {
    expectContains(loadSource("Views/PeripheralsWidget.qml"),
                   QStringLiteral("settings.peripheralNames[modelData.name] || modelData.name"));
    expectContains(loadSource("Views/PeripheralCard.qml"),
                   QStringLiteral("settings.peripheralNames[card.alert.name] || card.alert.name"));
}

TEST(QmlContractTest, IconRenderSitesSelectTheResolvedFontFamily) {
    for(const char* path : {"Views/PeripheralsWidget.qml", "Views/PeripheralCard.qml", "Views/Dashboard.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("font.family: DeviceIcons.family("));
    }
}

TEST(QmlContractTest, GroupsPeripheralWidgetsByConnectionKind) {
    for(const char* path : {"Views/PeripheralsWidget.qml", "Views/Dashboard.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("2.4 GHz"));
        expectContains(source, QStringLiteral("Bluetooth"));
        expectContains(source, QStringLiteral("connectionKind === \"wireless\""));
        expectContains(source, QStringLiteral("connectionKind === \"bluetooth\""));
        expectContains(source, QStringLiteral("\"label\": qsTr(\"Wired\")"));
    }

    const QString widget = loadSource("Views/PeripheralsWidget.qml");
    expectContains(widget, QStringLiteral("Fluent.bluetooth"));
    expectContains(widget, QStringLiteral("Fluent.usbStick"));
}

TEST(QmlContractTest, WidgetsHideForEveryFullscreenApp) {
    const QString base = loadSource("Views/DockableWidget.qml");
    expectContains(base, QStringLiteral("fullscreen.isFullscreen(base.dockMonitor)"));
    EXPECT_FALSE(base.contains(QStringLiteral("fullscreen.shouldBlock(")));
    for(const char* path : {"Views/TaskbarWidget.qml", "Views/PeripheralsWidget.qml"}) {
        const QString source = loadSource(path);
        EXPECT_FALSE(source.contains(QStringLiteral("fullscreen.shouldBlock(")));
    }
}

TEST(QmlContractTest, FlyoutsGateOnPlatformCapabilities) {
    const struct {
        const char* path;
        const char* token;
    } cases[] = {
        {"Views/VolumeFlyout.qml", "capabilities.audioAvailable"},
        {"Views/MediaFlyout.qml", "capabilities.mediaSessionAvailable"},
        {"Views/LockKeysFlyout.qml", "capabilities.lockKeysAvailable"},
    };
    for(const auto& c : cases) {
        const QString source = loadSource(c.path);
        expectContains(source, QString::fromLatin1(c.token));
    }
}

TEST(QmlContractTest, FlyoutBasePinsWindowTopmostWhenPresented) {
    const QString source = loadSource("Views/FlyoutBase.qml");

    expectContains(source, QStringLiteral("function present(reason)"));
    expectContains(source, QStringLiteral("base.visible = true"));
    expectContains(source, QStringLiteral("windowEffects.pinTopmost(base)"));
    expectContains(source, QStringLiteral("taskbar.pinTopmost(base)"));
}

TEST(QmlContractTest, SettingRowSupportsUnavailableState) {
    const QString source = loadSource("Views/SettingRow.qml");
    expectContains(source, QStringLiteral("property bool available"));
    expectContains(source, QStringLiteral("property string unavailableNote"));
}

TEST(QmlContractTest, FlyoutBaseOwnsSharedWindowChromeAndTiming) {
    const QString base = loadSource("Views/FlyoutBase.qml");
    expectContains(base, QStringLiteral("flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool"));
    expectContains(base, QStringLiteral("function present(reason)"));
    expectContains(base, QStringLiteral("function hideFlyout(reason)"));
    expectContains(base, QStringLiteral("function stopAutoHide(reason)"));
    expectContains(base, QStringLiteral("function restartAutoHide(reason)"));
    expectContains(base, QStringLiteral("property int hideInterval"));
}

TEST(QmlContractTest, FlyoutsDeriveFromFlyoutBaseWithoutDuplicatingChrome) {
    for(const char* path : {"Views/MediaFlyout.qml", "Views/VolumeFlyout.qml", "Views/LockKeysFlyout.qml",
                            "Views/PeripheralFlyout.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("FlyoutBase {"));
        EXPECT_FALSE(source.contains(QStringLiteral("flags: Qt.FramelessWindowHint")))
            << "Duplicated window chrome still present in " << path;
        EXPECT_FALSE(source.contains(QStringLiteral("id: hideTimer")))
            << "Duplicated hide timer still present in " << path;
    }
}

TEST(QmlContractTest, DockableWidgetOwnsSharedDockingAndBlocking) {
    const QString base = loadSource("Views/DockableWidget.qml");
    expectContains(base, QStringLiteral("flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus"));
    expectContains(base, QStringLiteral("property bool blocked"));
    expectContains(base, QStringLiteral("property bool pollActive"));
    expectContains(base, QStringLiteral("function updatePosition()"));
    expectContains(base, QStringLiteral("fullscreen.isFullscreen(base.dockMonitor)"));
    // A left or right taskbar cannot hold the horizontal strip; the poll hides it.
    expectContains(base, QStringLiteral("|| !taskbar.widgetFits(base.dockMonitor)"));
}

TEST(QmlContractTest, DashboardExplainsAVerticalTaskbarOnTheTaskbarWidgetPage) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("property bool verticalTaskbar: false"));
    expectContains(dashboard, QStringLiteral("taskbarWidgetPage.verticalTaskbar = !taskbar.widgetFits(settings.taskbarWidgetMonitor)"));
    EXPECT_EQ(dashboard.count(QStringLiteral("visible: taskbarWidgetPage.verticalTaskbar")), 1);
}

TEST(QmlContractTest, WindowsRelayoutWhenTheMonitorLayoutChanges) {
    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("target: monitors"));
    expectContains(app, QStringLiteral("monitorConnection"));
    EXPECT_TRUE(app.indexOf(QStringLiteral("app.restack()"), app.indexOf(QStringLiteral("target: monitors"))) > 0)
        << "App.qml must restack flyouts on monitors.changed";

    const QString widget = loadSource("Views/DockableWidget.qml");
    expectContains(widget, QStringLiteral("target: monitors"));
    EXPECT_TRUE(widget.indexOf(QStringLiteral("base.updatePosition()"),
                               widget.indexOf(QStringLiteral("target: monitors"))) > 0)
        << "DockableWidget.qml must re-dock on monitors.changed";
}

TEST(QmlContractTest, TaskbarWidgetsDeriveFromDockableWidgetWithoutDuplicatingChrome) {
    for(const char* path : {"Views/TaskbarWidget.qml", "Views/PeripheralsWidget.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("DockableWidget {"));
        expectContains(source, QStringLiteral("pollActive:"));
        EXPECT_FALSE(source.contains(QStringLiteral("property bool blocked")))
            << "Duplicated block state still present in " << path;
        EXPECT_FALSE(source.contains(QStringLiteral("interval: 500")))
            << "Duplicated fullscreen poll timer still present in " << path;
    }
}

TEST(QmlContractTest, QmlReadsMonitorFactsFromTheSharedMap) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("model: monitors.names"));
    EXPECT_FALSE(dashboard.contains(QStringLiteral("monitorNames()")));

    for(const char* path : {"Views/App.qml", "Views/WidgetTooltip.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("monitors.geometry("));
    }
    for(const char* path : {"Views/App.qml", "Views/WidgetTooltip.qml", "Views/PeripheralsWidget.qml"}) {
        const QString source = loadSource(path);
        EXPECT_FALSE(source.contains(QStringLiteral("taskbar.monitorGeometry(")))
            << "Old per-controller monitor lookup still present in " << path;
    }
}

TEST(QmlContractTest, TaskbarWidgetGatesAudioCaptureOnVisibility) {
    const QString source = loadSource("Views/TaskbarWidget.qml");
    expectContains(source, QStringLiteral("visualizerLive: root.visible && pro.visualizerEnabled"));
    expectContains(source, QStringLiteral("audioCapture.start()"));
    expectContains(source, QStringLiteral("audioCapture.stop()"));
}

TEST(QmlContractTest, TaskbarVisualizerRepaintsOnlyWhenNeeded) {
    const QString source = loadSource("Views/TaskbarVisualizer.qml");
    expectContains(source, QStringLiteral(
        "running: viz.visible && viz.style !== 0 && (audioCapture.active || viz.particleCount > 0 || viz.bandsDirty)"));
    expectContains(source, QStringLiteral("function onBandsChanged() { viz.bandsDirty = true }"));
    expectContains(source, QStringLiteral("} else if(!viz.bandsDirty) {"));
    expectContains(source, QStringLiteral("viz.bandsDirty = false"));
    expectContains(source, QStringLiteral("viz.particleCount = arr.length"));
}

TEST(QmlContractTest, DashboardSearchUsesNormalisedIndex) {
    const QString source = loadSource("Views/Dashboard.qml");
    expectContains(source, QStringLiteral("readonly property var searchIndexNorm"));
    expectContains(source, QStringLiteral("return searchIndexNorm.filter(function(e) { return e.lower.indexOf(q) >= 0 })"));
    EXPECT_FALSE(source.contains(QStringLiteral("e.label.toLowerCase().indexOf")))
        << "Search must not lowercase every label per keystroke.";
}

TEST(QmlContractTest, TaskbarWidgetOffersPauseAllWithOptionalPlayAll) {
    const QString widget = loadSource("Views/TaskbarWidget.qml");
    expectContains(widget, QStringLiteral("pauseAllVisible: pro.taskbarWidgetPauseAllEnabled"));
    expectContains(widget, QStringLiteral("showPlayAll: pro.taskbarWidgetPlayAllEnabled && nowPlaying.canResumeAll"));
    expectContains(widget, QStringLiteral("glyph: root.showPlayAll ? Fluent.playCircle : Fluent.pauseCircle"));
    expectContains(widget, QStringLiteral("onClicked: root.showPlayAll ? nowPlaying.playAll() : nowPlaying.pauseAll()"));
    EXPECT_EQ(widget.count(QStringLiteral("nowPlaying.pauseAll()")), 1);
    expectContains(widget, QStringLiteral("id: pauseAllButton"));
    expectContains(widget, QStringLiteral("anchors.right: parent.right"));
    expectContains(widget, QStringLiteral("anchors.rightMargin: 3 + (root.pauseAllVisible && nowPlaying.hasMedia ? root.pauseAllSlot : 0)"));
    expectContains(widget, QStringLiteral("(root.compact ? 184 : (root.large ? 260 : 220))"));
    expectContains(widget, QStringLiteral("+ (root.pauseAllVisible && nowPlaying.hasMedia ? root.pauseAllSlot : 0)"));
    expectContains(widget, QStringLiteral("pauseAllButtonShown: root.pauseAllVisible"));
    expectContains(widget, QStringLiteral("&& nowPlaying.hasMedia && (pro.taskbarWidgetPlayAllEnabled || !nowPlaying.canResumeAll)"));
    expectContains(widget, QStringLiteral("&& (pro.taskbarWidgetPlayAllEnabled || !nowPlaying.canResumeAll)"));
    expectContains(widget, QStringLiteral("opacity: root.pauseAllButtonShown ? 1 : 0"));
    expectContains(widget, QStringLiteral("enabled: root.pauseAllButtonShown"));
    EXPECT_FALSE(widget.contains(QStringLiteral("root.pauseAllButtonShown ? root.pauseAllSlot")))
        << "Slot must not collapse when the button hides.";

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("settings.taskbarWidgetPauseAllEnabled = value"));
    expectContains(dashboard, QStringLiteral("visible: settings.taskbarWidgetPauseAllEnabled"));
    expectContains(dashboard, QStringLiteral("settings.taskbarWidgetPlayAllEnabled = value"));
}

TEST(QmlContractTest, WidgetStackPagesMediaDiscordAndPeripheralSections) {
    const QString stack = loadSource("Views/WidgetStack.qml");
    expectContains(stack, QStringLiteral("enabled: pro.taskbarWidgetLayout === 1"));
    expectContains(stack, QStringLiteral("list.push(stack.mediaPage)"));
    expectContains(stack, QStringLiteral("list.push(stack.discordPage)"));
    expectContains(stack, QStringLiteral("list.push(sections[i].label)"));
    expectContains(stack, QStringLiteral("function cycle(step)"));
    EXPECT_LT(stack.indexOf(QStringLiteral("list.push(stack.mediaPage)")),
              stack.indexOf(QStringLiteral("list.push(stack.discordPage)")));
    EXPECT_LT(stack.indexOf(QStringLiteral("list.push(stack.discordPage)")),
              stack.indexOf(QStringLiteral("list.push(sections[i].label)")));

    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("property WidgetStack widgetStack"));
    EXPECT_EQ(app.count(QStringLiteral("stack: widgetStack")), 3);
    expectContains(app, QStringLiteral("discordWidget: app.discordWidget"));

    const QString media = loadSource("Views/TaskbarWidget.qml");
    expectContains(media, QStringLiteral("visible: root.eligible && root.pageShown"));
    expectContains(media, QStringLiteral("root.stack.cycle(wheel.angleDelta.y > 0 ? -1 : 1)"));

    const QString peripherals = loadSource("Views/PeripheralsWidget.qml");
    expectContains(peripherals, QStringLiteral("visible: root.eligible && root.pageShown"));
    expectContains(peripherals, QStringLiteral("pageActive: !root.stacked || root.stack.showsPeripherals"));
    expectContains(peripherals, QStringLiteral("return deviceSections.filter(function(section) { return section.label === root.displayedSection })"));
    expectContains(peripherals, QStringLiteral("model: root.shownSections"));
    expectContains(peripherals, QStringLiteral("root.stack.cycle(event.angleDelta.y > 0 ? -1 : 1)"));
    expectContains(peripherals, QStringLiteral("precedingWidget: !root.stacked && root.mediaWidget && root.mediaWidget.visible"));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("model: [qsTr(\"Side by side\"), qsTr(\"Stack\")]"));
    expectContains(dashboard, QStringLiteral("onActivated: settings.taskbarWidgetLayout = index"));
    expectContains(dashboard, QStringLiteral("model: [qsTr(\"One row\"), qsTr(\"Separate pages\")]"));
    expectContains(dashboard, QStringLiteral("onActivated: settings.peripheralsWidgetSeparatePages = index === 1"));
    expectContains(stack, QStringLiteral("pro.peripheralsWidgetSeparatePages"));
}

TEST(QmlContractTest, PeripheralStackCanGroupConnectionTypesWithoutClippingOrChangingSideBySide) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setOnboardingCompleted(true);
    settings.setReduceMotion(true);
    settings.setPeripheralsWidgetEnabled(true);
    settings.setPeripheralsWidgetWiredEnabled(true);
    settings.setTaskbarWidgetLayout(1);
    settings.setTaskbarWidgetAdaptiveColors(false);
    ProGate pro(&settings, nullptr);
    ThemeController theme(&settings);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    QQmlComponent platform(&engine);
    platform.setData(R"(import QtQuick
        QtObject {
            property var devices: []
            property var visibleDevices: devices
            signal changed()
            function widgetPosition(monitor, side, offset, width, height) { return Qt.point(offset, 100) }
            function geometry(monitor) { return Qt.rect(0, 0, 1920, 1080) }
            function pinAboveTaskbar(widget) {}
            function debug(text) {}
            function event(category, text) {}
            function isLocked() { return false }
            function isFullscreen(monitor) { return false }
            function widgetFits(monitor) { return true }
        })", QUrl());
    std::unique_ptr<QObject> mock(platform.create());
    ASSERT_TRUE(mock) << platform.errorString().toStdString();
    for(const char* name : {"batteryStatus", "peripheralAlerts", "taskbar", "log", "fullscreen", "monitors", "taskbarBackdrop"})
        engine.rootContext()->setContextProperty(QString::fromLatin1(name), mock.get());
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    engine.rootContext()->setContextProperty(QStringLiteral("pro"), &pro);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    const auto device = [](const QString& name, const QString& kind) {
        return QVariantMap{{"name", name}, {"connectionKind", kind}, {"percent", 80},
                           {"charging", false}, {"category", "mouse"}, {"components", QVariantList{}}};
    };
    mock->setProperty("devices", QVariantList{device("Mouse", "wireless"), device("Keyboard", "wireless"),
                                             device("Headset", "bluetooth"), device("Controller", "usb")});
    QQmlComponent widgetComponent(&engine,
        QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/PeripheralsWidget.qml")));
    std::unique_ptr<QObject> widget(widgetComponent.create());
    ASSERT_TRUE(widget) << widgetComponent.errorString().toStdString();
    QQmlComponent stackComponent(&engine,
        QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/WidgetStack.qml")));
    std::unique_ptr<QObject> stack(stackComponent.create());
    ASSERT_TRUE(stack) << stackComponent.errorString().toStdString();
    QQmlPropertyMap media;
    media.insert("eligible", true);
    media.insert("naturalWidth", 180);
    media.insert("naturalHeight", 40);
    QQmlPropertyMap discord;
    discord.insert("eligible", true);
    discord.insert("naturalWidth", 150);
    discord.insert("naturalHeight", 38);
    stack->setProperty("mediaWidget", QVariant::fromValue<QObject*>(&media));
    stack->setProperty("discordWidget", QVariant::fromValue<QObject*>(&discord));
    stack->setProperty("peripheralsWidget", QVariant::fromValue<QObject*>(widget.get()));
    widget->setProperty("stack", QVariant::fromValue<QObject*>(stack.get()));
    const auto pages = [&stack] { return stack->property("pages").value<QJSValue>().toVariant().toStringList(); };
    const auto shownSections = [&widget] {
        return widget->property("shownSections").value<QJSValue>().toVariant().toList();
    };
    EXPECT_EQ(pages(), (QStringList{"media", "discord", "peripherals"}));
    stack->setProperty("wanted", "peripherals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return widget->property("visible").toBool() && shownSections().size() == 3; }));
    EXPECT_EQ(widget->property("width").toInt(), widget->property("allSectionsWidth").toInt());
    settings.setPeripheralsWidgetSeparatePages(true);
    EXPECT_EQ(pages(), (QStringList{"media", "discord", "2.4 GHz", "Bluetooth", "Wired"}));
    stack->setProperty("wanted", "Bluetooth");
    ASSERT_TRUE(QTest::qWaitFor([&] { return widget->property("visible").toBool() && shownSections().size() == 1; }));
    EXPECT_EQ(widget->property("displayedSection").toString(), QStringLiteral("Bluetooth"));
    EXPECT_EQ(widget->property("width").toInt(), 180);

    settings.setPeripheralsWidgetSeparatePages(false);
    EXPECT_EQ(pages(), (QStringList{"media", "discord", "peripherals"}));
    EXPECT_EQ(stack->property("current").toString(), QStringLiteral("peripherals"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return shownSections().size() == 3; }));
    EXPECT_TRUE(widget->property("visible").toBool());
    EXPECT_TRUE(widget->property("displayedSection").toString().isEmpty());
    EXPECT_GT(widget->property("allSectionsWidth").toInt(), 180);
    EXPECT_EQ(widget->property("width").toInt(), widget->property("allSectionsWidth").toInt());
    EXPECT_EQ(widget->property("width").toInt(), widget->property("naturalWidth").toInt());

    settings.setPeripheralsWidgetSeparatePages(true);
    EXPECT_EQ(stack->property("current").toString(), QStringLiteral("2.4 GHz"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return shownSections().size() == 1; }));
    EXPECT_EQ(shownSections()[0].toMap()["devices"].toList().size(), 2);
    EXPECT_EQ(widget->property("width").toInt(), 180);
    settings.setTaskbarWidgetLayout(0);
    ASSERT_TRUE(QTest::qWaitFor([&] { return shownSections().size() == 3; }));
    const int sideWidth = widget->property("width").toInt();
    settings.setPeripheralsWidgetSeparatePages(false);
    EXPECT_EQ(widget->property("width").toInt(), sideWidth);
    EXPECT_EQ(shownSections().size(), 3);
    settings.setTaskbarWidgetLayout(1);
    stack->setProperty("wanted", "peripherals");
    mock->setProperty("devices", QVariantList{});
    EXPECT_EQ(pages(), (QStringList{"media", "discord"}));
    EXPECT_FALSE(widget->property("visible").toBool());
    widget->setProperty("stack", QVariant::fromValue<QObject*>(nullptr));
    for(const auto& record : warnings) {
        for(const auto& error : record[0].value<QList<QQmlError>>())
            ADD_FAILURE() << error.toString().toStdString();
    }
}

TEST(QmlContractTest, WidgetStackUsesOneFrameSizedToTheLargestWidget) {
    const QString stack = loadSource("Views/WidgetStack.qml");
    expectContains(stack, QStringLiteral("frameWidth: Math.max(mediaWidget ? mediaWidget.naturalWidth : 0,"));
    expectContains(stack, QStringLiteral("? peripheralsWidget.widestSectionWidth : peripheralsWidget.allSectionsWidth) : 0,"));
    expectContains(stack, QStringLiteral("discordWidget && discordWidget.eligible ? discordWidget.naturalWidth : 0)"));
    expectContains(stack, QStringLiteral("frameHeight: Math.max(mediaWidget ? mediaWidget.naturalHeight : 0,"));

    for(const char* path : {"Views/TaskbarWidget.qml", "Views/PeripheralsWidget.qml", "Views/DiscordWidget.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("width: root.stacked ? root.stack.frameWidth : root.naturalWidth"));
        expectContains(source, QStringLiteral("height: root.stacked ? root.stack.frameHeight : root.naturalHeight"));
        expectContains(source, QStringLiteral("id: content"));
        expectContains(source, QStringLiteral("anchors.centerIn: parent"));
    }

    const QString media = loadSource("Views/TaskbarWidget.qml");
    expectContains(media, QStringLiteral("(root.compact ? 184 : (root.large ? 260 : 220))"));
    expectContains(media, QStringLiteral("+ (root.pauseAllVisible && nowPlaying.hasMedia ? root.pauseAllSlot : 0)"));
    const QString peripherals = loadSource("Views/PeripheralsWidget.qml");
    expectContains(peripherals, QStringLiteral("function sectionWidth(section)"));
    expectContains(peripherals, QStringLiteral("widest = Math.max(widest, sectionWidth(deviceSections[i]))"));
}

TEST(QmlContractTest, PhaseOneControlsWireFocusMotionSizingAndGlobalShortcuts) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("onToggled: settings.focusMode = value"));
    expectContains(dashboard, QStringLiteral("onToggled: settings.reduceMotion = value"));
    expectContains(dashboard, QStringLiteral("onActivated: settings.taskbarWidgetSize = index"));
    expectContains(dashboard, QStringLiteral("globalShortcuts.setCaptureMode(true)"));
    expectContains(dashboard, QStringLiteral("settings[shortcutDialog.settingName] = parts.join(\"+\")"));
    expectContains(dashboard, QStringLiteral("shortcutTogglePeripheralsWidget"));
    expectContains(dashboard, QStringLiteral("shortcutToggleFocusMode"));

    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("flyout.showFlyout(true, false, \"widget\")"));
    expectContains(app, QStringLiteral("taskbarWidget.toggleVisibility()"));
    expectContains(app, QStringLiteral("peripheralsWidget.toggleVisibility()"));
    expectContains(app, QStringLiteral("settings.focusMode = !settings.focusMode"));

    const QString taskbar = loadSource("Views/TaskbarWidget.qml");
    expectContains(taskbar, QStringLiteral("nowPlaying.hasMedia && !settings.focusMode && !root.userHidden"));
    expectContains(taskbar, QStringLiteral("&& !root.userHidden && !root.blocked"));
    expectContains(taskbar, QStringLiteral("settings.taskbarWidgetSize === 0"));
    expectContains(taskbar, QStringLiteral("!settings.reduceMotion && pro.taskbarWidgetScrollingEnabled"));

    const QString peripherals = loadSource("Views/PeripheralsWidget.qml");
    expectContains(peripherals, QStringLiteral("&& devices.length > 0 && !settings.focusMode && !root.userHidden"));
    expectContains(peripherals, QStringLiteral("function toggleVisibility()"));
}

TEST(QmlContractTest, WidgetTransitionsSlideAndFade) {
    const QString fx = loadSource("Views/SlideFade.qml");
    expectContains(fx, QStringLiteral("function enter()"));
    expectContains(fx, QStringLiteral("function leave()"));
    expectContains(fx, QStringLiteral("function replace(swap)"));
    expectContains(fx, QStringLiteral("signal finishedLeave()"));
    expectContains(fx, QStringLiteral("to: -fx.direction * fx.distance"));

    for(const char* path : {"Views/TaskbarWidget.qml", "Views/PeripheralsWidget.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("id: pageFx"));
        expectContains(source, QStringLiteral("direction: root.stack ? root.stack.lastStep : 1"));
        expectContains(source, QStringLiteral("onFinishedLeave: root.pageShown = false"));
        expectContains(source, QStringLiteral("transform: Translate { y: pageFx.offset }"));
        expectContains(source, QStringLiteral("pageFx.enter()"));
        expectContains(source, QStringLiteral("pageFx.leave()"));
    }

    const QString media = loadSource("Views/TaskbarWidget.qml");
    expectContains(media, QStringLiteral("id: sessionFx"));
    expectContains(media, QStringLiteral("onSessionIndexChanged: if(root.visible) sessionFx.enter()"));
    expectContains(media, QStringLiteral("transform: Translate { x: sessionFx.offset }"));
    EXPECT_EQ(media.count(QStringLiteral("nowPlaying.cycleSession(")), 1);
    EXPECT_EQ(media.count(QStringLiteral("root.switchSession(")), 2);

    const QString peripherals = loadSource("Views/PeripheralsWidget.qml");
    expectContains(peripherals, QStringLiteral("pageFx.replace(function() { root.displayedSection = root.activeSection })"));

    expectContains(loadSource("Views/WidgetStack.qml"), QStringLiteral("lastStep = step > 0 ? 1 : -1"));
}

TEST(QmlContractTest, TaskbarWidgetButtonsHaveTooltips) {
    const QString button = loadSource("Views/TransportButton.qml");
    expectContains(button, QStringLiteral("property string tooltip"));
    expectContains(button, QStringLiteral("property var tip"));
    expectContains(button, QStringLiteral("button.tip.showAt("));
    expectContains(button, QStringLiteral("button.tip.hide()"));
    expectContains(button, QStringLiteral("onTooltipChanged: refreshTip()"));

    expectContains(loadSource("Views/WidgetButton.qml"), QStringLiteral("TransportButton {"));
    const QString widget = loadSource("Views/TaskbarWidget.qml");
    expectContains(widget, QStringLiteral("WidgetTooltip {"));
    expectContains(widget, QStringLiteral("tooltip: qsTr(\"Previous\")"));
    expectContains(widget, QStringLiteral("tooltip: qsTr(\"Next\")"));
    expectContains(widget, QStringLiteral("tooltip: nowPlaying.isPlaying ? qsTr(\"Pause\") : qsTr(\"Play\")"));
    expectContains(widget, QStringLiteral("tooltip: root.showPlayAll ? qsTr(\"Play all\") : qsTr(\"Pause all\")"));
    EXPECT_EQ(widget.count(QStringLiteral("WidgetButton {")), 4);
    EXPECT_FALSE(widget.contains(QStringLiteral("IconLabel {")));
}

TEST(QmlContractTest, TaskbarWidgetsShareTheTooltipWindow) {
    const QString tooltip = loadSource("Views/WidgetTooltip.qml");
    expectContains(tooltip, QStringLiteral("function showAt(globalPoint, text)"));
    expectContains(tooltip, QStringLiteral("function hide()"));
    expectContains(tooltip, QStringLiteral("monitors.geometry(tip.monitor)"));

    for(const char* path : {"Views/TaskbarWidget.qml", "Views/PeripheralsWidget.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("WidgetTooltip {"));
        EXPECT_FALSE(source.contains(QStringLiteral("id: tipText")))
            << "Inline tooltip window still present in " << path;
    }
}

TEST(QmlContractTest, PeekAreaHoldsTheFlyoutOpenWhileHovered) {
    const QString source = loadSource("Views/PeekArea.qml");
    expectContains(source, QStringLiteral("property var flyout"));
    expectContains(source, QStringLiteral("property bool pinned"));
    expectContains(source, QStringLiteral("hoverEnabled: true"));
    expectContains(source, QStringLiteral("onEntered: if(peek.flyout) peek.flyout.stopAutoHide(\"hover\")"));
    expectContains(source, QStringLiteral("onExited: if(peek.flyout && !peek.pinned && !peek.swiped) peek.flyout.restartAutoHide(\"hover-exit\")"));
}

TEST(QmlContractTest, PeekAreaRecognizesSwipeAndSkipsClick) {
    const QString source = loadSource("Views/PeekArea.qml");
    expectContains(source, QStringLiteral("property bool swipeEnabled: settings.flyoutSwipeDismissEnabled"));
    expectContains(source, QStringLiteral("peek.mapToGlobal(mouse.x, mouse.y)"));
    EXPECT_FALSE(source.contains(QStringLiteral("mapToItem(null")))
        << "Window-relative coordinates shift while the window is dragged";
    expectContains(source, QStringLiteral("peek.flyout.dragSwipe(d.x, d.y)"));
    expectContains(source, QStringLiteral("peek.swiped = peek.flyout.releaseSwipe(d.x, d.y, Date.now() - peek.pressTime) !== 0"));
    EXPECT_FALSE(source.contains(QStringLiteral("swipe.recognize("))) << "Recognition belongs to FlyoutBase";
    EXPECT_FALSE(source.contains(QStringLiteral("swipe.lockAxis("))) << "Axis lock belongs to FlyoutBase";
    expectContains(source, QStringLiteral("onClicked: if(peek.flyout && !peek.pinned && !peek.swiped) peek.flyout.restartAutoHide()"));
    expectContains(source, QStringLiteral("onCanceled:"));
    expectContains(source, QStringLiteral("peek.flyout.releaseSwipe(0, 0, 0)"));
}

TEST(QmlContractTest, DiagnosticEventsAreRateLimitedPerCategoryAndSummarized) {
    struct LoggerCapture {
        std::ostringstream stream;
        std::shared_ptr<spdlog::logger> previous = spdlog::default_logger();
        LoggerCapture() {
            auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(stream);
            auto logger = std::make_shared<spdlog::logger>("test-events", sink);
            logger->set_pattern("%v");
            logger->set_level(spdlog::level::info);
            spdlog::set_default_logger(logger);
        }
        ~LoggerCapture() { spdlog::set_default_logger(previous); }
    } capture;

    QmlLogger logger;
    for(int i = 0; i < 25; ++i)
        logger.event(QStringLiteral("volume.present"), QStringLiteral("entry"));
    logger.event(QStringLiteral("widget.visibility"), QStringLiteral("shown"));
    QString output = QString::fromStdString(capture.stream.str());
    EXPECT_EQ(output.count(QStringLiteral("[event] volume.present: further events suppressed")), 1);
    ASSERT_TRUE(QMetaObject::invokeMethod(&logger, "flushEvents"));
    output = QString::fromStdString(capture.stream.str());
    EXPECT_EQ(output.count(QStringLiteral("[event] volume.present: entry")), 20);
    EXPECT_TRUE(output.contains(QStringLiteral("[event] volume.present: suppressed 5 additional events")));
    EXPECT_TRUE(output.contains(QStringLiteral("[event] widget.visibility: shown")));
    logger.event(QStringLiteral("volume.present"), QStringLiteral("after reset"));
    output = QString::fromStdString(capture.stream.str());
    EXPECT_TRUE(output.contains(QStringLiteral("[event] volume.present: after reset")));
}

TEST(QmlContractTest, SwipeStateDoesNotPreventAutoHideOnNextPresentation) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setReduceMotion(true);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    QQmlComponent platform(&engine);
    platform.setData(R"(import QtQuick
        QtObject {
            property string events: ""
            function debug(message) {}
            function event(category, message) { events += category + ": " + message + "\n" }
            function pinTopmost(window) {}
        })", QUrl());
    std::unique_ptr<QObject> platformObject(platform.create());
    ASSERT_TRUE(platformObject) << platform.errorString().toStdString();
    for(const char* name : {"log", "windowEffects", "taskbar"})
        engine.rootContext()->setContextProperty(QString::fromLatin1(name), platformObject.get());

    QQmlComponent component(&engine);
    component.setData(R"(import QtQuick
        import MediaFlyouts
        FlyoutBase {
            id: base
            width: 100
            height: 100
            homeX: -10000
            homeY: -10000
            hideInterval: 200
            PeekArea { objectName: "peek"; flyout: base }
        })", QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/tests/PeekTest.qml")));
    std::unique_ptr<QObject> flyout(component.create());
    ASSERT_TRUE(flyout) << component.errorString().toStdString();
    auto* peek = flyout->findChild<QObject*>(QStringLiteral("peek"));
    ASSERT_TRUE(peek);
    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "present", Q_ARG(QVariant, QString())));
    ASSERT_TRUE(QMetaObject::invokeMethod(peek, "entered"));
    peek->setProperty("swiped", true);
    ASSERT_TRUE(QMetaObject::invokeMethod(peek, "exited"));
    QTest::qWait(300);
    EXPECT_TRUE(flyout->property("visible").toBool());

    // Present again before the old window is hidden.
    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "present", Q_ARG(QVariant, QString())));
    EXPECT_FALSE(peek->property("swiped").toBool());
    ASSERT_TRUE(QMetaObject::invokeMethod(peek, "entered"));
    ASSERT_TRUE(QMetaObject::invokeMethod(peek, "exited"));
    ASSERT_TRUE(QTest::qWaitFor([&flyout] { return !flyout->property("visible").toBool(); }, 2000));
    const QString events = platformObject->property("events").toString();
    expectContains(events, QStringLiteral("Flyout.present: reason=requested"));
    expectContains(events, QStringLiteral("Flyout.placement: x="));
    expectContains(events, QStringLiteral("Flyout.autoHide: paused reason=hover"));
    expectContains(events, QStringLiteral("Flyout.autoHide: resumed reason=hover-exit"));
    expectContains(events, QStringLiteral("Flyout.visibility: hide reason=timeout"));
    expectContains(events, QStringLiteral("Flyout.visibility: hidden"));

    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "present", Q_ARG(QVariant, QString())));
    peek->setProperty("swiped", true);
    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "hideFlyout", Q_ARG(QVariant, QString())));
    ASSERT_TRUE(QTest::qWaitFor([&flyout] { return !flyout->property("visible").toBool(); }, 2000));
    ASSERT_TRUE(QMetaObject::invokeMethod(flyout.get(), "present", Q_ARG(QVariant, QString())));
    EXPECT_FALSE(peek->property("swiped").toBool());
    ASSERT_TRUE(QMetaObject::invokeMethod(peek, "entered"));
    ASSERT_TRUE(QMetaObject::invokeMethod(peek, "exited"));
    ASSERT_TRUE(QTest::qWaitFor([&flyout] { return !flyout->property("visible").toBool(); }, 2000));
}

TEST(QmlContractTest, FlyoutBaseFlingsTheWindowOnSwipe) {
    const QString base = loadSource("Views/FlyoutBase.qml");
    expectContains(base, QStringLiteral("default property alias content: slot.data"));
    expectContains(base, QStringLiteral("property real homeX"));
    expectContains(base, QStringLiteral("property real homeY"));
    expectContains(base, QStringLiteral("x: base.homeX + base.swipeDx"));
    expectContains(base, QStringLiteral("y: base.homeY + base.swipeDy"));
    expectContains(base, QStringLiteral("function placeAt(px, py)"));
    expectContains(base, QStringLiteral("property int swipeAxis"));
    expectContains(base, QStringLiteral("swipe.lockAxis(dx, dy, base.swipeAxis)"));
    expectContains(base, QStringLiteral("swipe.project(dx, dy, base.swipeAxis)"));
    expectContains(base, QStringLiteral("xScale: base.swipeScale"));
    expectContains(base, QStringLiteral("function dragSwipe(dx, dy)"));
    expectContains(base, QStringLiteral("function releaseSwipe(dx, dy, elapsedMs)"));
    expectContains(base, QStringLiteral("function dismissBySwipe(direction)"));
    expectContains(base, QStringLiteral("function resetSwipe()"));
    expectContains(base, QStringLiteral("swipe.vector(direction)"));
    EXPECT_FALSE(base.contains(QStringLiteral("base.x = ")));
    EXPECT_FALSE(base.contains(QStringLiteral("base.y = ")));
    EXPECT_FALSE(base.contains(QStringLiteral("Translate {")));
    expectContains(base, QStringLiteral("enabled: base.positioned && !base.swiping"));
    const int dismiss = base.indexOf(QStringLiteral("function dismissBySwipe(direction)"));
    const int dismissEnd = base.indexOf(QStringLiteral("\n    }"), dismiss);
    const QString body = base.mid(dismiss, dismissEnd - dismiss);
    EXPECT_TRUE(body.contains(QStringLiteral("hideTimer.stop()")));
    EXPECT_TRUE(body.contains(QStringLiteral("fadeOut.restart()")));
    const int fade = base.indexOf(QStringLiteral("id: fadeOut"));
    EXPECT_GT(base.indexOf(QStringLiteral("base.resetSwipe()"), fade), fade);
    for(const char* path : {"Views/MediaFlyout.qml", "Views/VolumeFlyout.qml", "Views/LockKeysFlyout.qml",
                            "Views/PeripheralFlyout.qml", "Views/ChargerFlyout.qml"}) {
        EXPECT_FALSE(loadSource(path).contains(QStringLiteral("swipe."))) << path;
    }
}

TEST(QmlContractTest, AppStacksFlyoutsByHomePosition) {
    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("property var liveSettings: settings"));
    expectContains(app, QStringLiteral("liveSettings: app.liveSettings"));
    EXPECT_EQ(app.count(QStringLiteral("f.placeAt(")), 2);
    EXPECT_FALSE(app.contains(QStringLiteral("f.x = ")));
    EXPECT_FALSE(app.contains(QStringLiteral("f.y = ")));
}

TEST(QmlContractTest, DashboardExposesSwipeDismissSetting) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("value: settings.flyoutSwipeDismissEnabled"));
    expectContains(dashboard, QStringLiteral("onToggled: settings.flyoutSwipeDismissEnabled = value"));
}

TEST(QmlContractTest, FlyoutsUsePeekAreaInsteadOfInlineHoverHandling) {
    for(const char* path : {"Views/MediaFlyout.qml", "Views/VolumeFlyout.qml",
                            "Views/LockKeysFlyout.qml", "Views/PeripheralFlyout.qml",
                            "Views/ChargerFlyout.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("PeekArea {"));
        expectContains(source, QStringLiteral("flyout: root"));
    }
    expectContains(loadSource("Views/MediaFlyout.qml"), QStringLiteral("pinned: settings.mediaFlyoutAlwaysDisplay"));
    expectContains(loadSource("Views/VolumeFlyout.qml"), QStringLiteral("pinned: root.expanded"));
}

TEST(QmlContractTest, RedundantFlyoutSettingsFollowDependencies) {
    const QString dashboard = loadSource("Views/Dashboard.qml");

    expectContains(dashboard, QStringLiteral("visible: !settings.mediaFlyoutAlwaysDisplay"));
    expectContains(dashboard, QStringLiteral("visible: settings.nextUpEnabled"));
    expectContains(dashboard, QStringLiteral("visible: settings.flyoutAnimationSpeed !== 0"));
}

TEST(QmlContractTest, AllFlyoutFullscreenChecksUseEffectiveMonitor) {
    for(const auto& entry : {
            std::pair{"Views/MediaFlyout.qml", "settings.mediaFlyoutPosition), settings.flyoutMonitor"},
            std::pair{"Views/LockKeysFlyout.qml", "settings.lockKeysFlyoutPosition), settings.flyoutMonitor"},
            std::pair{"Views/VolumeFlyout.qml", "settings.volumeFlyoutPosition), settings.volumeFlyoutMonitor"},
            std::pair{"Views/PeripheralFlyout.qml", "settings.peripheralFlyoutPosition), settings.peripheralFlyoutMonitor"},
            std::pair{"Views/ChargerFlyout.qml", "settings.chargerFlyoutPosition), settings.chargerFlyoutMonitor"}}) {
        const QString source = loadSource(entry.first);
        expectContains(source, QStringLiteral("fullscreen.shouldBlock(settings.disableOnFullscreen,"));
        expectContains(source, QStringLiteral("settings.effectiveFlyoutMonitor(settings.effectiveFlyoutPosition(%1)").arg(QLatin1String(entry.second)));
    }
    expectContains(loadSource("Views/App.qml"),
                   QStringLiteral("settings.effectiveFlyoutMonitor(posIndex, monitorFor(f))"));
}

TEST(QmlContractTest, NativeOsdUsesEffectiveVolumeFlyoutPosition) {
    const QString source = loadSource("MainControllerClass.cpp");
    const int start = source.indexOf(QStringLiteral("&VolumeController::volumeChangedExternally"));
    ASSERT_GE(start, 0);
    const int end = source.indexOf(QStringLiteral("});"), start);
    ASSERT_GT(end, start);
    QString callback = source.mid(start, end - start);
    callback.remove(QRegularExpression(QStringLiteral("\\s+")));
    expectContains(callback, QStringLiteral(
        "m_fullscreen->shouldBlock(m_settings->disableOnFullscreen(),"
        "m_settings->effectiveFlyoutMonitor(m_settings->effectiveFlyoutPosition("
        "m_settings->volumeFlyoutPosition()),m_settings->volumeFlyoutMonitor()))"));
}

TEST(QmlContractTest, AllFlyoutsRestackOnSizeChange) {
    const QString app = loadSource("Views/App.qml");
    for(const char* name : {"MediaFlyout flyout", "VolumeFlyout volumeFlyout", "LockKeysFlyout lockKeysFlyout",
                            "PeripheralFlyout peripheralFlyout",
                            "ChargerFlyout chargerFlyout"}) {
        const int start = app.indexOf(QString::fromLatin1(name));
        ASSERT_GT(start, 0) << name;
        const int end = app.indexOf(QStringLiteral("\n    }"), start);
        const QString block = app.mid(start, end - start);
        EXPECT_TRUE(block.contains(QStringLiteral("onWidthChanged: app.restack()"))) << name;
        EXPECT_TRUE(block.contains(QStringLiteral("onHeightChanged: app.restack()"))) << name;
    }
}

TEST(QmlContractTest, SettingPillsAreSeparateFromTheDropDown) {
    const QString combo = loadSource("Views/SettingCombo.qml");
    const QString pill = loadSource("Views/SettingPill.qml");
    expectContains(combo, QStringLiteral("ComboBox {"));
    EXPECT_FALSE(combo.contains(QStringLiteral("settingPillSelection")));
    expectContains(pill, QStringLiteral("model: root.model"));
    expectContains(pill, QStringLiteral("index === root.currentIndex"));
    expectContains(pill, QStringLiteral("onClicked: root.activated(index)"));
    EXPECT_FALSE(pill.contains(QStringLiteral("ComboBox {")));
    const QString dashboard = loadSource("Views/Dashboard.qml");
    EXPECT_GE(dashboard.count(QStringLiteral("model: monitors.names")), 5);
}

TEST(QmlContractTest, SelectedSettingsUseDropDowns) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    for(const char* label : {"Flyout position", "Volume flyout position", "Peripheral flyout position",
                             "Charger flyout position", "Monitor", "Volume flyout monitor",
                             "Peripheral flyout monitor", "Charger flyout monitor", "Widget monitor",
                             "Filter mode", "Language"}) {
        const QString marker = QStringLiteral("label: qsTr(\"%1\")").arg(QLatin1String(label));
        const int start = dashboard.indexOf(marker);
        ASSERT_GE(start, 0) << label;
        EXPECT_GT(dashboard.lastIndexOf(QStringLiteral("SettingCombo {"), start),
                  dashboard.lastIndexOf(QStringLiteral("SettingPill {"), start)) << label;
    }
    const QString onboarding = loadSource("Views/OnboardingWindow.qml");
    const int language = onboarding.indexOf(QStringLiteral("label: qsTr(\"Language\")"));
    ASSERT_GE(language, 0);
    EXPECT_GT(onboarding.lastIndexOf(QStringLiteral("SettingCombo {"), language),
              onboarding.lastIndexOf(QStringLiteral("SettingPill {"), language));
}

TEST(QmlContractTest, SettingDropDownRetainsSelectionWhenModelChanges) {
    QObject theme;
    for(const char* name : {"textPrimary", "textTertiary", "accentBadge", "cardHover", "card", "accent", "border"})
        theme.setProperty(name, QColor(Qt::black));
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    QQmlPropertyMap motion;
    motion.insert(QStringLiteral("reduceMotion"), true);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &motion);
    QQmlComponent component(&engine,
                            QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/SettingCombo.qml")));
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> control(component.create());
    ASSERT_NE(control, nullptr) << component.errorString().toStdString();
    auto* item = qobject_cast<QQuickItem*>(control.get());
    ASSERT_NE(item, nullptr);
    item->setWidth(400);
    control->setProperty("model", QStringList{QStringLiteral("First"), QStringLiteral("Second")});
    control->setProperty("currentIndex", 1);
    QCoreApplication::processEvents();
    auto* combo = findVisualItem(item, QStringLiteral("settingDropDown"));
    ASSERT_NE(combo, nullptr);
    EXPECT_TRUE(combo->isVisible());
    EXPECT_EQ(combo->property("currentIndex").toInt(), 1);
    EXPECT_EQ(findVisualItem(item, QStringLiteral("settingPill-0")), nullptr);
    control->setProperty("model", QStringList{QStringLiteral("New first"), QStringLiteral("New second")});
    QCoreApplication::processEvents();
    EXPECT_EQ(combo->property("currentIndex").toInt(), 1);
    QSignalSpy activated(control.get(), SIGNAL(activated(int)));
    ASSERT_TRUE(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 1)));
    ASSERT_EQ(activated.size(), 1);
    EXPECT_EQ(activated.takeFirst().at(0).toInt(), 1);
}

TEST(QmlContractTest, MonitorDropDownTracksDisplayReorderingAndRemoval) {
    mftest::clearUserSettings();
    MonitorEntry first;
    first.name = QStringLiteral("First");
    first.stableId = QStringLiteral("first");
    first.nativeRect = QRect(0, 0, 1920, 1080);
    MonitorEntry second = first;
    second.name = QStringLiteral("Second");
    second.stableId = QStringLiteral("second");
    QList<MonitorEntry> screens{first, second};
    MonitorMapper monitors([&] { return screens; }, nullptr, 10);
    QSignalSpy changed(&monitors, &MonitorMapper::changed);
    Settings live;
    live.setFlyoutMonitor(1);
    live.setMonitorMapper(&monitors);
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    QObject theme;
    for(const char* name : {"textPrimary", "textTertiary", "accentBadge", "cardHover", "card", "accent", "border"})
        theme.setProperty(name, QColor(Qt::black));
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), draft);
    engine.rootContext()->setContextProperty(QStringLiteral("monitors"), &monitors);
    QQmlComponent component(&engine);
    component.setData(R"(import QtQuick
        SettingCombo {
            width: 400
            model: monitors.names
            currentIndex: settings.flyoutMonitor
            onActivated: settings.flyoutMonitor = index
        })", QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/MonitorTest.qml")));
    std::unique_ptr<QObject> control(component.create());
    ASSERT_NE(control, nullptr) << component.errorString().toStdString();
    auto* item = qobject_cast<QQuickItem*>(control.get());
    ASSERT_NE(item, nullptr);
    auto* combo = findVisualItem(item, QStringLiteral("settingDropDown"));
    ASSERT_NE(combo, nullptr);
    EXPECT_EQ(combo->property("currentIndex").toInt(), 1);

    screens.swapItemsAt(0, 1);
    monitors.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(combo->property("currentIndex").toInt(), 0);
    EXPECT_TRUE(combo->property("displayText").toString().contains(QStringLiteral("Second")));
    EXPECT_FALSE(draft->hasPendingChanges());

    screens.removeFirst();
    monitors.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(combo->property("count").toInt(), 1);
    EXPECT_TRUE(combo->property("displayText").toString().contains(QStringLiteral("First")));
    screens.append(second);
    monitors.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(combo->property("currentIndex").toInt(), 1);
    EXPECT_TRUE(combo->property("displayText").toString().contains(QStringLiteral("Second")));
    EXPECT_FALSE(draft->hasPendingChanges());
}

TEST(QmlContractTest, SettingPillsShowInitialSelectionAndTrackRecreatedDelegates) {
    QQmlPropertyMap theme;
    for(const char* name : {"textPrimary", "textSecondary", "textTertiary", "accentBadge", "accentSoft", "accentText",
                            "accentControl", "accentControlText", "cardHover", "accent", "track", "sidebar"})
        theme.insert(QString::fromLatin1(name), QColor(Qt::black));
    theme.insert(QStringLiteral("dark"), true);
    QQmlPropertyMap motion;
    motion.insert(QStringLiteral("reduceMotion"), true);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &motion);
    QQmlComponent component(&engine,
                            QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/SettingPill.qml")));
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    const QVariantMap initialProperties{
        {QStringLiteral("width"), 600},
        {QStringLiteral("model"), QStringList{QStringLiteral("Left"), QStringLiteral("Center"), QStringLiteral("Right")}},
        {QStringLiteral("currentIndex"), 2},
    };
    std::unique_ptr<QObject> control(component.createWithInitialProperties(initialProperties));
    ASSERT_NE(control, nullptr) << component.errorString().toStdString();
    auto* item = qobject_cast<QQuickItem*>(control.get());
    ASSERT_NE(item, nullptr);
    auto* selection = findVisualItem(item, QStringLiteral("settingPillSelection"));
    ASSERT_NE(selection, nullptr);
    const auto selectedHasHighlight = [&] {
        auto* selected = findVisualItem(item, QStringLiteral("settingPill-2"));
        return selected && selection->isVisible() && selected->width() > 0
            && selection->width() == selected->width()
            && selection->x() == selected->x() + selected->parentItem()->x();
    };
    EXPECT_TRUE(QTest::qWaitFor(selectedHasHighlight));
    control->setProperty("model", QStringList{});
    QCoreApplication::processEvents();
    EXPECT_FALSE(selection->isVisible());
    control->setProperty("model",
                         QStringList{QStringLiteral("Small"), QStringLiteral("Standard"), QStringLiteral("Large")});
    EXPECT_TRUE(QTest::qWaitFor(selectedHasHighlight));
    QQmlComponent modelComponent(&engine);
    modelComponent.setData(R"(
        import QtQml
        import QtQml.Models
        QtObject {
            property ListModel list: ListModel {
                ListElement { text: "One" }
                ListElement { text: "Two" }
                ListElement { text: "Three" }
            }
            function insertItem() { list.insert(0, {text: "New"}) }
            function moveItem() { list.move(0, 3, 1) }
        }
    )", QUrl());
    ASSERT_TRUE(modelComponent.isReady()) << modelComponent.errorString().toStdString();
    std::unique_ptr<QObject> model(modelComponent.create());
    ASSERT_NE(model, nullptr) << modelComponent.errorString().toStdString();
    control->setProperty("model", model->property("list"));
    EXPECT_TRUE(QTest::qWaitFor(selectedHasHighlight));
    ASSERT_TRUE(QMetaObject::invokeMethod(model.get(), "insertItem"));
    EXPECT_TRUE(QTest::qWaitFor(selectedHasHighlight));
    ASSERT_TRUE(QMetaObject::invokeMethod(model.get(), "moveItem"));
    EXPECT_TRUE(QTest::qWaitFor(selectedHasHighlight));
}

TEST(QmlContractTest, SettingPillsFollowModelChangesAndEmitSelection) {
    QQmlPropertyMap theme;
    for(const char* name : {"textPrimary", "textSecondary", "textTertiary", "accentBadge", "accentText", "cardHover",
                            "accentControl", "accentControlText", "card", "accent", "border", "track", "sidebar"})
        theme.insert(QString::fromLatin1(name), QColor(Qt::black));
    theme.insert(QStringLiteral("dark"), true);
    theme.insert(QStringLiteral("accentControl"), QColor("#A060E0"));
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    QQmlPropertyMap motion;
    motion.insert(QStringLiteral("reduceMotion"), true);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &motion);
    QQmlComponent component(&engine,
                            QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/SettingPill.qml")));
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> control(component.create());
    ASSERT_NE(control, nullptr) << component.errorString().toStdString();
    auto* item = qobject_cast<QQuickItem*>(control.get());
    ASSERT_NE(item, nullptr);
    item->setWidth(600);
    control->setProperty("label", QStringLiteral("Animation speed"));
    control->setProperty("description", QStringLiteral("Choose how fast flyouts animate."));
    control->setProperty("model", QStringList{QStringLiteral("First"), QStringLiteral("Second")});
    control->setProperty("currentIndex", 1);
    QCoreApplication::processEvents();
    auto* second = findVisualItem(item, QStringLiteral("settingPill-1"));
    ASSERT_NE(second, nullptr);
    EXPECT_TRUE(second->property("selected").toBool());
    auto* selection = findVisualItem(item, QStringLiteral("settingPillSelection"));
    auto* capsule = findVisualItem(item, QStringLiteral("settingPillCapsule"));
    auto* labels = findVisualItem(item, QStringLiteral("settingPillLabels"));
    ASSERT_NE(selection, nullptr);
    ASSERT_NE(capsule, nullptr);
    ASSERT_NE(labels, nullptr);
    EXPECT_FALSE(control->property("stacked").toBool());
    EXPECT_EQ(capsule->x() + capsule->width(), item->width());
    EXPECT_LE(labels->x() + labels->width(), capsule->x());
    EXPECT_LT(capsule->y(), labels->y() + labels->height());
    EXPECT_EQ(selection->property("color").value<QColor>(), QColor("#A060E0"));
    theme.insert(QStringLiteral("accentControl"), QColor("#10A060"));
    EXPECT_EQ(selection->property("color").value<QColor>(), QColor("#10A060"));
    EXPECT_TRUE(selection->isVisible());
    EXPECT_EQ(selection->x(), second->x() + second->parentItem()->x());
    EXPECT_EQ(selection->width(), second->width());
    QSignalSpy activated(control.get(), SIGNAL(activated(int)));
    ASSERT_TRUE(QMetaObject::invokeMethod(second, "clicked"));
    ASSERT_EQ(activated.size(), 1);
    EXPECT_EQ(activated.takeFirst().at(0).toInt(), 1);
    item->setWidth(160);
    control->setProperty("model", QStringList{QStringLiteral("Long first option"), QStringLiteral("Long second option")});
    QCoreApplication::processEvents();
    QQuickItem* first = nullptr;
    ASSERT_TRUE(QTest::qWaitFor([&] {
        first = findVisualItem(item, QStringLiteral("settingPill-0"));
        second = findVisualItem(item, QStringLiteral("settingPill-1"));
        return first && second && first->property("text").toString() == QStringLiteral("Long first option")
            && second->property("text").toString() == QStringLiteral("Long second option");
    }));
    auto* flow = first->parentItem();
    ASSERT_NE(flow, nullptr);
    ASSERT_EQ(flow, second->parentItem());
    EXPECT_TRUE(control->property("stacked").toBool());
    EXPECT_EQ(capsule->x() + capsule->width(), item->width());
    EXPECT_GE(capsule->y(), labels->y() + labels->height());
    ASSERT_TRUE(QMetaObject::invokeMethod(flow, "forceLayout"));
    EXPECT_TRUE(QTest::qWaitFor([&] {
        QMetaObject::invokeMethod(flow, "forceLayout");
        return second->y() > first->y();
    })) << "flow width=" << flow->width() << " first=" << first->width() << "x" << first->height()
        << " second=" << second->width() << "x" << second->height();
    EXPECT_EQ(selection->y(), second->y() + flow->y());
    EXPECT_EQ(selection->width(), second->width());
    EXPECT_LE(first->x() + first->width(), flow->width());
    EXPECT_LE(second->x() + second->width(), flow->width());
    control->setProperty("model", QStringList{QStringLiteral("Only")});
    QCoreApplication::processEvents();
    EXPECT_EQ(findVisualItem(item, QStringLiteral("settingPill-1")), nullptr);
    EXPECT_FALSE(selection->isVisible());
}

TEST(QmlContractTest, SliderShowsAnimatedValueAboveHandleWhileDragging) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setReduceMotion(false);
    QObject theme;
    for(const char* name : {"textPrimary", "textTertiary", "cardHover", "accent", "border"})
        theme.setProperty(name, QColor(Qt::black));
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    QQmlComponent component(&engine,
                            QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/SettingSlider.qml")));
    QQuickWindow window;
    window.resize(500, 180);
    std::unique_ptr<QObject> control(component.create());
    ASSERT_NE(control, nullptr) << component.errorString().toStdString();
    auto* item = qobject_cast<QQuickItem*>(control.get());
    ASSERT_NE(item, nullptr);
    item->setWidth(400);
    item->setPosition(QPointF(20, 70));
    item->setParentItem(window.contentItem());
    window.show();
    QCoreApplication::processEvents();
    auto* slider = findVisualItem(item, QStringLiteral("settingSlider"));
    auto* valueLabel = findVisualItem(item, QStringLiteral("settingValueLabel"));
    auto* popup = control->findChild<QObject*>(QStringLiteral("settingDragPopup"));
    ASSERT_NE(slider, nullptr);
    ASSERT_NE(valueLabel, nullptr);
    ASSERT_NE(popup, nullptr);
    auto* bubble = qobject_cast<QQuickItem*>(popup->property("contentItem").value<QObject*>());
    ASSERT_NE(bubble, nullptr);
    auto* labelText = findVisualItem(valueLabel, QStringLiteral("settingValueText"));
    auto* bubbleText = findVisualItem(bubble, QStringLiteral("settingDragValueText"));
    ASSERT_NE(labelText, nullptr);
    ASSERT_NE(bubbleText, nullptr);
    auto* handle = qobject_cast<QQuickItem*>(slider->property("handle").value<QObject*>());
    ASSERT_NE(handle, nullptr);
    control->setProperty("valueText", QStringLiteral("3 s"));
    EXPECT_EQ(labelText->property("text").toString(), QStringLiteral("3 s"));
    EXPECT_EQ(bubbleText->property("text").toString(), QStringLiteral("3 s"));
    EXPECT_TRUE(valueLabel->isVisible());
    EXPECT_FALSE(popup->property("visible").toBool());
    slider->setProperty("pressed", true);
    EXPECT_TRUE(popup->property("visible").toBool());
    const QPointF bubbleBottom = bubble->mapToScene(QPointF(bubble->width() / 2, bubble->height()));
    const QPointF handleTop = handle->mapToScene(QPointF(handle->width() / 2, 0));
    EXPECT_NEAR(bubbleBottom.x(), handleTop.x(), 1);
    EXPECT_LT(bubbleBottom.y(), handleTop.y());
    QTest::qWait(10);
    slider->setProperty("value", 80);
    ASSERT_TRUE(QMetaObject::invokeMethod(slider, "moved"));
    EXPECT_GT(control->property("valueTilt").toDouble(), 0);
    control->setProperty("valueText", QStringLiteral("8 s"));
    EXPECT_EQ(labelText->property("text").toString(), QStringLiteral("8 s"));
    EXPECT_EQ(bubbleText->property("text").toString(), QStringLiteral("8 s"));
    EXPECT_EQ(valueLabel->rotation(), 0);
    settings.setReduceMotion(true);
    EXPECT_EQ(bubble->rotation(), 0);
    slider->setProperty("pressed", false);
    EXPECT_FALSE(popup->property("visible").toBool());
    EXPECT_TRUE(valueLabel->isVisible());
    EXPECT_EQ(control->property("valueTilt").toDouble(), 0);
}

TEST(QmlContractTest, PeripheralRenameUsesTheSuppliedDraft) {
    mftest::clearUserSettings();
    Settings live;
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    QObject theme;
    for(const char* name : {"textPrimary", "textSecondary", "textTertiary", "textMuted", "card", "cardHover",
                            "accent", "accentBadge", "border"})
        theme.setProperty(name, QColor(Qt::black));
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &live);
    QQmlComponent component(&engine,
                            QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/PeripheralRow.qml")));
    QVariantMap initial;
    initial.insert(QStringLiteral("deviceName"), QStringLiteral("Mouse"));
    initial.insert(QStringLiteral("settings"), QVariant::fromValue<QObject*>(draft));
    std::unique_ptr<QObject> row(component.createWithInitialProperties(initial));
    ASSERT_NE(row, nullptr) << component.errorString().toStdString();
    ASSERT_TRUE(QMetaObject::invokeMethod(row.get(), "commit", Q_ARG(QVariant, QStringLiteral("Desk mouse"))));
    EXPECT_EQ(draft->peripheralDisplayName(QStringLiteral("Mouse")), QStringLiteral("Desk mouse"));
    EXPECT_EQ(live.peripheralDisplayName(QStringLiteral("Mouse")), QStringLiteral("Mouse"));
}

TEST(QmlContractTest, SettingsSwitchesUseReducedMotionAwareSquash) {
    for(const char* path : {"Views/SettingRow.qml", "Views/SettingSection.qml", "Views/PeripheralRow.qml"})
        expectContains(loadSource(path), QStringLiteral("SquashSwitch {"));
    const QString control = loadSource("Views/SquashSwitch.qml");
    expectContains(control, QStringLiteral("if(!settings.reduceMotion)"));
    expectContains(control, QStringLiteral("squashAnimation.restart()"));
    expectContains(control, QStringLiteral("squashAnimation.stop()"));
    expectContains(control, QStringLiteral("origin.x: thumb.width / 2"));
}

TEST(QmlContractTest, SettingsSwitchTracksThemeAndAccentChanges) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setReduceMotion(true);
    settings.setAppTheme(1);
    settings.setAccentMode(2);
    settings.setCustomAccent(QStringLiteral("#102040"));
    ThemeController theme(&settings);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    QQmlComponent component(&engine,
                            QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/SquashSwitch.qml")));
    ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
    std::unique_ptr<QObject> control(component.create());
    ASSERT_NE(control, nullptr) << component.errorString().toStdString();
    auto* item = qobject_cast<QQuickItem*>(control.get());
    ASSERT_NE(item, nullptr);
    auto* track = findVisualItem(item, QStringLiteral("switchTrack"));
    auto* thumb = findVisualItem(item, QStringLiteral("switchThumb"));
    ASSERT_NE(track, nullptr);
    ASSERT_NE(thumb, nullptr);
    EXPECT_EQ(track->property("color").value<QColor>(), theme.track());
    EXPECT_EQ(thumb->property("color").value<QColor>(), theme.textPrimary());
    control->setProperty("checked", true);
    EXPECT_EQ(track->property("color").value<QColor>(), QColor("#102040"));
    EXPECT_EQ(thumb->property("color").value<QColor>(), QColor(Qt::white));
    settings.setAppTheme(2);
    settings.setCustomAccent(QStringLiteral("#F0E040"));
    EXPECT_EQ(track->property("color").value<QColor>(), QColor("#F0E040"));
    EXPECT_EQ(thumb->property("color").value<QColor>(), QColor(Qt::black));
    control->setProperty("checked", false);
    EXPECT_EQ(track->property("color").value<QColor>(), theme.track());
    EXPECT_EQ(thumb->property("color").value<QColor>(), theme.textPrimary());
}

TEST(QmlContractTest, ThemePaletteUpdatesStandardControls) {
    mftest::clearUserSettings();
    Settings settings;
    settings.setAppTheme(1);
    ThemeController theme(&settings);
    SourceUrls sourceUrls;
    QQmlEngine engine;
    engine.addUrlInterceptor(&sourceUrls);
    engine.addImportPath(QStringLiteral(MEDIAFLYOUTS_QML_IMPORT_DIR));
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls.Basic
        Window {
            palette: ThemePalette {}
            Button { objectName: "button"; text: "Save" }
            SettingCombo { width: 400; model: ["One", "Two"] }
        }
    )", QUrl::fromLocalFile(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR "/Views/ThemePaletteTest.qml")));
    std::unique_ptr<QObject> root(component.create());
    ASSERT_NE(root, nullptr) << component.errorString().toStdString();
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    ASSERT_NE(window, nullptr);
    auto* button = findVisualItem(window->contentItem(), QStringLiteral("button"));
    auto* combo = findVisualItem(window->contentItem(), QStringLiteral("settingDropDown"));
    ASSERT_NE(button, nullptr);
    ASSERT_NE(combo, nullptr);
    auto* buttonBackground = button->property("background").value<QObject*>();
    auto* comboBackground = combo->property("background").value<QObject*>();
    ASSERT_NE(buttonBackground, nullptr);
    ASSERT_NE(comboBackground, nullptr);
    EXPECT_EQ(buttonBackground->property("color").value<QColor>(), theme.cardHover());
    EXPECT_EQ(comboBackground->property("color").value<QColor>(), theme.cardHover());
    EXPECT_EQ(QQmlProperty(combo, QStringLiteral("palette.light")).read().value<QColor>(), theme.accent());
    settings.setAppTheme(2);
    settings.setAccentMode(2);
    settings.setCustomAccent(QStringLiteral("#D14981"));
    EXPECT_EQ(buttonBackground->property("color").value<QColor>(), theme.cardHover());
    EXPECT_EQ(comboBackground->property("color").value<QColor>(), theme.cardHover());
    EXPECT_EQ(QQmlProperty(combo, QStringLiteral("palette.light")).read().value<QColor>(), theme.accent());
}

TEST(QmlContractTest, DockableWidgetRedocksOnSizeChange) {
    const QString base = loadSource("Views/DockableWidget.qml");
    expectContains(base, QStringLiteral("onWidthChanged: base.updatePosition()"));
    expectContains(base, QStringLiteral("onHeightChanged: base.updatePosition()"));
    for(const char* path : {"Views/TaskbarWidget.qml", "Views/PeripheralsWidget.qml"}) {
        const QString widget = loadSource(path);
        EXPECT_FALSE(widget.contains(QStringLiteral("onWidthChanged: updatePosition()")))
            << "Duplicated redock handler in " << path;
    }
}

TEST(QmlContractTest, DockableWidgetOwnsTheBackdropAwarePalette) {
    const QString base = loadSource("Views/DockableWidget.qml");
    expectContains(base, QStringLiteral("adaptiveColors: pro.taskbarWidgetAdaptiveColors"));
    expectContains(base, QStringLiteral("lightBackdrop: base.adaptiveColors && taskbarBackdrop.light"));
    expectContains(base, QStringLiteral("running: base.visible && base.adaptiveColors"));
    expectContains(base, QStringLiteral("taskbarBackdrop.sample(base)"));
    expectContains(base, QStringLiteral("taskbarBackdrop.readable(theme.accent, taskbarBackdrop.light)"));
    for(const char* name : {"fgPrimary", "fgSecondary", "fgControl", "fgMuted", "hoverBg", "artPlaceholder",
                            "divider", "accent"}) {
        expectContains(base, QStringLiteral("readonly property color %1:").arg(QLatin1String(name)));
    }
}

TEST(QmlContractTest, TaskbarWidgetsUseThePaletteInsteadOfFixedColors) {
    const QString media = loadSource("Views/TaskbarWidget.qml");
    expectContains(media, QStringLiteral("color: root.fgPrimary"));
    expectContains(media, QStringLiteral("color: root.fgSecondary"));
    expectContains(media, QStringLiteral("idleColor: root.fgControl"));
    expectContains(media, QStringLiteral("accent: root.accent"));
    EXPECT_FALSE(media.contains(QStringLiteral("color: \"#AAAAAA\"")));
    EXPECT_FALSE(media.contains(QStringLiteral("idleColor: \"white\"")));
    EXPECT_FALSE(media.contains(QStringLiteral("color: \"#333333\"")));

    const QString peripherals = loadSource("Views/PeripheralsWidget.qml");
    expectContains(peripherals, QStringLiteral("color: root.accent"));
    expectContains(peripherals, QStringLiteral("color: root.divider"));
    EXPECT_FALSE(peripherals.contains(QStringLiteral("color: theme.accent")));

    for(const char* path : {"Views/TaskbarWidget.qml", "Views/PeripheralsWidget.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("? root.hoverBg : \"transparent\""));
        EXPECT_FALSE(source.contains(QStringLiteral("? \"#2A2A2A\" : \"transparent\"")))
            << "Fixed hover color still present in " << path;
    }

    const QString visualizer = loadSource("Views/TaskbarVisualizer.qml");
    expectContains(visualizer, QStringLiteral("property color accent: theme.accent"));
    expectContains(visualizer, QStringLiteral(": viz.accent"));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("settings.taskbarWidgetAdaptiveColors = value"));
}

TEST(QmlContractTest, DashboardOffersAConfirmedResetToDefaults) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("{ \"label\": qsTr(\"Restore default settings\"), \"page\": 4 }"));
    expectContains(dashboard, QStringLiteral("text: qsTr(\"Restore default settings…\")"));
    expectContains(dashboard, QStringLiteral("onClicked: resetConfirm.open()"));
    expectContains(dashboard, QStringLiteral("id: resetConfirm"));
    expectContains(dashboard, QStringLiteral("modal: true"));
    expectContains(dashboard, QStringLiteral("settings.resetToDefaults()"));
    // The reset must only run from the confirmation popup, never straight from the page button.
    EXPECT_EQ(dashboard.count(QStringLiteral("settings.resetToDefaults()")), 1);
    expectContains(dashboard, QStringLiteral("function resetToDefaults()"));
    EXPECT_EQ(dashboard.count(QStringLiteral("dash.resetToDefaults()")), 1);
    EXPECT_GT(dashboard.indexOf(QStringLiteral("dash.resetToDefaults()")),
              dashboard.indexOf(QStringLiteral("id: resetConfirm")));
}

TEST(QmlContractTest, ScrubAreaReportsTrackPositionAsFraction) {
    const QString source = loadSource("Views/ScrubArea.qml");
    expectContains(source, QStringLiteral("property real trackWidth"));
    expectContains(source, QStringLiteral("signal scrubStarted(real fraction)"));
    expectContains(source, QStringLiteral("signal scrubMoved(real fraction)"));
    expectContains(source, QStringLiteral("signal scrubEnded(real fraction)"));
    expectContains(source, QStringLiteral("signal scrubCanceled()"));
    expectContains(source, QStringLiteral("onCanceled: scrub.scrubCanceled()"));
    expectContains(source, QStringLiteral("Math.max(0, Math.min(1, px / scrub.trackWidth))"));
    expectContains(loadSource("Views/Dashboard.qml"),
                   QStringLiteral("onScrubCanceled: dashboardSeekTrack.dragFraction = -1"));
    expectContains(loadSource("Views/VolumeFlyout.qml"),
                   QStringLiteral("onScrubCanceled: root.appDragging = false"));
}

TEST(QmlContractTest, DraggableTracksUseScrubAreaWithoutInlineMath) {
    for(const char* path : {"Views/MediaFlyout.qml", "Views/VolumeFlyout.qml"}) {
        const QString source = loadSource(path);
        expectContains(source, QStringLiteral("ScrubArea {"));
        expectContains(source, QStringLiteral("trackWidth:"));
        EXPECT_FALSE(source.contains(QStringLiteral("function setFromX(")))
            << "Duplicated drag math still present in " << path;
        EXPECT_FALSE(source.contains(QStringLiteral("function fractionAt(")))
            << "Duplicated drag math still present in " << path;
    }
}

TEST(QmlContractTest, SharedAnimationDurationsComeFromAnim) {
    const QString anim = loadSource("Views/Anim.qml");
    expectContains(anim, QStringLiteral("readonly property int moveMs"));
    expectContains(anim, QStringLiteral("readonly property int fillMs"));
    expectContains(anim, QStringLiteral("readonly property int hoverMs"));
    expectContains(loadSource("Views/FlyoutBase.qml"), QStringLiteral("duration: Anim.moveMs"));
    expectContains(loadSource("Views/PeripheralsWidget.qml"), QStringLiteral("duration: Anim.moveMs"));
    expectContains(loadSource("Views/MediaFlyout.qml"), QStringLiteral("duration: Anim.fillMs"));
    expectContains(loadSource("Views/MediaFlyout.qml"), QStringLiteral("duration: Anim.hoverMs"));
}

TEST(QmlContractTest, PeripheralWidgetPageUsesVerticalBatteryIcon) {
    const QString source = loadSource("Views/Dashboard.qml");
    expectContains(source, QStringLiteral("BatteryIcon"));
    expectContains(source, QStringLiteral("modelData.percent / 100"));
}

TEST(QmlContractTest, BundlesTheFontAwesomeFallbackFont) {
    QFile font(QStringLiteral(MEDIAFLYOUTS_SOURCE_DIR) + QStringLiteral("/Views/assets/fonts/FontAwesome6-Solid.ttf"));
    EXPECT_TRUE(font.exists()) << "Font Awesome fallback font is missing from the assets";
    EXPECT_GT(font.size(), 0);
}


// --- Pro gating ------------------------------------------------------------

namespace {
void expectNotContains(const QString& source, const QString& forbidden) {
    EXPECT_FALSE(source.contains(forbidden)) << "Behaviour must bind to pro.*, not: " << forbidden.toStdString();
}
} // namespace

TEST(QmlContractTest, GatedBehaviourBindsToTheProGateNotToSettings) {
    const QString widget = loadSource("Views/TaskbarWidget.qml");
    expectContains(widget, QStringLiteral("pro.visualizerEnabled"));
    expectContains(widget, QStringLiteral("pro.taskbarWidgetControlsEnabled"));
    expectContains(widget, QStringLiteral("pro.taskbarWidgetPauseAllEnabled"));
    expectContains(widget, QStringLiteral("pro.taskbarWidgetPlayAllEnabled"));
    expectContains(widget, QStringLiteral("pro.taskbarWidgetShowPauseOverlay"));
    expectContains(widget, QStringLiteral("pro.taskbarWidgetScrollingEnabled"));
    expectContains(loadSource("Views/DiscordWidget.qml"), QStringLiteral("pro.discordVoiceChannelEnabled"));
    expectNotContains(widget, QStringLiteral("settings.taskbarVisualizerEnabled"));
    expectNotContains(widget, QStringLiteral("settings.taskbarWidgetControlsEnabled"));
    expectNotContains(widget, QStringLiteral("settings.taskbarWidgetPauseAllEnabled"));
    expectNotContains(widget, QStringLiteral("settings.taskbarWidgetPlayAllEnabled"));
    expectNotContains(widget, QStringLiteral("settings.taskbarWidgetShowPauseOverlay"));
    expectNotContains(widget, QStringLiteral("settings.taskbarWidgetScrollingEnabled"));

    expectContains(loadSource("Views/DockableWidget.qml"), QStringLiteral("pro.taskbarWidgetAdaptiveColors"));
    expectContains(loadSource("Views/WidgetStack.qml"), QStringLiteral("pro.taskbarWidgetLayout === 1"));
    expectContains(loadSource("Views/NowPlayingFlyout.qml"), QStringLiteral("pro.nextUpStyle === 1"));

    const QString volume = loadSource("Views/VolumeFlyout.qml");
    expectContains(volume, QStringLiteral("pro.mixerEnabled"));
    expectNotContains(volume, QStringLiteral("settings.volumeFlyoutMixerEnabled"));

    const QString peripherals = loadSource("Views/PeripheralsWidget.qml");
    expectContains(peripherals, QStringLiteral("pollActive: pro.peripheralsWidgetEnabled"));
    expectNotContains(peripherals, QStringLiteral("settings.peripheralsWidgetEnabled"));
    expectContains(loadSource("Views/PeripheralFlyout.qml"), QStringLiteral("!pro.peripheralFlyoutEnabled"));

    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("if(pro.mixerWindowAllowed)"));
    expectContains(app, QStringLiteral("dashboard.showPage(\"home\")"));
}

TEST(QmlContractTest, DashboardTogglesStayOnSettingsAndLockWithTheEntitlement) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("locked: entitlement.locked.visualizer"));
    expectContains(dashboard, QStringLiteral("locked: entitlement.locked.perAppMixer"));
    expectContains(dashboard, QStringLiteral("locked: entitlement.locked.peripheralBattery"));
    expectContains(dashboard, QStringLiteral("locked: entitlement.locked.nowPlayingStyles"));
    expectContains(dashboard, QStringLiteral("locked: entitlement.locked.taskbarWidgetOptions"));
    expectContains(dashboard, QStringLiteral("settings.taskbarVisualizerEnabled = value"));
    expectContains(dashboard, QStringLiteral("settings.volumeFlyoutMixerEnabled = value"));
    expectContains(dashboard, QStringLiteral("settings.nextUpStyle = index"));
    // The invokable does not notify, so a binding on it would freeze at the startup tier.
    expectNotContains(dashboard, QStringLiteral("entitlement.isUnlocked("));

    const QRegularExpression knownIds(QStringLiteral("entitlement\\.locked\\.([A-Za-z]+)"));
    auto it = knownIds.globalMatch(dashboard);
    const QStringList allowed{QStringLiteral("visualizer"), QStringLiteral("perAppMixer"),
                              QStringLiteral("peripheralBattery"), QStringLiteral("nowPlayingStyles"),
                              QStringLiteral("taskbarWidgetOptions")};
    int found = 0;
    while(it.hasNext()) {
        const QString id = it.next().captured(1);
        EXPECT_TRUE(allowed.contains(id)) << "Unknown feature id in Dashboard.qml: " << id.toStdString();
        ++found;
    }
    EXPECT_GE(found, 5);
}

TEST(QmlContractTest, ProIconPickerIsOnlyForLicenceHolders) {
    const QString dashboard = loadSource("Views/Dashboard.qml");
    // The search index names it first; the control is the last occurrence.
    const int at = dashboard.lastIndexOf(QStringLiteral("label: qsTr(\"Pro icon\")"));
    ASSERT_GE(at, 0);
    const QString block = dashboard.mid(at - 200, 600);
    expectContains(block, QStringLiteral("visible: entitlement.licensed"));
    expectContains(block, QStringLiteral("currentIndex: settings.proIconStyle"));
    expectContains(block, QStringLiteral("onActivated: settings.proIconStyle = index"));
    // One combo entry per style in mf::kProIconStyles.
    const QRegularExpression model(QStringLiteral("model: \\[((?:qsTr\\(\"[^\"]+\"\\)(?:, )?)+)\\]"));
    const auto m = model.match(block);
    ASSERT_TRUE(m.hasMatch());
    EXPECT_EQ(m.captured(1).count(QStringLiteral("qsTr(")), mf::kProIconStyleCount);
}

TEST(QmlContractTest, SettingRowsShowAProBadgeWhenLocked) {
    for(const char* file : {"Views/SettingRow.qml", "Views/SettingCombo.qml", "Views/SettingPill.qml", "Views/SettingSection.qml"}) {
        const QString source = loadSource(file);
        expectContains(source, QStringLiteral("property bool locked: false"));
        expectContains(source, QStringLiteral("ProBadge {"));
    }
    expectContains(loadSource("Views/ProBadge.qml"), QStringLiteral("qsTr(\"PRO\")"));
}

// Controls that only matter while a locked feature runs follow that lock,
// without a badge of their own.
TEST(QmlContractTest, DependentRowsFollowTheParentLock) {
    for(const char* file :
        {"Views/SettingRow.qml", "Views/SettingCombo.qml", "Views/SettingPill.qml", "Views/SettingSlider.qml", "Views/PeripheralRow.qml"}) {
        const QString source = loadSource(file);
        expectContains(source, QStringLiteral("property bool parentLocked: false"));
        expectContains(source, QStringLiteral("parentLocked"));
        EXPECT_TRUE(source.contains(QStringLiteral("enabled: ")))
            << file << " must disable itself when parentLocked";
    }

    const QString dashboard = loadSource("Views/Dashboard.qml");
    const QRegularExpression uses(QStringLiteral("parentLocked: entitlement\\.locked\\.([A-Za-z]+)"));
    auto it = uses.globalMatch(dashboard);
    int peripheral = 0;
    while(it.hasNext()) {
        const QString id = it.next().captured(1);
        EXPECT_EQ(id, QStringLiteral("peripheralBattery")) << "Unknown feature id in Dashboard.qml: " << id.toStdString();
        if(id == QStringLiteral("peripheralBattery"))
            ++peripheral;
    }
    // Peripheral flyout: 5 event toggles + position + monitor + duration.
    // Peripheral widget: accent + 2 device lists + wired toggle.
    EXPECT_EQ(peripheral, 12);
}

TEST(QmlContractTest, UpgradeCardIsClickableAndOwnedByTheDashboard) {
    const QString card = loadSource("Views/UpgradeCard.qml");
    expectContains(card, QStringLiteral("visible: entitlement.gatingEnabled && !entitlement.isPro"));
    expectContains(card, QStringLiteral("entitlement.purchase(card.ownerWindow)"));
    expectContains(card, QStringLiteral("enabled: card.clickable"));
    expectContains(card, QStringLiteral("entitlement.trialDaysLeft"));
    expectContains(card, QStringLiteral("entitlement.price"));
    expectContains(card, QStringLiteral("function onPurchaseFinished(ok, statusId, storeId)"));
    expectContains(card, QStringLiteral("storeId === entitlement.proAddOnStoreId"));
    for(const char* status : {"succeeded", "alreadyPurchased", "notPurchased", "networkError", "unavailable",
                              "notConfigured", "busy"})
        expectContains(card, QStringLiteral("case \"%1\"").arg(QLatin1String(status)));
    // A buyer the Store has not recognised yet can ask for a licence check by hand.
    expectContains(card, QStringLiteral("entitlement.refresh()"));
    expectContains(card, QStringLiteral("readonly property bool canCheckLicense: entitlement.storeAvailable"));
    expectContains(card, QStringLiteral("if(!card.checkingLicense || entitlement.refreshing)"));
    expectContains(card, QStringLiteral("onClicked: card.checkLicense()"));
    // The link sits above the card-wide purchase MouseArea.
    expectContains(card, QStringLiteral("        z: 1"));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("UpgradeCard {"));
    expectContains(dashboard, QStringLiteral("ownerWindow: dash"));
}

TEST(QmlContractTest, SupportPageFollowsTheInstallKindAndStorePolicy) {
    const QString page = loadSource("Views/SupportPage.qml");
    expectContains(page, QStringLiteral("visible: donate.showDirect"));
    expectContains(page, QStringLiteral("visible: donate.hasPage"));
    expectContains(page, QStringLiteral("source: donate.upiQrSource"));
    expectContains(page, QStringLiteral("onClicked: donate.openPage()"));
    expectContains(page, QStringLiteral("page.copy(donate.upiId)"));
    expectContains(page, QStringLiteral("Microsoft is not the fundraiser or sponsor"));
    expectContains(page, QStringLiteral("Donations are voluntary and unlock nothing."));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("\"key\": \"support\""));
    expectContains(dashboard, QStringLiteral("SupportPage {"));
    expectContains(dashboard, QStringLiteral("visible: dash.currentIndex === 5 && donate.available"));
    expectContains(dashboard, QStringLiteral("visible: dash.currentIndex === 6"));
}

TEST(QmlContractTest, WhatsNewShowsOnceAfterAnUpdate) {
    const QString app = loadSource("Views/App.qml");
    expectContains(app, QStringLiteral("property WhatsNewDialog whatsNewDialog"));
    expectContains(app, QStringLiteral("else if(whatsNew.pending)"));
    expectContains(app, QStringLiteral("function onShowRequested()"));

    const QString dialog = loadSource("Views/WhatsNewDialog.qml");
    expectContains(dialog, QStringLiteral("onClosing: whatsNew.markSeen()"));
    expectContains(dialog, QStringLiteral("text: whatsNew.body"));
    expectContains(dialog, QStringLiteral("textFormat: Text.MarkdownText"));
    expectContains(dialog, QStringLiteral("updateChecker.openReleasePage()"));

    const QString dashboard = loadSource("Views/Dashboard.qml");
    expectContains(dashboard, QStringLiteral("onClicked: whatsNew.requestShow()"));
}
