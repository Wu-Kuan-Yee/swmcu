// SPDX-License-Identifier: MIT
#include "appcontroller.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QSettings>
#include <QSysInfo>
#include <QUrl>

namespace swmcu::app {

AppController::AppController(QObject* parent)
    : QObject(parent)
{
    QSettings settings;
    m_languageMode = settings.value(QStringLiteral("general/language"), QStringLiteral("system")).toString();
    m_quality = settings.value(QStringLiteral("general/quality"), mobile() ? QStringLiteral("medium")
                                                                          : QStringLiteral("high"))
                    .toString();
    if (m_quality != QLatin1String("low") && m_quality != QLatin1String("medium")
        && m_quality != QLatin1String("high")) {
        m_quality = QStringLiteral("high");
    }
    m_showGrid = settings.value(QStringLiteral("workbench/showGrid"), true).toBool();
    m_snapToGrid = settings.value(QStringLiteral("workbench/snapToGrid"), true).toBool();
    m_turbo = settings.value(QStringLiteral("simulation/turbo"), false).toBool();
    m_autoRun = settings.value(QStringLiteral("simulation/autoRun"), true).toBool();
    m_serialTimestamps = settings.value(QStringLiteral("console/timestamps"), true).toBool();
    m_reduceMotion = settings.value(QStringLiteral("accessibility/reduceMotion"), false).toBool();

    const QString target = m_languageMode == QLatin1String("system") ? i18n::resolveSystemLanguage()
                                                                     : m_languageMode;
    installTranslator(target);
}

QString AppController::languageNativeName() const
{
    return i18n::nativeNameFor(m_language);
}

QVariantList AppController::languages() const
{
    QVariantList list;
    for (const auto& lang : i18n::availableLanguages()) {
        QVariantMap m;
        m.insert(QStringLiteral("code"), lang.code);
        m.insert(QStringLiteral("nativeName"), lang.nativeName);
        m.insert(QStringLiteral("englishName"), lang.englishName);
        list.append(m);
    }
    return list;
}

void AppController::installTranslator(const QString& code)
{
    const QString target = code.isEmpty() ? QStringLiteral("en") : code;
    if (QCoreApplication::instance())
        QCoreApplication::removeTranslator(&m_translator);
    m_translator.loadLanguage(target);
    m_language = target;
    if (QCoreApplication::instance())
        QCoreApplication::installTranslator(&m_translator);
}

void AppController::setLanguage(const QString& code)
{
    const QString requested = code.isEmpty() ? QStringLiteral("system") : code;
    const QString effective = requested == QLatin1String("system") ? i18n::resolveSystemLanguage() : requested;
    if (requested == m_languageMode && effective == m_language)
        return;
    m_languageMode = requested;
    QSettings settings;
    settings.setValue(QStringLiteral("general/language"), m_languageMode);
    installTranslator(effective);
    emit languageChanged();
}

void AppController::setQuality(const QString& quality)
{
    if (quality == m_quality)
        return;
    if (quality != QLatin1String("low") && quality != QLatin1String("medium") && quality != QLatin1String("high"))
        return;
    m_quality = quality;
    QSettings settings;
    settings.setValue(QStringLiteral("general/quality"), m_quality);
    emit qualityChanged();
}

QString AppController::qualityLabel() const
{
    if (m_quality == QLatin1String("low"))
        return QStringLiteral("Low");
    if (m_quality == QLatin1String("medium"))
        return QStringLiteral("Medium");
    return QStringLiteral("High");
}

bool AppController::setBoolSetting(const QString& key, bool value, bool& member, void (AppController::*signal)())
{
    if (member == value)
        return false;
    member = value;
    QSettings settings;
    settings.setValue(key, value);
    emit (this->*signal)();
    return true;
}

void AppController::setShowGrid(bool value)
{
    setBoolSetting(QStringLiteral("workbench/showGrid"), value, m_showGrid, &AppController::showGridChanged);
}

void AppController::setSnapToGrid(bool value)
{
    setBoolSetting(QStringLiteral("workbench/snapToGrid"), value, m_snapToGrid, &AppController::snapToGridChanged);
}

void AppController::setTurbo(bool value)
{
    setBoolSetting(QStringLiteral("simulation/turbo"), value, m_turbo, &AppController::turboChanged);
}

void AppController::setAutoRun(bool value)
{
    setBoolSetting(QStringLiteral("simulation/autoRun"), value, m_autoRun, &AppController::autoRunChanged);
}

void AppController::setSerialTimestamps(bool value)
{
    setBoolSetting(QStringLiteral("console/timestamps"), value, m_serialTimestamps,
                   &AppController::serialTimestampsChanged);
}

void AppController::setReduceMotion(bool value)
{
    setBoolSetting(QStringLiteral("accessibility/reduceMotion"), value, m_reduceMotion,
                   &AppController::reduceMotionChanged);
}

QString AppController::appVersion() const
{
#ifdef SWMCU_VERSION
    return QStringLiteral(SWMCU_VERSION);
#else
    return QStringLiteral("1.0.0");
#endif
}

QString AppController::qtVersion() const
{
    return QStringLiteral(QT_VERSION_STR);
}

QString AppController::platformName() const
{
    const QString pretty = QSysInfo::prettyProductName();
    return pretty.isEmpty() ? QSysInfo::productType() : pretty;
}

bool AppController::mobile() const
{
    const QString type = QSysInfo::productType().toLower();
    return type == QLatin1String("android") || type == QLatin1String("ios")
           || type == QLatin1String("iphoneos") || type == QLatin1String("ipados")
           || type == QLatin1String("harmonyos") || type == QLatin1String("wasm")
           || type == QLatin1String("emscripten");
}

bool AppController::has3D() const
{
#ifdef SWMCU_ENABLE_3D
    return true;
#else
    return false;
#endif
}

void AppController::notify(const QString& message, const QString& level)
{
    emit toastRequested(message, level);
}

void AppController::copyText(const QString& text) const
{
    if (auto* cb = QGuiApplication::clipboard())
        cb->setText(text);
}

void AppController::openExternal(const QString& url) const
{
    QDesktopServices::openUrl(QUrl(url));
}

} // namespace swmcu::app
