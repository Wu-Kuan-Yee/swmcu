// SPDX-License-Identifier: MIT
#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVariantMap>
#include <QVector>

namespace swmcu::app {

struct ComponentData {
    QString id;
    QString partId;
    QString nameKey;
    QString kind; // board, led, resistor, ...
    bool isBoard = false;
    double x = 0.0;
    double z = 0.0;
    double rotation = 0.0;
    bool selected = false;
    QVariantMap props;
};

struct WireData {
    QString id;
    QString fromComponent;
    QString fromPin;
    QString toComponent;
    QString toPin;
    QString color;
    bool soldered = false;
    bool selected = false;

    // Geometry, recalculated whenever a component moves.
    float x1 = 0.0f, y1 = 0.0f, z1 = 0.0f;
    float x2 = 0.0f, y2 = 0.0f, z2 = 0.0f;

    // Display metadata.
    QString fromPinLabel;
    QString toPinLabel;
    QString fromPartId;
    QString toPartId;
    QString fromNameKey;
    QString toNameKey;
    bool fromIsBoard = false;
    bool toIsBoard = false;
};

class ComponentModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        PartIdRole,
        NameKeyRole,
        KindRole,
        IsBoardRole,
        XRole,
        ZRole,
        RotationRole,
        SelectedRole,
        PropsRole,
    };
    Q_ENUM(Roles)

    explicit ComponentModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    const QVector<ComponentData>& items() const { return m_items; }
    int indexOf(const QString& id) const;
    bool contains(const QString& id) const { return indexOf(id) >= 0; }
    const ComponentData* at(int row) const;
    ComponentData* atMutable(int row);
    const ComponentData* find(const QString& id) const;

    void resetItems(const QVector<ComponentData>& items);
    void appendItem(const ComponentData& item);
    void removeAt(int row);
    void setPosition(int row, double x, double z);
    void setRotation(int row, double rotation);
    void setSelected(int row, bool selected);
    void setProps(int row, const QVariantMap& props);
    void setNameKey(int row, const QString& nameKey);

private:
    QVector<ComponentData> m_items;
};

class WireModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        FromComponentRole,
        FromPinRole,
        ToComponentRole,
        ToPinRole,
        ColorRole,
        SolderedRole,
        SelectedRole,
        X1Role,
        Y1Role,
        Z1Role,
        X2Role,
        Y2Role,
        Z2Role,
        FromPinLabelRole,
        ToPinLabelRole,
        FromPartIdRole,
        ToPartIdRole,
        FromNameKeyRole,
        ToNameKeyRole,
        FromIsBoardRole,
        ToIsBoardRole,
    };
    Q_ENUM(Roles)

    explicit WireModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    const QVector<WireData>& items() const { return m_items; }
    int indexOf(const QString& id) const;
    const WireData* find(const QString& id) const;
    const WireData* at(int row) const;

    void resetItems(const QVector<WireData>& items);
    void appendItem(const WireData& item);
    void removeAt(int row);
    void setSoldered(int row, bool soldered);
    void setSelected(int row, bool selected);
    void setGeometry(int row, float x1, float y1, float z1, float x2, float y2, float z2);
    void setMetadata(int row, const WireData& meta);

private:
    QVector<WireData> m_items;
};

} // namespace swmcu::app
