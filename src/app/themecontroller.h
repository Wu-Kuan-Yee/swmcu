// SPDX-License-Identifier: MIT
#pragma once

#include <QColor>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

namespace swmcu::app {

// Appearance state: theme mode (auto/dark/light), accent palette and design
// tokens. QML reads colors through `Theme.colors` and typography through the
// constant font properties.
class ThemeController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    Q_PROPERTY(QString accentName READ accentName WRITE setAccentName NOTIFY changed)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY changed)
    Q_PROPERTY(QStringList accentOptions READ accentOptions CONSTANT)
    Q_PROPERTY(QString fontDisplay READ fontDisplay CONSTANT)
    Q_PROPERTY(QString fontText READ fontText CONSTANT)
    Q_PROPERTY(QString fontMono READ fontMono CONSTANT)
    Q_PROPERTY(QString fontIcon READ fontIcon CONSTANT)
    Q_PROPERTY(int radiusSmall READ radiusSmall CONSTANT)
    Q_PROPERTY(int radiusMedium READ radiusMedium CONSTANT)
    Q_PROPERTY(int radiusLarge READ radiusLarge CONSTANT)
    Q_PROPERTY(int radiusXLarge READ radiusXLarge CONSTANT)

public:
    explicit ThemeController(QObject* parent = nullptr);

    QString mode() const { return m_mode; }
    void setMode(const QString& mode);
    bool dark() const { return m_dark; }
    QString accentName() const { return m_accentName; }
    void setAccentName(const QString& name);
    QVariantMap colors() const { return m_colors; }
    QStringList accentOptions() const;
    QString fontDisplay() const { return QStringLiteral("Space Grotesk"); }
    QString fontText() const { return QStringLiteral("Space Grotesk"); }
    QString fontMono() const { return QStringLiteral("JetBrains Mono"); }
    QString fontIcon() const { return QStringLiteral("Material Symbols Rounded"); }
    int radiusSmall() const { return 8; }
    int radiusMedium() const { return 12; }
    int radiusLarge() const { return 18; }
    int radiusXLarge() const { return 24; }

    Q_INVOKABLE void setAccent(const QString& name) { setAccentName(name); }
    Q_INVOKABLE QString accentColor(const QString& name) const;

signals:
    void changed();

private:
    void detectSystemTheme();
    void rebuildPalette();
    bool systemPrefersDark() const;

    QString m_mode = QStringLiteral("auto");
    QString m_accentName = QStringLiteral("cyan");
    bool m_dark = true;
    QVariantMap m_colors;
};

} // namespace swmcu::app
