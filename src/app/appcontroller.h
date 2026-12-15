// SPDX-License-Identifier: MIT
#pragma once

#include "i18n.h"

#include <QObject>
#include <QString>
#include <QVariantList>

namespace swmcu::app {

// Application-wide preferences and localization. Also acts as the bridge for
// small UI services such as toasts, clipboard access and opening links.
class AppController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString language READ language NOTIFY languageChanged)
    Q_PROPERTY(QString languageMode READ languageMode NOTIFY languageChanged)
    Q_PROPERTY(QString languageNativeName READ languageNativeName NOTIFY languageChanged)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    Q_PROPERTY(QString quality READ quality WRITE setQuality NOTIFY qualityChanged)
    Q_PROPERTY(bool showGrid READ showGrid WRITE setShowGrid NOTIFY showGridChanged)
    Q_PROPERTY(bool snapToGrid READ snapToGrid WRITE setSnapToGrid NOTIFY snapToGridChanged)
    Q_PROPERTY(bool turbo READ turbo WRITE setTurbo NOTIFY turboChanged)
    Q_PROPERTY(bool autoRun READ autoRun WRITE setAutoRun NOTIFY autoRunChanged)
    Q_PROPERTY(bool serialTimestamps READ serialTimestamps WRITE setSerialTimestamps NOTIFY serialTimestampsChanged)
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY reduceMotionChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString platformName READ platformName CONSTANT)
    Q_PROPERTY(bool mobile READ mobile CONSTANT)
    Q_PROPERTY(bool has3D READ has3D CONSTANT)

public:
    explicit AppController(QObject* parent = nullptr);

    QString language() const { return m_language; }
    QString languageMode() const { return m_languageMode; }
    QString languageNativeName() const;
    QVariantList languages() const;

    QString quality() const { return m_quality; }
    void setQuality(const QString& quality);
    bool showGrid() const { return m_showGrid; }
    void setShowGrid(bool value);
    bool snapToGrid() const { return m_snapToGrid; }
    void setSnapToGrid(bool value);
    bool turbo() const { return m_turbo; }
    void setTurbo(bool value);
    bool autoRun() const { return m_autoRun; }
    void setAutoRun(bool value);
    bool serialTimestamps() const { return m_serialTimestamps; }
    void setSerialTimestamps(bool value);
    bool reduceMotion() const { return m_reduceMotion; }
    void setReduceMotion(bool value);

    QString appVersion() const;
    QString qtVersion() const;
    QString platformName() const;
    bool mobile() const;
    bool has3D() const;

    Q_INVOKABLE void setLanguage(const QString& code);
    Q_INVOKABLE void notify(const QString& message, const QString& level = QStringLiteral("info"));
    Q_INVOKABLE void copyText(const QString& text) const;
    Q_INVOKABLE void openExternal(const QString& url) const;
    Q_INVOKABLE QString qualityLabel() const;

signals:
    void languageChanged();
    void qualityChanged();
    void showGridChanged();
    void snapToGridChanged();
    void turboChanged();
    void autoRunChanged();
    void serialTimestampsChanged();
    void reduceMotionChanged();
    void toastRequested(QString message, QString level);

private:
    bool setBoolSetting(const QString& key, bool value, bool& member, void (AppController::*signal)());
    void installTranslator(const QString& code);

    i18n::JsonTranslator m_translator;
    QString m_languageMode = QStringLiteral("system");
    QString m_language = QStringLiteral("en");
    QString m_quality = QStringLiteral("high");
    bool m_showGrid = true;
    bool m_snapToGrid = true;
    bool m_turbo = false;
    bool m_autoRun = true;
    bool m_serialTimestamps = true;
    bool m_reduceMotion = false;
};

} // namespace swmcu::app
