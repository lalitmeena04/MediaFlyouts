#include "ThemeController.h"

#include <cmath>

#include <QGuiApplication>
#include <QStyleHints>

#include "NowPlaying.h"
#include "Settings.h"

namespace {
double luminance(const QColor& color) {
    const auto linear = [](double channel) {
        return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
}

QColor mix(const QColor& from, const QColor& to, double amount) {
    return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * amount,
                            from.greenF() + (to.greenF() - from.greenF()) * amount,
                            from.blueF() + (to.blueF() - from.blueF()) * amount);
}

double contrast(const QColor& first, const QColor& second) {
    const double a = luminance(first);
    const double b = luminance(second);
    return (qMax(a, b) + 0.05) / (qMin(a, b) + 0.05);
}
} // namespace

ThemeController::ThemeController(Settings* settings, NowPlaying* nowPlaying, QObject* parent)
    : QObject(parent), m_settings(settings), m_nowPlaying(nowPlaying) {
    m_dark = computeDark();
    if(m_settings)
        connect(m_settings, &Settings::changed, this, &ThemeController::refresh);
    if(m_nowPlaying)
        connect(m_nowPlaying, &NowPlaying::changed, this, &ThemeController::changed);
    if(const QStyleHints* hints = QGuiApplication::styleHints())
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) { refresh(); });
}

bool ThemeController::computeDark() const {
    const int mode = m_settings ? m_settings->appTheme() : 0;
    if(mode == 1)
        return false;
    if(mode == 2)
        return true;
    if(const QStyleHints* hints = QGuiApplication::styleHints())
        return hints->colorScheme() != Qt::ColorScheme::Light;
    return true;
}

void ThemeController::refresh() {
    m_dark = computeDark();
    // Accent can depend on settings. Always notify.
    emit changed();
}

void ThemeController::setSystemAccent(const QColor& color) {
    if(m_systemAccent == color)
        return;
    m_systemAccent = color;
    emit changed();
}

bool ThemeController::dark() const {
    return m_dark;
}

QColor ThemeController::window() const {
    return m_dark ? QColor("#1B1B1B") : QColor("#F3F3F3");
}
QColor ThemeController::sidebar() const {
    return m_dark ? QColor("#151515") : QColor("#E8E8E8");
}
QColor ThemeController::card() const {
    return m_dark ? QColor("#232323") : QColor("#FFFFFF");
}
QColor ThemeController::cardHover() const {
    return m_dark ? QColor("#2A2A2A") : QColor("#ECECEC");
}
QColor ThemeController::border() const {
    return m_dark ? QColor("#2E2E2E") : QColor("#D8D8D8");
}
QColor ThemeController::flyout() const {
    return m_dark ? QColor("#EE1E1E1E") : QColor("#EEF3F3F3");
}
QColor ThemeController::flyoutBorder() const {
    return m_dark ? QColor("#22FFFFFF") : QColor("#22000000");
}
QColor ThemeController::textPrimary() const {
    return m_dark ? QColor("#FFFFFF") : QColor("#1A1A1A");
}
QColor ThemeController::textSecondary() const {
    return m_dark ? QColor("#B8B8B8") : QColor("#404040");
}
QColor ThemeController::textTertiary() const {
    return m_dark ? QColor("#9AA0A6") : QColor("#606060");
}
QColor ThemeController::textMuted() const {
    return m_dark ? QColor("#7A7A7A") : QColor("#8A8A8A");
}
QColor ThemeController::accent() const {
    if(m_settings && m_settings->accentFromArt() && m_settings->accentFromArtAppWide() && m_nowPlaying
       && m_nowPlaying->hasArt())
        return m_nowPlaying->artAccent();
    const int mode = m_settings ? m_settings->accentMode() : 0;
    if(mode == 1 && m_systemAccent.isValid())
        return m_systemAccent;
    if(mode == 2 && m_settings) {
        const QColor custom(m_settings->customAccent());
        if(custom.isValid())
            return custom;
    }
    return m_dark ? QColor("#FFFFFF") : QColor("#000000");
}
QColor ThemeController::accentText() const {
    return luminance(accent()) > 0.179 ? QColor(Qt::black) : QColor(Qt::white);
}
QColor ThemeController::accentControl() const {
    const QColor color = accent();
    const QColor capsule = m_dark ? track() : sidebar();
    for(int step = 0; step <= 100; ++step) {
        const QColor candidate = mix(color, textPrimary(), step / 100.0);
        if(contrast(candidate, card()) >= 3.0 && contrast(candidate, capsule) >= 3.0)
            return candidate;
    }
    return textPrimary();
}
QColor ThemeController::accentControlText() const {
    return luminance(accentControl()) > 0.179 ? QColor(Qt::black) : QColor(Qt::white);
}
QColor ThemeController::accentSoft() const {
    const QColor color = accent();
    const double background = luminance(accentBadge());
    for(int step = 0; step <= 20; ++step) {
        const QColor candidate = mix(color, textPrimary(), step / 20.0);
        const double foreground = luminance(candidate);
        const double lighter = qMax(foreground, background);
        const double darker = qMin(foreground, background);
        if((lighter + 0.05) / (darker + 0.05) >= 4.5)
            return candidate;
    }
    return textPrimary();
}
QColor ThemeController::accentBadge() const {
    return mix(card(), accent(), 0.18);
}
QColor ThemeController::artPlaceholder() const {
    return m_dark ? QColor("#333333") : QColor("#DDDDDD");
}
QColor ThemeController::track() const {
    return m_dark ? QColor("#3A3A3A") : QColor("#C8C8C8");
}
