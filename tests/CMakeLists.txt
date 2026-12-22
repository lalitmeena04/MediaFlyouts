# --- Cross-platform app classes the tests exercise (compiled into a helper lib) ---
qt_add_library(mediaflyout_testlib STATIC
    ${CMAKE_SOURCE_DIR}/Controllers/NowPlaying.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/NowPlaying.h
    ${CMAKE_SOURCE_DIR}/Controllers/MonitorMapper.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/MonitorMapper.h
    ${CMAKE_SOURCE_DIR}/Controllers/QmlLogger.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/QmlLogger.h
    ${CMAKE_SOURCE_DIR}/Controllers/BrowserArtworkBridge.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/BrowserArtworkBridge.h
    ${CMAKE_SOURCE_DIR}/Controllers/MediaSourceRouter.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/MediaSourceRouter.h
    ${CMAKE_SOURCE_DIR}/Controllers/BrowserArtworkImage.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/BrowserArtworkImage.h
    ${CMAKE_SOURCE_DIR}/Controllers/BrowserIntegration.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/BrowserIntegration.h
    ${CMAKE_SOURCE_DIR}/Controllers/ThemeController.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/ThemeController.h
    ${CMAKE_SOURCE_DIR}/Controllers/DiscordVoiceController.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/DiscordVoiceController.h
    ${CMAKE_SOURCE_DIR}/Controllers/UpdateChecker.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/UpdateChecker.h
    ${CMAKE_SOURCE_DIR}/Controllers/ErrorReporter.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/ErrorReporter.h
    ${CMAKE_SOURCE_DIR}/Controllers/AppRestarter.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/AppRestarter.h
    ${CMAKE_SOURCE_DIR}/Controllers/AppTranslator.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/AppTranslator.h
    ${CMAKE_SOURCE_DIR}/Controllers/DonationController.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/DonationController.h
    ${CMAKE_SOURCE_DIR}/Controllers/EntitlementController.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/EntitlementController.h
    ${CMAKE_SOURCE_DIR}/Controllers/ProGate.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/ProGate.h
    ${CMAKE_SOURCE_DIR}/Controllers/StoreGateway.h
    ${CMAKE_SOURCE_DIR}/Controllers/WhatsNewController.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/WhatsNewController.h
    ${CMAKE_SOURCE_DIR}/Controllers/TrayController.cpp
    ${CMAKE_SOURCE_DIR}/Controllers/TrayController.h
    ${CMAKE_SOURCE_DIR}/Model/AlbumArtProvider.cpp
    ${CMAKE_SOURCE_DIR}/Model/AlbumArtProvider.h
    ${CMAKE_SOURCE_DIR}/Model/QrCode.cpp
    ${CMAKE_SOURCE_DIR}/Model/QrCode.h
    ${CMAKE_SOURCE_DIR}/Model/Settings.cpp
    ${CMAKE_SOURCE_DIR}/Model/Settings.h
)
target_link_libraries(mediaflyout_testlib PUBLIC
    mediaflyout_core
    qrcodegen
    Qt6::Gui
    Qt6::Network
    Qt6::Quick
    Qt6::Widgets
)
if(WIN32)
    target_sources(mediaflyout_testlib PRIVATE
        ${CMAKE_SOURCE_DIR}/Controllers/WindowsNotifications.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/WindowsNotifications.h
    )
    # UpdateChecker uses Win32 shell and Store APIs.
    target_link_libraries(mediaflyout_testlib PUBLIC shell32 advapi32 WindowsApp.lib)
endif()
target_include_directories(mediaflyout_testlib PUBLIC
    ${CMAKE_SOURCE_DIR}/Model
    ${CMAKE_SOURCE_DIR}/Controllers
)

# --- GoogleTest / GMock: fetched, used for pure-logic and mocking ---
include(FetchContent)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.15.2
    GIT_SHALLOW    TRUE
)
# Match Qt dynamically-linked CRT on MSVC.
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# One GoogleTest executable aggregating every per-class test file.
add_executable(mediaflyout_gtest
    Controllers/ErrorReporterTest.cpp
    Controllers/AppRestarterTest.cpp
    Controllers/AppTranslatorTest.cpp
    Controllers/DonationControllerTest.cpp
    Controllers/EntitlementControllerTest.cpp
    Controllers/NowPlayingTest.cpp
    Controllers/BrowserArtworkBridgeTest.cpp
    Controllers/MediaSourceRouterTest.cpp
    Controllers/BrowserIntegrationTest.cpp
    Controllers/ProGateTest.cpp
    Controllers/ThemeControllerTest.cpp
    Model/DiscordRpcProtocolTest.cpp
    Controllers/UpdateCheckerTest.cpp
    Controllers/WhatsNewControllerTest.cpp
    gtest_main.cpp
    I18n/TranslationFilesTest.cpp
    Model/AlbumArtProviderTest.cpp
    Model/BackdropContrastTest.cpp
    Model/BatteryAlertPolicyTest.cpp
    Model/BatteryUtilsTest.cpp
    Model/BrowserArtworkTest.cpp
    Model/CapabilitiesTest.cpp
    Model/DonationTest.cpp
    Model/DualSenseProtocolTest.cpp
    Model/EntitlementStoreTest.cpp
    Model/EntitlementTest.cpp
    Model/FastPairProtocolTest.cpp
    Model/FftTest.cpp
    Model/FlyoutPositionerTest.cpp
    Model/HidppProtocolTest.cpp
    Model/InstallSourceTest.cpp
    Model/JabraGnpProtocolTest.cpp
    Model/LocalizationTest.cpp
    Model/PlaybackControllerTest.cpp
    Model/PowerAlertPolicyTest.cpp
    Model/ProBuildConfigTest.cpp
    Model/QrCodeTest.cpp
    Model/RazerProtocolTest.cpp
    Model/ReceiverProfilesTest.cpp
    Model/SessionSelectionTest.cpp
    Model/SettingsTest.cpp
    Model/SwipeRecognizerTest.cpp
    Model/TaskbarLayoutTest.cpp
    Model/TrackInfoTest.cpp
    Model/WhatsNewTest.cpp
    Model/UserGuideTest.cpp
    Model/WiredPeripheralRulesTest.cpp
    Model/WindowScalePolicyTest.cpp
    Packaging/IconAssetsTest.cpp
    Views/QmlContractTest.cpp
)
# Qt 6.8 needs the resource directory to resolve implicit QML imports.
get_target_property(mediaflyouts_qml_files MediaFlyouts QT_QML_MODULE_QML_FILES)
qt_add_resources(mediaflyout_gtest "test_qml"
    PREFIX "/qt/qml/MediaFlyouts"
    BASE "${CMAKE_SOURCE_DIR}"
    FILES ${mediaflyouts_qml_files}
)
target_link_libraries(mediaflyout_gtest PRIVATE
    mediaflyout_testlib
    Qt6::Test
    GTest::gtest
    GTest::gmock
)
target_compile_definitions(mediaflyout_gtest PRIVATE
    MEDIAFLYOUTS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    MEDIAFLYOUTS_QML_IMPORT_DIR="${CMAKE_BINARY_DIR}"
)
if(WIN32)
    target_compile_definitions(mediaflyout_gtest PRIVATE MEDIAFLYOUTS_BROWSER_HOST_PATH="$<TARGET_FILE:MediaFlyoutsBrowserHost>")
    add_dependencies(mediaflyout_gtest MediaFlyoutsBrowserHost)
endif()
target_include_directories(mediaflyout_gtest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME gtest_all COMMAND mediaflyout_gtest)

# Windows-only audio/DWM controllers get default-state smoke tests
if(WIN32)
    find_program(MEDIAFLYOUTS_POWERSHELL NAMES pwsh powershell REQUIRED)
    add_test(NAME RunScriptTest COMMAND "${MEDIAFLYOUTS_POWERSHELL}" -NoProfile -NonInteractive
        -File "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/RunScriptTest.ps1" -RepositoryRoot "${CMAKE_SOURCE_DIR}")
    target_sources(mediaflyout_gtest PRIVATE
        ${CMAKE_SOURCE_DIR}/Controllers/GlobalShortcutController.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/GlobalShortcutController.h
        ${CMAKE_SOURCE_DIR}/Controllers/AudioCapture.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/BluetoothClassicBatteryProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/BluetoothLeBatteryProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/DevNodeHelpers.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/FastPairBatteryProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/GameControllerBatteryProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/HidCollections.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/JabraBatteryProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/LogitechBatteryProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/PlayStationControllerBatteryProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/RazerBatteryProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/WiredPeripheralProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryProviders/WirelessReceiverProvider.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BatteryStatusController.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/BluetoothConnectionWatcher.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/HidChangeWatcher.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/PeripheralAlerts.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/PowerStatusController.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/StoreLicensing.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/TaskbarBackdrop.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/TaskbarInfo.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/VolumeMixer.cpp
        ${CMAKE_SOURCE_DIR}/Controllers/WindowEffects.cpp
        Controllers/BatteryStatusControllerTest.cpp
        Controllers/DevNodeHelpersTest.cpp
        Controllers/GlobalShortcutControllerTest.cpp
        Controllers/HidCollectionsTest.cpp
        Controllers/MonitorMapperTest.cpp
        Controllers/PeripheralAlertsTest.cpp
        Controllers/Win32ControllersTest.cpp
        Controllers/WirelessReceiverProviderTest.cpp
        Packaging/MsixManifestTest.cpp
    )
    target_compile_definitions(mediaflyout_gtest PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(mediaflyout_gtest PRIVATE
        WindowsApp.lib
        dwmapi.lib
        gdi32.lib
        user32.lib
        cfgmgr32.lib
        Bthprops.lib
        hid.lib
        setupapi.lib
        ws2_32.lib
        ole32.lib
        oleaut32.lib
        uiautomationcore.lib
    )
endif()

# --- Qt Test: one executable per class (each file has its own QTEST_GUILESS_MAIN) ---
set(qt_test_sources
    Controllers/NowPlayingQtTest.cpp
    Controllers/TrayControllerQtTest.cpp
    Model/AlbumArtProviderQtTest.cpp
    Model/FlyoutPositionerQtTest.cpp
    Model/PlaybackControllerQtTest.cpp
    Model/SettingsQtTest.cpp
    Model/TrackInfoQtTest.cpp
)
set(qt_test_names "")
foreach(src IN LISTS qt_test_sources)
    get_filename_component(name ${src} NAME_WE)
    qt_add_executable(${name} ${src})
    target_link_libraries(${name} PRIVATE Qt6::Test mediaflyout_testlib)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${name} COMMAND ${name})
    list(APPEND qt_test_names ${name})
endforeach()

# Qt DLLs live in bin dir. Prepend it to PATH for test executables.
set_tests_properties(gtest_all ${qt_test_names} PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

