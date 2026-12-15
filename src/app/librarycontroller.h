// SPDX-License-Identifier: MIT
#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>

#include "model/catalog.h"

namespace swmcu::app {

// Read-only QML view of the built-in hardware catalog.
class LibraryController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList boards READ boards CONSTANT)
    Q_PROPERTY(QVariantList parts READ parts CONSTANT)
    Q_PROPERTY(QStringList categories READ categories CONSTANT)

public:
    explicit LibraryController(QObject* parent = nullptr);

    QVariantList boards() const;
    QVariantList parts() const;
    QStringList categories() const;

    Q_INVOKABLE QVariantMap board(const QString& id) const;
    Q_INVOKABLE QVariantMap part(const QString& id) const;
    Q_INVOKABLE QVariantMap defaultProps(const QString& partId) const;
    Q_INVOKABLE QStringList wirePalette() const;

    static QVariantMap boardToVariant(const model::BoardDef& board);
    static QVariantMap partToVariant(const model::PartDef& part);
    static QVariantMap pinToVariant(const model::PinDef& pin);
};

} // namespace swmcu::app
