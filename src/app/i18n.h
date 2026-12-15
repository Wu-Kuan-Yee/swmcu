// SPDX-License-Identifier: MIT
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QTranslator>
#include <QVector>

namespace swmcu::i18n {

struct LanguageInfo {
    QString code;
    QString nativeName;
    QString englishName;
};

// A JSON-backed QTranslator. Translation catalogs are flat key/value maps in
// i18n/<code>.json and are embedded in the executable as Qt resources, so no
// external .qm files or platform-specific catalog lookup are required.
class JsonTranslator : public QTranslator {
    Q_OBJECT
public:
    explicit JsonTranslator(QObject* parent = nullptr);

    bool loadLanguage(const QString& code);
    QString language() const { return m_language; }

    QString translate(const char* context, const char* sourceText, const char* disambiguation = nullptr,
                      int n = -1) const override;
    bool isEmpty() const override;

private:
    QString m_language;
    QHash<QString, QString> m_strings;
    bool m_loaded = false;
};

QVector<LanguageInfo> availableLanguages();
QString resolveSystemLanguage();
QString nativeNameFor(const QString& code);
QString englishNameFor(const QString& code);
QString translateKey(const char* key);

} // namespace swmcu::i18n
