// SPDX-License-Identifier: MIT
#include "librarycontroller.h"

#include "model/catalog.h"

using namespace swmcu::model;

namespace swmcu::app {

LibraryController::LibraryController(QObject* parent)
    : QObject(parent)
{
}

QVariantList LibraryController::boards() const
{
    QVariantList list;
    for (const auto& board : Catalog::instance().boards())
        list.append(boardToVariant(board));
    return list;
}

QVariantList LibraryController::parts() const
{
    QVariantList list;
    for (const auto& part : Catalog::instance().parts())
        list.append(partToVariant(part));
    return list;
}

QStringList LibraryController::categories() const
{
    return Catalog::instance().partCategories();
}

QVariantMap LibraryController::board(const QString& id) const
{
    if (const auto* b = Catalog::instance().board(id))
        return boardToVariant(*b);
    return {};
}

QVariantMap LibraryController::part(const QString& id) const
{
    if (const auto* p = Catalog::instance().part(id))
        return partToVariant(*p);
    return {};
}

QVariantMap LibraryController::defaultProps(const QString& partId) const
{
    if (const auto* p = Catalog::instance().part(partId))
        return defaultProperties(*p);
    return {};
}

QStringList LibraryController::wirePalette() const
{
    return {QStringLiteral("#ef4444"), QStringLiteral("#f59e0b"), QStringLiteral("#22c55e"),
            QStringLiteral("#3b82f6"), QStringLiteral("#a855f7"), QStringLiteral("#ec4899"),
            QStringLiteral("#e2e8f0"), QStringLiteral("#14b8a6")};
}

QVariantMap LibraryController::pinToVariant(const PinDef& pin)
{
    QVariantMap map;
    map.insert(QStringLiteral("id"), pin.id);
    map.insert(QStringLiteral("label"), pin.label);
    map.insert(QStringLiteral("kind"), pin.kind);
    map.insert(QStringLiteral("powerRole"), pin.powerRole);
    map.insert(QStringLiteral("port"), pin.port);
    map.insert(QStringLiteral("bit"), pin.bit);
    map.insert(QStringLiteral("gpio"), pin.gpio);
    map.insert(QStringLiteral("adcChannel"), pin.adcChannel);
    map.insert(QStringLiteral("x"), pin.pos.x());
    map.insert(QStringLiteral("y"), pin.pos.y());
    map.insert(QStringLiteral("z"), pin.pos.z());
    return map;
}

QVariantMap LibraryController::partToVariant(const PartDef& part)
{
    QVariantMap map;
    map.insert(QStringLiteral("id"), part.id);
    map.insert(QStringLiteral("nameKey"), part.nameKey);
    map.insert(QStringLiteral("descKey"), part.descKey);
    map.insert(QStringLiteral("category"), part.category);
    map.insert(QStringLiteral("glyph"), part.glyph);
    map.insert(QStringLiteral("accentRole"), part.accentRole);
    map.insert(QStringLiteral("width"), part.footprint.width());
    map.insert(QStringLiteral("depth"), part.footprint.height());

    QVariantList pins;
    for (const auto& p : part.pins)
        pins.append(pinToVariant(p));
    map.insert(QStringLiteral("pins"), pins);

    QVariantList props;
    for (const auto& prop : part.properties) {
        QVariantMap pm;
        pm.insert(QStringLiteral("key"), prop.key);
        pm.insert(QStringLiteral("labelKey"), prop.labelKey);
        pm.insert(QStringLiteral("type"), prop.type);
        pm.insert(QStringLiteral("default"), prop.defaultValue);
        pm.insert(QStringLiteral("min"), prop.min);
        pm.insert(QStringLiteral("max"), prop.max);
        pm.insert(QStringLiteral("step"), prop.step);
        pm.insert(QStringLiteral("options"), prop.options);
        pm.insert(QStringLiteral("unit"), prop.unit);
        props.append(pm);
    }
    map.insert(QStringLiteral("properties"), props);
    return map;
}

QVariantMap LibraryController::boardToVariant(const BoardDef& board)
{
    QVariantMap map;
    map.insert(QStringLiteral("id"), board.id);
    map.insert(QStringLiteral("nameKey"), board.nameKey);
    map.insert(QStringLiteral("descKey"), board.descKey);
    map.insert(QStringLiteral("mcu"), board.mcu);
    map.insert(QStringLiteral("family"), board.family);
    map.insert(QStringLiteral("arch"), board.arch);
    map.insert(QStringLiteral("core"), board.core);
    map.insert(QStringLiteral("clockHz"), board.clockHz);
    map.insert(QStringLiteral("flashBase"), board.flashBase);
    map.insert(QStringLiteral("flashSize"), board.flashSize);
    map.insert(QStringLiteral("sramBase"), board.sramBase);
    map.insert(QStringLiteral("sramSize"), board.sramSize);
    map.insert(QStringLiteral("width"), board.size.width());
    map.insert(QStringLiteral("depth"), board.size.height());
    map.insert(QStringLiteral("thickness"), board.thickness);
    map.insert(QStringLiteral("pcbColor"), board.pcbColor);
    map.insert(QStringLiteral("pcbTexture"), board.pcbTexture);
    map.insert(QStringLiteral("accent"), board.accent);
    map.insert(QStringLiteral("onboardLedPin"), board.onboardLedPin);
    map.insert(QStringLiteral("onboardLedActiveLow"), board.onboardLedActiveLow);
    map.insert(QStringLiteral("defaultProject"), board.defaultProject);
    map.insert(QStringLiteral("builtinFirmware"), board.builtinFirmware);
    map.insert(QStringLiteral("tags"), board.tags);

    QVariantList pins;
    for (const auto& p : board.pins)
        pins.append(pinToVariant(p));
    map.insert(QStringLiteral("pins"), pins);
    return map;
}

} // namespace swmcu::app
