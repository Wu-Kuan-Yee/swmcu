// SPDX-License-Identifier: MIT
#include "i18n.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

namespace swmcu::i18n {

JsonTranslator::JsonTranslator(QObject* parent)
    : QTranslator(parent)
{
}

bool JsonTranslator::loadLanguage(const QString& code)
{
    m_language = code;
    m_strings.clear();
    m_loaded = false;

    auto loadFile = [this](const QString& path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return false;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject())
            return false;
        const QJsonObject obj = doc.object();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (it.value().isString())
                m_strings.insert(it.key(), it.value().toString());
        }
        return true;
    };

    // English is the source catalog and the fallback for missing keys.
    if (code != QLatin1String("en"))
        loadFile(QStringLiteral(":/i18n/en.json"));
    const bool loaded = loadFile(QStringLiteral(":/i18n/%1.json").arg(code));
    m_loaded = loaded || code == QLatin1String("en");
    return m_loaded;
}

QString JsonTranslator::translate(const char* context, const char* sourceText, const char* disambiguation,
                                  int n) const
{
    Q_UNUSED(context);
    Q_UNUSED(disambiguation);
    Q_UNUSED(n);
    if (!sourceText)
        return {};
    const QString key = QString::fromUtf8(sourceText);
    return m_strings.value(key, key);
}

bool JsonTranslator::isEmpty() const
{
    return !m_loaded || m_strings.isEmpty();
}

QVector<LanguageInfo> availableLanguages()
{
    static QVector<LanguageInfo> cache;
    if (!cache.isEmpty())
        return cache;

    QFile file(QStringLiteral(":/i18n/languages.json"));
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        const QJsonArray arr = doc.object().value(QStringLiteral("languages")).toArray();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            LanguageInfo info;
            info.code = o.value(QStringLiteral("code")).toString();
            info.nativeName = o.value(QStringLiteral("nativeName")).toString();
            info.englishName = o.value(QStringLiteral("englishName")).toString();
            if (!info.code.isEmpty())
                cache.append(info);
        }
    }
    if (cache.isEmpty())
        cache.append({QStringLiteral("en"), QStringLiteral("English"), QStringLiteral("English")});
    return cache;
}

QString nativeNameFor(const QString& code)
{
    for (const auto& lang : availableLanguages()) {
        if (lang.code == code)
            return lang.nativeName;
    }
    return QStringLiteral("English");
}

QString englishNameFor(const QString& code)
{
    for (const auto& lang : availableLanguages()) {
        if (lang.code == code)
            return lang.englishName;
    }
    return QStringLiteral("English");
}

QString resolveSystemLanguage()
{
    const QStringList supported = [] {
        QStringList list;
        for (const auto& lang : availableLanguages())
            list.append(lang.code);
        return list;
    }();

    auto findCode = [&](const QString& candidate) -> QString {
        const QString norm = QString(candidate).replace(QLatin1Char('-'), QLatin1Char('_')).toLower();
        if (norm.isEmpty())
            return {};
        // Exact match first.
        for (const QString& code : supported) {
            if (code.toLower() == norm)
                return code;
        }
        const QString lang = norm.section(QLatin1Char('_'), 0, 0);
        // Chinese variants.
        if (lang == QLatin1String("zh")) {
            if (norm.contains(QLatin1String("hant")) || norm.contains(QLatin1String("tw"))
                || norm.contains(QLatin1String("hk")) || norm.contains(QLatin1String("mo"))) {
                return QStringLiteral("zh_TW");
            }
            return QStringLiteral("zh_CN");
        }
        // Portuguese variants.
        if (lang == QLatin1String("pt")) {
            if (norm.contains(QLatin1String("br")))
                return QStringLiteral("pt_BR");
            return QStringLiteral("pt");
        }
        // Serbian variants fall back to the base catalog.
        if (lang == QLatin1String("sr"))
            return QStringLiteral("sr");
        for (const QString& code : supported) {
            if (code.section(QLatin1Char('_'), 0, 0).toLower() == lang)
                return code;
        }
        return {};
    };

    const QLocale sys = QLocale::system();
    const QStringList candidates = sys.uiLanguages();
    for (const QString& candidate : candidates) {
        const QString hit = findCode(candidate);
        if (!hit.isEmpty())
            return hit;
    }
    const QString byName = findCode(sys.name());
    if (!byName.isEmpty())
        return byName;
    return QStringLiteral("en");
}

QString translateKey(const char* key)
{
    return QCoreApplication::translate("swmcu", key);
}

} // namespace swmcu::i18n
