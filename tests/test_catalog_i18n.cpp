// SPDX-License-Identifier: MIT
// Catalog, starter project, firmware manifest and translation catalog checks.

#include "model/catalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <cstdio>

using namespace swmcu::model;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const QString& label, const QString& detail = QString())
{
    ++g_checks;
    if (condition) {
        std::printf("  ok   %s\n", qPrintable(label));
    } else {
        ++g_failures;
        std::printf("  FAIL %s%s%s\n", qPrintable(label), detail.isEmpty() ? "" : " — ", qPrintable(detail));
    }
}

QJsonObject readJson(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

QSet<QString> placeholders(const QString& text)
{
    QSet<QString> out;
    static const QRegularExpression re(QStringLiteral("%[0-9]+"));
    auto it = re.globalMatch(text);
    while (it.hasNext())
        out.insert(it.next().captured(0));
    return out;
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    std::printf("swmcu catalog and localization checks\n");

    // ---- Hardware catalog -------------------------------------------------
    const Catalog& catalog = Catalog::instance();
    check(catalog.boards().size() == 4, "four MCU boards", QString::number(catalog.boards().size()));
    check(catalog.parts().size() == 11, "eleven parts/modules", QString::number(catalog.parts().size()));
    check(catalog.partCategories().size() == 6, "six part categories");

    const QStringList boardIds = {QStringLiteral("stm32f103-bluepill"), QStringLiteral("arduino-uno"),
                                  QStringLiteral("gd32vf103-longan"), QStringLiteral("rp2040-pico")};
    for (const QString& id : boardIds) {
        const BoardDef* b = catalog.board(id);
        check(b != nullptr, "board present: " + id);
        if (!b)
            continue;
        check(b->flashSize > 0 && b->sramSize > 0 && b->clockHz > 0, "board memory/clock sane: " + id);
        check(b->pins.size() >= 24, "board exposes header pins: " + id + " (" + QString::number(b->pins.size()) + ")");
        bool uniquePins = true;
        QSet<QString> seen;
        for (const PinDef& p : b->pins) {
            if (seen.contains(p.id))
                uniquePins = false;
            seen.insert(p.id);
        }
        check(uniquePins, "board pin ids unique: " + id);
    }
    // STM32 / GD32 pin mapping.
    const BoardDef* stm = catalog.board(QStringLiteral("stm32f103-bluepill"));
    if (stm) {
        auto pin = [&](const QString& id) -> PinDef {
            for (const PinDef& p : stm->pins)
                if (p.id == id)
                    return p;
            return {};
        };
        const PinDef pa5 = pin(QStringLiteral("PA5"));
        check(pa5.port == 0 && pa5.bit == 5 && pa5.adcChannel == 5, "STM32 PA5 maps to GPIOA5 / ADC5");
        const PinDef pb8 = pin(QStringLiteral("PB8"));
        check(pb8.port == 1 && pb8.bit == 8, "STM32 PB8 maps to GPIOB8");
        const PinDef gnd = pin(QStringLiteral("GND1"));
        check(gnd.kind == QLatin1String("power") && gnd.powerRole == QLatin1String("gnd"), "STM32 GND1 is a ground rail");
    }
    const BoardDef* uno = catalog.board(QStringLiteral("arduino-uno"));
    if (uno) {
        auto pin = [&](const QString& id) -> PinDef {
            for (const PinDef& p : uno->pins)
                if (p.id == id)
                    return p;
            return {};
        };
        const PinDef d9 = pin(QStringLiteral("D9"));
        check(d9.port == 1 && d9.bit == 1, "Uno D9 maps to PORTB1");
        const PinDef a0 = pin(QStringLiteral("A0"));
        check(a0.port == 2 && a0.bit == 0 && a0.adcChannel == 0, "Uno A0 maps to PORTC0 / ADC0");
        const PinDef aref = pin(QStringLiteral("AREF"));
        check(aref.adcChannel == -1 && aref.port == -1, "Uno AREF is not an analog input");
        check(aref.kind == QLatin1String("special"), "Uno AREF is a special pin");
        check(pin(QStringLiteral("D13")).port == 1 && pin(QStringLiteral("D13")).bit == 5, "Uno D13 maps to PB5");
    }
    const BoardDef* pico = catalog.board(QStringLiteral("rp2040-pico"));
    if (pico) {
        auto pin = [&](const QString& id) -> PinDef {
            for (const PinDef& p : pico->pins)
                if (p.id == id)
                    return p;
            return {};
        };
        check(pin(QStringLiteral("GP15")).gpio == 15, "Pico GP15 maps to SIO GPIO15");
        check(pin(QStringLiteral("GP26")).adcChannel == 0, "Pico GP26 maps to ADC0");
        check(pin(QStringLiteral("VBUS")).powerRole == QLatin1String("5v"), "Pico VBUS is a 5 V rail");
    }

    // ---- Parts ------------------------------------------------------------
    for (const PartDef& p : catalog.parts()) {
        check(!p.pins.isEmpty(), "part has pins: " + p.id);
        check(!p.nameKey.isEmpty() && !p.descKey.isEmpty(), "part has name/description keys: " + p.id);
        QVariantMap defaults = defaultProperties(p);
        for (const PropertyDef& prop : p.properties) {
            check(defaults.contains(prop.key), "part default property present: " + p.id + "." + prop.key);
            check(!prop.labelKey.isEmpty(), "part property label key: " + p.id + "." + prop.key);
        }
    }

    // ---- Localization catalogs -------------------------------------------
    const QJsonObject en = readJson(QStringLiteral("i18n/en.json"));
    check(en.size() >= 450, "English catalog is complete", QString::number(en.size()));
    check(en.value(QStringLiteral("inspector.buttonPress")).isString(), "en has buttonPress key");

    // Every key referenced by catalog/manifests must exist in English.
    QStringList requiredKeys;
    for (const BoardDef& b : catalog.boards()) {
        requiredKeys << b.nameKey << b.descKey;
    }
    for (const PartDef& p : catalog.parts()) {
        requiredKeys << p.nameKey << p.descKey;
        for (const PropertyDef& prop : p.properties)
            requiredKeys << prop.labelKey;
    }
    const QJsonObject fwManifest = readJson(QStringLiteral("firmware/manifest.json"));
    for (const QJsonValue& v : fwManifest.value(QStringLiteral("firmwares")).toArray()) {
        const QJsonObject o = v.toObject();
        requiredKeys << o.value(QStringLiteral("nameKey")).toString() << o.value(QStringLiteral("descKey")).toString();
    }
    const QJsonObject exManifest = readJson(QStringLiteral("examples/manifest.json"));
    for (const QJsonValue& v : exManifest.value(QStringLiteral("examples")).toArray()) {
        const QJsonObject o = v.toObject();
        requiredKeys << o.value(QStringLiteral("nameKey")).toString() << o.value(QStringLiteral("descKey")).toString();
    }
    QStringList missingCatalogKeys;
    for (const QString& k : requiredKeys) {
        if (!k.isEmpty() && !en.contains(k))
            missingCatalogKeys << k;
    }
    check(missingCatalogKeys.isEmpty(), "all catalog/manifest keys exist in en.json", missingCatalogKeys.join(", "));

    // Enumerate every language listed in languages.json and check key parity.
    const QJsonArray langs = readJson(QStringLiteral("i18n/languages.json")).value(QStringLiteral("languages")).toArray();
    QStringList codes;
    for (const QJsonValue& v : langs)
        codes << v.toObject().value(QStringLiteral("code")).toString();

    const QStringList requiredCodes = {
        QStringLiteral("be"), QStringLiteral("ca"), QStringLiteral("cs"), QStringLiteral("da"),
        QStringLiteral("de"), QStringLiteral("el"), QStringLiteral("en"), QStringLiteral("eo"),
        QStringLiteral("es"), QStringLiteral("fi"), QStringLiteral("fr"), QStringLiteral("hu"),
        QStringLiteral("id"), QStringLiteral("it"), QStringLiteral("ja"), QStringLiteral("ka"),
        QStringLiteral("ko"), QStringLiteral("nl"), QStringLiteral("no"), QStringLiteral("pl"),
        QStringLiteral("pt"), QStringLiteral("pt_BR"), QStringLiteral("ro"), QStringLiteral("ru"),
        QStringLiteral("sr"), QStringLiteral("sv"), QStringLiteral("th"), QStringLiteral("tr"),
        QStringLiteral("uk"), QStringLiteral("vi"), QStringLiteral("zh_CN"), QStringLiteral("zh_TW")};
    check(codes.size() == requiredCodes.size(), "language list has 32 entries", QString::number(codes.size()));
    for (const QString& code : requiredCodes)
        check(codes.contains(code), "language listed: " + code);

    QStringList allProblems;
    for (const QString& code : codes) {
        const QJsonObject catalogJson = readJson(QStringLiteral("i18n/%1.json").arg(code));
        if (catalogJson.isEmpty()) {
            allProblems << code + QStringLiteral(": missing or invalid JSON");
            continue;
        }
        QStringList missing;
        for (auto it = en.begin(); it != en.end(); ++it) {
            if (!catalogJson.contains(it.key())) {
                missing << it.key();
                continue;
            }
            const QString translated = catalogJson.value(it.key()).toString();
            if (translated.trimmed().isEmpty()) {
                allProblems << code + QStringLiteral(": empty ") + it.key();
                continue;
            }
            if (placeholders(translated) != placeholders(it.value().toString()))
                allProblems << code + QStringLiteral(": placeholder mismatch in ") + it.key();
        }
        for (auto it = catalogJson.begin(); it != catalogJson.end(); ++it) {
            if (!en.contains(it.key()))
                allProblems << code + QStringLiteral(": extra key ") + it.key();
        }
        if (!missing.isEmpty())
            allProblems << code + QStringLiteral(": missing ") + QString::number(missing.size()) + QStringLiteral(" keys (")
                               + missing.mid(0, 4).join(QStringLiteral(", ")) + QStringLiteral(")");
        if (!catalogJson.value(QStringLiteral("app.tagline")).toString().isEmpty())
            check(catalogJson.value(QStringLiteral("app.tagline")).toString() != QStringLiteral("__MISSING__"),
                  "catalog loads: " + code);
    }
    check(allProblems.isEmpty(), "all translation catalogs match en.json",
          allProblems.mid(0, 12).join(QStringLiteral(" | ")));

    std::printf("\n%s: %d of %d checks passed\n", g_failures == 0 ? "PASS" : "FAIL", g_checks - g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
