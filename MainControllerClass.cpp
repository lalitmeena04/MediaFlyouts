#include "MainControllerClass.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QSysInfo>

#include "AlbumArtProvider.h"
#include "AppIcon.h"
#include "AppRestarter.h"
#include "AppTranslator.h"
#include "BrowserArtworkBridge.h"
#include "BrowserIntegration.h"
#include "Capabilities.h"
#include "DiscordVoiceController.h"
#include "Donation.h"
#include "DonationController.h"
#include "EntitlementController.h"
#include "EntitlementStore.h"
#include "ErrorReporter.h"
#include "FlyoutPlacement.h"
#include "InstallSource.h"
#include "Logging.h"
#include "MonitorMapper.h"
#include "MediaSourceRouter.h"
#include "NowPlaying.h"
#include "ProBuildConfig.h"
#include "ProGate.h"
#include "QmlLogger.h"
#include "QrCode.h"
#include "Settings.h"
#include "SingleInstance.h"
#include "SwipeDetector.h"
#include "ThemeController.h"
#include "TrayController.h"
#include "UpdateChecker.h"
#include "UserGuide.h"
#include "Version.h"
#include "WhatsNewController.h"
#include "WindowScaleRefresher.h"

namespace {

template<typename Source>
void bindCapability(Source* source, void (Capabilities::*setAvailable)(bool), Capabilities* capabilities) {
    const auto update = [source, setAvailable, capabilities] {
        (capabilities->*setAvailable)(source->available());
    };
    update();
    QObject::connect(source, &Source::availabilityChanged, capabilities, update);
}

} // namespace

#ifdef Q_OS_WIN
#include "AccentWatcher.h"
#include "AudioCapture.h"
#include "BatteryStatusController.h"
#include "FullscreenDetector.h"
#include "GlobalShortcutController.h"
#include "LockKeysController.h"
#include "MediaKeyController.h"
#include "NativeFlyoutSuppressor.h"
#include "PeripheralAlerts.h"
#include "PowerStatusController.h"
#include "StartupController.h"
#include "StoreLicensing.h"
#include "TaskbarBackdrop.h"
#include "TaskbarInfo.h"
#include "VolumeController.h"
#include "VolumeMixer.h"
#include "WindowEffects.h"
#include "WinMediaProvider.h"
#endif

MainControllerClass::MainControllerClass(QApplication& app) : m_app(app) {
    QElapsedTimer startupTimer;
    startupTimer.start();

    m_app.setQuitOnLastWindowClosed(false);
    QApplication::setApplicationName(QStringLiteral("MediaFlyouts"));
    QApplication::setOrganizationName(QStringLiteral("MediaFlyouts"));
    QApplication::setApplicationVersion(QStringLiteral(MEDIAFLYOUTS_VERSION));

    const QString logFile = mf::initLogging();
    LOG_INFO("==== MediaFlyouts {} starting ====", MEDIAFLYOUTS_VERSION);
    LOG_INFO("log file: {}", logFile.toStdString());
    LOG_INFO("os: {} ({}), qt {}", QSysInfo::prettyProductName().toStdString(), QSysInfo::kernelVersion().toStdString(),
             qVersion());
    // Every QML Window inherits this icon for its frame and taskbar button.
    m_appIconResource = mf::kAppIconResource;
    QApplication::setWindowIcon(mf::loadAppIcon(m_appIconResource));

    // A restarted instance must not hand over to the instance it replaces.
    AppRestarter::waitForPredecessor(QCoreApplication::arguments());
    m_instance = std::make_unique<SingleInstance>(QStringLiteral("MediaFlyouts.singleInstance"));
    if(!m_instance->isPrimary())
        return;
    m_primary = true;

    loadIconFont();
    LOG_INFO("startup: icon font loaded at {} ms", startupTimer.elapsed());
    buildCoreSubsystems();
    LOG_INFO("startup: core subsystems built at {} ms", startupTimer.elapsed());
#ifdef Q_OS_WIN
    buildPlatformSubsystems();
    LOG_INFO("startup: platform subsystems built at {} ms", startupTimer.elapsed());
#endif
    // After the platform gateway exists, so the first Store refresh runs at startup.
    m_entitlement->start();
    LOG_INFO("startup: entitlement started at {} ms", startupTimer.elapsed());
    registerContextProperties();
    m_engine->loadFromModule("MediaFlyouts", "App");
    LOG_INFO("startup: QML module loaded at {} ms", startupTimer.elapsed());
}

MainControllerClass::~MainControllerClass() = default;

int MainControllerClass::run() {
    if(!m_primary)
        return 0;
    if(m_engine->rootObjects().isEmpty())
        return -1;

    m_tray->show();
    const int code = m_app.exec();
    LOG_INFO("==== MediaFlyouts exiting (code {}) ====", code);
    mf::flushLogging();
    return code;
}

void MainControllerClass::loadIconFont() {
    const int fontId = QFontDatabase::addApplicationFont(
        QStringLiteral(":/qt/qml/MediaFlyouts/assets/fonts/FluentSystemIcons-Filled.ttf"));
    const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
    m_iconFamily = families.isEmpty() ? QString() : families.first();
}

void MainControllerClass::buildCoreSubsystems() {
    m_nowPlaying = std::make_unique<NowPlaying>();
    m_browserArtwork = std::make_unique<BrowserArtworkBridge>();
    QObject::connect(m_browserArtwork.get(), &BrowserArtworkBridge::artworkReceived, m_nowPlaying.get(),
                     &NowPlaying::applyBrowserArtwork);
    QObject::connect(m_browserArtwork.get(), &BrowserArtworkBridge::browserDisconnected, m_nowPlaying.get(),
                     &NowPlaying::clearBrowserArtwork);
    QObject::connect(m_nowPlaying.get(), &NowPlaying::pauseAllBrowsersRequested, m_browserArtwork.get(),
                     &BrowserArtworkBridge::pauseAllBrowserTabs);
    // Muted browser playback has no system media session. The router adds it as one more source.
    m_mediaRouter = std::make_unique<MediaSourceRouter>();
    m_mediaRouter->setBrowserController(m_browserArtwork.get());
    m_nowPlaying->setController(m_mediaRouter.get());
    QObject::connect(m_mediaRouter.get(), &MediaSourceRouter::trackChanged, m_nowPlaying.get(),
                     &NowPlaying::applyTrack);
    QObject::connect(m_mediaRouter.get(), &MediaSourceRouter::artChanged, m_nowPlaying.get(), &NowPlaying::applyArt);
    QObject::connect(m_mediaRouter.get(), &MediaSourceRouter::sessionsChanged, m_nowPlaying.get(),
                     &NowPlaying::noteSessionsChanged);
    QObject::connect(m_browserArtwork.get(), &BrowserArtworkBridge::mediaChanged, m_mediaRouter.get(),
                     &MediaSourceRouter::applyBrowserMedia);
    QObject::connect(m_browserArtwork.get(), &BrowserArtworkBridge::mediaCleared, m_mediaRouter.get(),
                     &MediaSourceRouter::clearBrowserMedia);
    m_browserArtwork->start();
    m_browserIntegration = std::make_unique<BrowserIntegration>();
    m_settings = std::make_unique<Settings>();
    // Translations go in before any UI text is built.
    m_translator = std::make_unique<AppTranslator>();
    m_translator->apply(m_settings->language());
    QObject::connect(m_settings.get(), &Settings::changed, m_translator.get(),
                     [this] { m_translator->apply(m_settings->language()); });
    m_monitors = std::make_unique<MonitorMapper>();
    m_monitors->count();
    m_settings->setMonitorMapper(m_monitors.get());
    m_placement = std::make_unique<FlyoutPlacement>(m_settings.get(), m_monitors.get());
    // First listener on monitors.changed. Sizes are right before QML re-places windows.
    m_scaleRefresher = std::make_unique<WindowScaleRefresher>(m_monitors.get());
    m_swipe = std::make_unique<SwipeDetector>();
    m_theme = std::make_unique<ThemeController>(m_settings.get(), m_nowPlaying.get());
    m_updateChecker = std::make_unique<UpdateChecker>();
    m_capabilities = std::make_unique<Capabilities>();
    m_errorReporter = std::make_unique<ErrorReporter>(m_settings.get(), m_capabilities.get());
    m_restarter = std::make_unique<AppRestarter>(m_errorReporter.get());
    m_entitlement = std::make_unique<EntitlementController>(mf::detectInstallKind(), mf::proBuildConfig(),
                                                            std::make_unique<mf::EntitlementStore>());
    m_proGate = std::make_unique<ProGate>(m_settings.get(), m_entitlement.get());
    m_discordVoice = std::make_unique<DiscordVoiceController>();
    m_discordVoice->setEnabled(m_proGate->discordVoiceChannelEnabled());
    QObject::connect(m_proGate.get(), &ProGate::changed, m_discordVoice.get(),
                     [this] { m_discordVoice->setEnabled(m_proGate->discordVoiceChannelEnabled()); });
    m_donation = std::make_unique<DonationController>(mf::donationConfig(), m_entitlement->installKind());
    m_whatsNew = std::make_unique<WhatsNewController>(m_settings.get());
    m_whatsNew->start();

    m_engine = std::make_unique<QQmlApplicationEngine>();
    m_translator->setEngine(m_engine.get());
    m_qmlLog = std::make_unique<QmlLogger>();

    m_artProvider = new AlbumArtProvider();
    m_engine->addImageProvider(QStringLiteral("albumart"), m_artProvider);
    m_engine->addImageProvider(QStringLiteral("qr"), new QrImageProvider());
    m_nowPlaying->setArtProvider(m_artProvider);

    m_tray = std::make_unique<TrayController>(m_iconFamily, m_settings.get());
#ifdef Q_OS_WIN
    m_tray->initializeNotifications();
#endif
    m_tray->trackCapabilities(m_capabilities.get());
    QObject::connect(m_translator.get(), &AppTranslator::languageChanged, m_tray.get(), &TrayController::retranslate);
    // The shell does not always re-query the icon after a DPI change.
    QObject::connect(m_monitors.get(), &MonitorMapper::changed, m_tray.get(), &TrayController::refreshIcon);
    // Pro licence holders see the Pro mark of their chosen style in the tray
    // and on window frames. Re-applied only when the resource changes.
    const auto applyAppIcon = [this] {
        const QString resource = mf::appIconResource(m_entitlement->licensed(), m_settings->proIconStyle());
        if(resource == m_appIconResource)
            return;
        m_appIconResource = resource;
        m_tray->setIconResource(resource);
        QApplication::setWindowIcon(mf::loadAppIcon(resource));
    };
    QObject::connect(m_entitlement.get(), &EntitlementController::changed, m_tray.get(), applyAppIcon);
    QObject::connect(m_settings.get(), &Settings::changed, m_tray.get(), applyAppIcon);
    QObject::connect(m_updateChecker.get(), &UpdateChecker::installStarted, &m_app, &QApplication::quit);
}

#ifdef Q_OS_WIN
void MainControllerClass::buildPlatformSubsystems() {
    m_storeLicensing = std::make_unique<StoreLicensing>(mf::proBuildConfig().proAddOnStoreId);
    m_entitlement->setGateway(m_storeLicensing.get());

    m_provider = std::make_unique<WinMediaProvider>();
    m_mediaRouter->setSystemController(m_provider.get());
    QObject::connect(m_provider.get(), &WinMediaProvider::trackChanged, m_mediaRouter.get(),
                     &MediaSourceRouter::applySystemTrack);
    QObject::connect(m_provider.get(), &WinMediaProvider::artChanged, m_mediaRouter.get(),
                     &MediaSourceRouter::applySystemArt);
    QObject::connect(m_provider.get(), &WinMediaProvider::sessionsChanged, m_mediaRouter.get(),
                     &MediaSourceRouter::sessionsChanged);
    m_provider->start();
    bindCapability(m_provider.get(), &Capabilities::setMediaSessionAvailable, m_capabilities.get());

    m_volumeController = std::make_unique<VolumeController>();
    m_volumeController->start();
    bindCapability(m_volumeController.get(), &Capabilities::setAudioAvailable, m_capabilities.get());

    m_nativeSuppressor = std::make_unique<NativeFlyoutSuppressor>();
    if(m_settings->overrideNativeOsd() && m_settings->onboardingCompleted() && !m_settings->focusMode())
        m_nativeSuppressor->start();

    m_fullscreen = std::make_unique<FullscreenDetector>(m_monitors.get());
    QObject::connect(m_volumeController.get(), &VolumeController::volumeChangedExternally, m_nativeSuppressor.get(),
                     [this] {
                         if(m_settings->overrideNativeOsd() && m_settings->onboardingCompleted()
                            && !m_settings->focusMode()
                            && !m_fullscreen->shouldBlock(m_settings->disableOnFullscreen(),
                                                          m_settings->effectiveFlyoutMonitor(
                                                              m_settings->effectiveFlyoutPosition(
                                                                  m_settings->volumeFlyoutPosition()),
                                                              m_settings->volumeFlyoutMonitor())))
                             m_nativeSuppressor->arm();
                     });
    QObject::connect(m_settings.get(), &Settings::changed, m_nativeSuppressor.get(), [this] {
        if(m_settings->overrideNativeOsd() && m_settings->onboardingCompleted() && !m_settings->focusMode())
            m_nativeSuppressor->arm();
        else
            m_nativeSuppressor->restore();
    });

    m_lockKeys = std::make_unique<LockKeysController>();
    m_lockKeys->start();
    bindCapability(m_lockKeys.get(), &Capabilities::setLockKeysAvailable, m_capabilities.get());

    m_startup = std::make_unique<StartupController>();
    m_startup->setEnabled(m_settings->launchOnStartup());
    QObject::connect(m_settings.get(), &Settings::changed, m_startup.get(),
                     [this] { m_startup->setEnabled(m_settings->launchOnStartup()); });

    m_taskbar = std::make_unique<TaskbarInfo>(m_monitors.get());
    m_taskbarBackdrop = std::make_unique<TaskbarBackdrop>();

    m_volumeMixer = std::make_unique<VolumeMixer>();

    m_audioCapture = std::make_unique<AudioCapture>(28);

    m_windowEffects = std::make_unique<WindowEffects>();

    m_accentWatcher = std::make_unique<AccentWatcher>();
    QObject::connect(m_accentWatcher.get(), &AccentWatcher::accentChanged, m_theme.get(),
                     &ThemeController::setSystemAccent);
    m_accentWatcher->start();
    m_theme->setSystemAccent(m_accentWatcher->accent());

    m_mediaKeys = std::make_unique<MediaKeyController>();
    m_mediaKeys->start();
    QObject::connect(m_mediaKeys.get(), &MediaKeyController::mediaKeyPressed, m_nowPlaying.get(),
                     &NowPlaying::noteMediaKey);
    QObject::connect(m_mediaKeys.get(), &MediaKeyController::volumeKeyPressed, m_volumeController.get(),
                     &VolumeController::handleVolumeKey);
    bindCapability(m_mediaKeys.get(), &Capabilities::setMediaKeysAvailable, m_capabilities.get());

    m_globalShortcuts = std::make_unique<GlobalShortcutController>(m_settings.get());
    QObject::connect(m_globalShortcuts.get(), &GlobalShortcutController::actionTriggered, m_globalShortcuts.get(),
                     [this](const QString& action) {
                         if(action == QStringLiteral("playPause"))
                             m_nowPlaying->playPause();
                         else if(action == QStringLiteral("next"))
                             m_nowPlaying->next();
                         else if(action == QStringLiteral("toggleMute"))
                             m_volumeController->toggleMute();
                     });

    m_batteryStatus = std::make_unique<BatteryStatusController>();

    m_peripheralAlerts = std::make_unique<PeripheralAlerts>(m_batteryStatus.get());

    QObject::connect(m_peripheralAlerts.get(), &PeripheralAlerts::lowBattery, m_tray.get(),
                     [this](const QString& device, int percent, bool veryLow) {
                         if(!m_proGate->peripheralLowBatteryToast() || !m_settings->onboardingCompleted()
                            || m_settings->focusMode())
                             return;
                         if(!m_settings->peripheralSelected(device))
                             return;
                         m_tray->notify(veryLow ? TrayController::tr("Peripheral battery very low")
                                                : TrayController::tr("Peripheral battery low"),
                                        TrayController::tr("%1 is at %2%")
                                            .arg(m_settings->peripheralDisplayName(device))
                                            .arg(percent));
                     });

    m_powerStatus = std::make_unique<PowerStatusController>();
    m_powerStatus->start();
    bindCapability(m_powerStatus.get(), &Capabilities::setChargerAvailable, m_capabilities.get());
}
#endif

void MainControllerClass::registerContextProperties() {
    QQmlContext* ctx = m_engine->rootContext();
    ctx->setContextProperty("userGuideText", mf::userGuideText());
    ctx->setContextProperty("log", m_qmlLog.get());
    ctx->setContextProperty("nowPlaying", m_nowPlaying.get());
    ctx->setContextProperty("discordVoice", m_discordVoice.get());
    ctx->setContextProperty("browserIntegration", m_browserIntegration.get());
    ctx->setContextProperty("settings", m_settings.get());
    ctx->setContextProperty("capabilities", m_capabilities.get());
    ctx->setContextProperty("entitlement", m_entitlement.get());
    ctx->setContextProperty("pro", m_proGate.get());
    ctx->setContextProperty("donate", m_donation.get());
    ctx->setContextProperty("whatsNew", m_whatsNew.get());
    ctx->setContextProperty("theme", m_theme.get());
    ctx->setContextProperty("updateChecker", m_updateChecker.get());
    ctx->setContextProperty("errorReporter", m_errorReporter.get());
    ctx->setContextProperty("restarter", m_restarter.get());
    ctx->setContextProperty("placement", m_placement.get());
    ctx->setContextProperty("swipe", m_swipe.get());
    ctx->setContextProperty("monitors", m_monitors.get());
    ctx->setContextProperty("instance", m_instance.get());
    ctx->setContextProperty("tray", m_tray.get());
    ctx->setContextProperty("i18n", m_translator.get());
#ifdef Q_OS_WIN
    ctx->setContextProperty("globalShortcuts", m_globalShortcuts.get());
    ctx->setContextProperty("volumeController", m_volumeController.get());
    ctx->setContextProperty("fullscreen", m_fullscreen.get());
    ctx->setContextProperty("lockKeys", m_lockKeys.get());
    ctx->setContextProperty("taskbar", m_taskbar.get());
    ctx->setContextProperty("taskbarBackdrop", m_taskbarBackdrop.get());
    ctx->setContextProperty("volumeMixer", m_volumeMixer.get());
    ctx->setContextProperty("audioCapture", m_audioCapture.get());
    ctx->setContextProperty("windowEffects", m_windowEffects.get());
    ctx->setContextProperty("batteryStatus", m_batteryStatus.get());
    ctx->setContextProperty("peripheralAlerts", m_peripheralAlerts.get());
    ctx->setContextProperty("powerStatus", m_powerStatus.get());
#endif
}
