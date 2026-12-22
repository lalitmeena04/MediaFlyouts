#include <gtest/gtest.h>

#include <cmath>

#include <QColor>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>

#include "Settings.h"
#include "NowPlaying.h"
#include "TestSupport/IsolatedSettings.h"
#include "ThemeController.h"

namespace {
class ThemeControllerTest : public ::testing::Test {
    protected:
        void SetUp() override {
            mftest::clearUserSettings();
        }
};
} // namespace

TEST_F(ThemeControllerTest, DarkPalette) {
    Settings s;
    s.setAppTheme(2); // force dark
    ThemeController t(&s);
    EXPECT_TRUE(t.dark());
    EXPECT_EQ(t.window(), QColor("#1B1B1B"));
    EXPECT_EQ(t.accent(), QColor("#FFFFFF"));
    EXPECT_EQ(t.textPrimary(), QColor("#FFFFFF"));
    EXPECT_EQ(t.card(), QColor("#232323"));
}

TEST_F(ThemeControllerTest, LightPalette) {
    Settings s;
    s.setAppTheme(1); // force light
    ThemeController t(&s);
    EXPECT_FALSE(t.dark());
    EXPECT_EQ(t.window(), QColor("#F3F3F3"));
    EXPECT_EQ(t.accent(), QColor("#000000"));
    EXPECT_EQ(t.textPrimary(), QColor("#1A1A1A"));
    EXPECT_EQ(t.card(), QColor("#FFFFFF"));
}

TEST_F(ThemeControllerTest, EmitsChangedWhenModeFlips) {
    Settings s;
    s.setAppTheme(1); // light
    ThemeController t(&s);
    ASSERT_FALSE(t.dark());

    QSignalSpy spy(&t, &ThemeController::changed);
    s.setAppTheme(2); // -> dark
    EXPECT_TRUE(t.dark());
    EXPECT_GE(spy.count(), 1);
}

TEST_F(ThemeControllerTest, CustomAccentOverridesDefault) {
    Settings s;
    s.setAppTheme(2); // dark default accent
    ThemeController t(&s);
    EXPECT_EQ(t.accent(), QColor("#FFFFFF"));
    s.setAccentMode(2);
    s.setCustomAccent(QStringLiteral("#FF8800"));
    EXPECT_EQ(t.accent(), QColor("#FF8800"));
}

TEST_F(ThemeControllerTest, AccentTextContrastsWithLightAndDarkAccents) {
    Settings s;
    s.setAccentMode(2);
    ThemeController t(&s);
    s.setCustomAccent(QStringLiteral("#102040"));
    EXPECT_EQ(t.accentText(), QColor(Qt::white));
    s.setCustomAccent(QStringLiteral("#F0E040"));
    EXPECT_EQ(t.accentText(), QColor(Qt::black));
    s.setCustomAccent(QStringLiteral("#808080"));
    EXPECT_EQ(t.accentText(), QColor(Qt::black));
    s.setCustomAccent(QStringLiteral("#707070"));
    EXPECT_EQ(t.accentText(), QColor(Qt::white));
}

TEST_F(ThemeControllerTest, ControlAccentStaysVisibleAndTextRemainsReadable) {
    Settings s;
    s.setAccentMode(2);
    ThemeController t(&s);
    const auto luminance = [](const QColor& color) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
    };
    const auto contrast = [&](const QColor& a, const QColor& b) {
        const double first = luminance(a);
        const double second = luminance(b);
        return (qMax(first, second) + 0.05) / (qMin(first, second) + 0.05);
    };
    for(int mode : {1, 2}) {
        s.setAppTheme(mode);
        for(const char* value : {"#000000", "#FFFFFF", "#1C262B", "#FF0000", "#1450DD", "#F0E040"}) {
            s.setCustomAccent(QString::fromLatin1(value));
            const QColor control = t.accentControl();
            EXPECT_GE(contrast(control, t.card()), 3.0) << value;
            EXPECT_GE(contrast(control, t.dark() ? t.track() : t.sidebar()), 3.0) << value;
            EXPECT_GE(contrast(control, t.accentControlText()), 4.5) << value;
        }
    }
    s.setAppTheme(2);
    s.setCustomAccent(QStringLiteral("#F0E040"));
    EXPECT_EQ(t.accentControl(), QColor("#F0E040"));
}

TEST_F(ThemeControllerTest, AccentBadgeFollowsAccentAndHasReadableText) {
    Settings s;
    s.setAccentMode(2);
    ThemeController t(&s);
    const auto luminance = [](const QColor& color) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
    };
    for(int mode : {1, 2}) {
        s.setAppTheme(mode);
        QColor previous;
        for(const char* value : {"#000000", "#FFFFFF", "#EE3060", "#1450DD"}) {
            s.setCustomAccent(QString::fromLatin1(value));
            const QColor badge = t.accentBadge();
            if(previous.isValid())
                EXPECT_NE(badge, previous);
            previous = badge;
            const double a = luminance(badge);
            const double b = luminance(t.accentSoft());
            EXPECT_GE((qMax(a, b) + 0.05) / (qMin(a, b) + 0.05), 4.5) << value;
        }
    }
}

TEST_F(ThemeControllerTest, SystemAccentAppliesWhenMatchingSystem) {
    Settings s;
    s.setAccentMode(1); // match system
    ThemeController t(&s);
    t.setSystemAccent(QColor("#123456"));
    EXPECT_EQ(t.accent(), QColor("#123456"));
}

TEST_F(ThemeControllerTest, AlbumArtAccentOverridesThemeAccentWhenEnabled) {
    Settings s;
    NowPlaying nowPlaying;
    ThemeController t(&s, &nowPlaying);
    s.setAccentFromArt(true);

    QImage art(8, 8, QImage::Format_ARGB32);
    art.fill(Qt::red);
    nowPlaying.applyArt(art);

    EXPECT_EQ(t.accent(), nowPlaying.artAccent());
}

TEST_F(ThemeControllerTest, AlbumArtAccentIgnoredAppWideWhenSubOptionOff) {
    Settings s;
    NowPlaying nowPlaying;
    s.setAppTheme(2); // dark default accent
    ThemeController t(&s, &nowPlaying);
    s.setAccentFromArt(true);
    s.setAccentFromArtAppWide(false);

    QImage art(8, 8, QImage::Format_ARGB32);
    art.fill(Qt::red);
    nowPlaying.applyArt(art);

    EXPECT_EQ(t.accent(), QColor("#FFFFFF"));
}
