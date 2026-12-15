// SPDX-License-Identifier: MIT
#include "themecontroller.h"

#include <QGuiApplication>
#include <QSettings>
#include <QStyleHints>

namespace swmcu::app {

namespace {

QColor mix(const QColor& a, const QColor& b, double t)
{
    return QColor::fromRgbF(a.redF() * (1.0 - t) + b.redF() * t, a.greenF() * (1.0 - t) + b.greenF() * t,
                            a.blueF() * (1.0 - t) + b.blueF() * t, 1.0);
}

QColor withAlpha(QColor c, double alpha)
{
    c.setAlphaF(alpha);
    return c;
}

} // namespace

ThemeController::ThemeController(QObject* parent)
    : QObject(parent)
{
    QSettings settings;
    m_mode = settings.value(QStringLiteral("appearance/themeMode"), QStringLiteral("auto")).toString();
    if (m_mode != QLatin1String("auto") && m_mode != QLatin1String("dark") && m_mode != QLatin1String("light"))
        m_mode = QStringLiteral("auto");
    m_accentName = settings.value(QStringLiteral("appearance/accent"), QStringLiteral("cyan")).toString();
    if (!accentOptions().contains(m_accentName))
        m_accentName = QStringLiteral("cyan");
    detectSystemTheme();
    rebuildPalette();

    if (auto* hints = QGuiApplication::styleHints()) {
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this]() {
            const bool wasDark = m_dark;
            detectSystemTheme();
            if (wasDark != m_dark) {
                rebuildPalette();
                emit changed();
            }
        });
    }
}

QStringList ThemeController::accentOptions() const
{
    return {QStringLiteral("cyan"), QStringLiteral("amber"), QStringLiteral("violet"), QStringLiteral("emerald"),
            QStringLiteral("rose")};
}

bool ThemeController::systemPrefersDark() const
{
    if (auto* hints = QGuiApplication::styleHints()) {
        const Qt::ColorScheme scheme = hints->colorScheme();
        if (scheme == Qt::ColorScheme::Dark)
            return true;
        if (scheme == Qt::ColorScheme::Light)
            return false;
    }
    return true;
}

void ThemeController::detectSystemTheme()
{
    if (m_mode == QLatin1String("dark"))
        m_dark = true;
    else if (m_mode == QLatin1String("light"))
        m_dark = false;
    else
        m_dark = systemPrefersDark();
}

void ThemeController::setMode(const QString& mode)
{
    const QString next = (mode == QLatin1String("dark") || mode == QLatin1String("light"))
                             ? mode
                             : QStringLiteral("auto");
    if (next == m_mode)
        return;
    m_mode = next;
    QSettings settings;
    settings.setValue(QStringLiteral("appearance/themeMode"), m_mode);
    detectSystemTheme();
    rebuildPalette();
    emit changed();
}

void ThemeController::setAccentName(const QString& name)
{
    if (!accentOptions().contains(name) || name == m_accentName)
        return;
    m_accentName = name;
    QSettings settings;
    settings.setValue(QStringLiteral("appearance/accent"), m_accentName);
    rebuildPalette();
    emit changed();
}

QString ThemeController::accentColor(const QString& name) const
{
    const bool dark = m_dark;
    if (name == QLatin1String("amber"))
        return dark ? QStringLiteral("#fbbf24") : QStringLiteral("#d97706");
    if (name == QLatin1String("violet"))
        return dark ? QStringLiteral("#a78bfa") : QStringLiteral("#7c3aed");
    if (name == QLatin1String("emerald"))
        return dark ? QStringLiteral("#34d399") : QStringLiteral("#059669");
    if (name == QLatin1String("rose"))
        return dark ? QStringLiteral("#fb7185") : QStringLiteral("#e11d48");
    return dark ? QStringLiteral("#22d3ee") : QStringLiteral("#0891b2");
}

void ThemeController::rebuildPalette()
{
    const bool dark = m_dark;
    QColor accent(accentColor(m_accentName));
    QColor accentHover;
    QColor onAccent;
    if (m_accentName == QLatin1String("cyan")) {
        accentHover = QColor(dark ? QStringLiteral("#67e8f9") : QStringLiteral("#0e7490"));
        onAccent = QColor(QStringLiteral("#04141a"));
    } else if (m_accentName == QLatin1String("amber")) {
        accentHover = QColor(dark ? QStringLiteral("#fcd34d") : QStringLiteral("#b45309"));
        onAccent = QColor(QStringLiteral("#1b1302"));
    } else if (m_accentName == QLatin1String("violet")) {
        accentHover = QColor(dark ? QStringLiteral("#c4b5fd") : QStringLiteral("#6d28d9"));
        onAccent = QColor(QStringLiteral("#120a2a"));
    } else if (m_accentName == QLatin1String("emerald")) {
        accentHover = QColor(dark ? QStringLiteral("#6ee7b7") : QStringLiteral("#047857"));
        onAccent = QColor(dark ? QStringLiteral("#032118") : QStringLiteral("#f0fdf4"));
    } else {
        accentHover = QColor(dark ? QStringLiteral("#fda4af") : QStringLiteral("#be123c"));
        onAccent = QColor(QStringLiteral("#2b0710"));
    }

    QVariantMap c;
    if (dark) {
        const QColor bg(QStringLiteral("#070b14"));
        const QColor surface(QStringLiteral("#0f172a"));
        c.insert(QStringLiteral("bg"), bg);
        c.insert(QStringLiteral("canvas"), QColor(QStringLiteral("#0a1120")));
        c.insert(QStringLiteral("surface"), surface);
        c.insert(QStringLiteral("surfaceAlt"), QColor(QStringLiteral("#131e33")));
        c.insert(QStringLiteral("surfaceElevated"), QColor(QStringLiteral("#182640")));
        c.insert(QStringLiteral("surfaceHover"), QColor(QStringLiteral("#1c2c4a")));
        c.insert(QStringLiteral("border"), QColor(QStringLiteral("#22314d")));
        c.insert(QStringLiteral("borderStrong"), QColor(QStringLiteral("#334a70")));
        c.insert(QStringLiteral("text"), QColor(QStringLiteral("#f3f7fc")));
        c.insert(QStringLiteral("textSecondary"), QColor(QStringLiteral("#a9b9d0")));
        c.insert(QStringLiteral("textMuted"), QColor(QStringLiteral("#7486a1")));
        c.insert(QStringLiteral("danger"), QColor(QStringLiteral("#fb7185")));
        c.insert(QStringLiteral("dangerSoft"), withAlpha(QColor(QStringLiteral("#fb7185")), 0.14));
        c.insert(QStringLiteral("success"), QColor(QStringLiteral("#34d399")));
        c.insert(QStringLiteral("successSoft"), withAlpha(QColor(QStringLiteral("#34d399")), 0.14));
        c.insert(QStringLiteral("warning"), QColor(QStringLiteral("#fbbf24")));
        c.insert(QStringLiteral("warningSoft"), withAlpha(QColor(QStringLiteral("#fbbf24")), 0.14));
        c.insert(QStringLiteral("info"), QColor(QStringLiteral("#60a5fa")));
        c.insert(QStringLiteral("infoSoft"), withAlpha(QColor(QStringLiteral("#60a5fa")), 0.14));
        c.insert(QStringLiteral("shadow"), QColor(QStringLiteral("#000000")));
        c.insert(QStringLiteral("overlay"), QColor(3, 7, 15, 184));
        c.insert(QStringLiteral("scrim"), QColor(4, 8, 16, 140));
        c.insert(QStringLiteral("desk"), QColor(QStringLiteral("#0b1424")));
        c.insert(QStringLiteral("deskEdge"), QColor(QStringLiteral("#060b15")));
        c.insert(QStringLiteral("grid"), withAlpha(QColor(QStringLiteral("#7dd3fc")), 0.10));
        c.insert(QStringLiteral("wire"), QColor(QStringLiteral("#e2e8f0")));
        c.insert(QStringLiteral("selection"), accent);
        c.insert(QStringLiteral("glass"), QColor(15, 23, 42, 215));
    } else {
        c.insert(QStringLiteral("bg"), QColor(QStringLiteral("#eef2f8")));
        c.insert(QStringLiteral("canvas"), QColor(QStringLiteral("#e9eef6")));
        c.insert(QStringLiteral("surface"), QColor(QStringLiteral("#ffffff")));
        c.insert(QStringLiteral("surfaceAlt"), QColor(QStringLiteral("#f6f8fc")));
        c.insert(QStringLiteral("surfaceElevated"), QColor(QStringLiteral("#ffffff")));
        c.insert(QStringLiteral("surfaceHover"), QColor(QStringLiteral("#f1f5fa")));
        c.insert(QStringLiteral("border"), QColor(QStringLiteral("#dce4ef")));
        c.insert(QStringLiteral("borderStrong"), QColor(QStringLiteral("#b9c6d9")));
        c.insert(QStringLiteral("text"), QColor(QStringLiteral("#0b1526")));
        c.insert(QStringLiteral("textSecondary"), QColor(QStringLiteral("#47566d")));
        c.insert(QStringLiteral("textMuted"), QColor(QStringLiteral("#7c8ba1")));
        c.insert(QStringLiteral("danger"), QColor(QStringLiteral("#dc2626")));
        c.insert(QStringLiteral("dangerSoft"), withAlpha(QColor(QStringLiteral("#dc2626")), 0.10));
        c.insert(QStringLiteral("success"), QColor(QStringLiteral("#059669")));
        c.insert(QStringLiteral("successSoft"), withAlpha(QColor(QStringLiteral("#059669")), 0.10));
        c.insert(QStringLiteral("warning"), QColor(QStringLiteral("#d97706")));
        c.insert(QStringLiteral("warningSoft"), withAlpha(QColor(QStringLiteral("#d97706")), 0.12));
        c.insert(QStringLiteral("info"), QColor(QStringLiteral("#2563eb")));
        c.insert(QStringLiteral("infoSoft"), withAlpha(QColor(QStringLiteral("#2563eb")), 0.10));
        c.insert(QStringLiteral("shadow"), QColor(QStringLiteral("#0f172a")));
        c.insert(QStringLiteral("overlay"), QColor(15, 23, 42, 112));
        c.insert(QStringLiteral("scrim"), QColor(15, 23, 42, 70));
        c.insert(QStringLiteral("desk"), QColor(QStringLiteral("#dbe4f0")));
        c.insert(QStringLiteral("deskEdge"), QColor(QStringLiteral("#c5d2e3")));
        c.insert(QStringLiteral("grid"), withAlpha(QColor(QStringLiteral("#0e7490")), 0.16));
        c.insert(QStringLiteral("wire"), QColor(QStringLiteral("#64748b")));
        c.insert(QStringLiteral("selection"), accent);
        c.insert(QStringLiteral("glass"), QColor(255, 255, 255, 224));
    }
    c.insert(QStringLiteral("accent"), accent);
    c.insert(QStringLiteral("accentHover"), accentHover);
    c.insert(QStringLiteral("accentSoft"), withAlpha(accent, dark ? 0.16 : 0.12));
    c.insert(QStringLiteral("accentText"), accent);
    c.insert(QStringLiteral("onAccent"), onAccent);
    c.insert(QStringLiteral("glow"), accent);
    m_colors = c;
    Q_UNUSED(mix);
}

} // namespace swmcu::app
