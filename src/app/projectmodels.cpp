// SPDX-License-Identifier: MIT
#include "projectmodels.h"

namespace swmcu::app {

// ---- ComponentModel ------------------------------------------------------

ComponentModel::ComponentModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int ComponentModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant ComponentModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const ComponentData& c = m_items.at(index.row());
    switch (role) {
    case IdRole:
        return c.id;
    case PartIdRole:
        return c.partId;
    case NameKeyRole:
        return c.nameKey;
    case KindRole:
        return c.kind;
    case IsBoardRole:
        return c.isBoard;
    case XRole:
        return c.x;
    case ZRole:
        return c.z;
    case RotationRole:
        return c.rotation;
    case SelectedRole:
        return c.selected;
    case PropsRole:
        return c.props;
    default:
        return {};
    }
}

QHash<int, QByteArray> ComponentModel::roleNames() const
{
    return {{IdRole, "id"},         {PartIdRole, "partId"},   {NameKeyRole, "nameKey"},
            {KindRole, "kind"},     {IsBoardRole, "isBoard"}, {XRole, "x"},
            {ZRole, "z"},           {RotationRole, "rotation"}, {SelectedRole, "selected"},
            {PropsRole, "props"}};
}

int ComponentModel::indexOf(const QString& id) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).id == id)
            return i;
    }
    return -1;
}

const ComponentData* ComponentModel::at(int row) const
{
    if (row < 0 || row >= m_items.size())
        return nullptr;
    return &m_items.at(row);
}

ComponentData* ComponentModel::atMutable(int row)
{
    if (row < 0 || row >= m_items.size())
        return nullptr;
    return &m_items[row];
}

const ComponentData* ComponentModel::find(const QString& id) const
{
    return at(indexOf(id));
}

void ComponentModel::resetItems(const QVector<ComponentData>& items)
{
    beginResetModel();
    m_items = items;
    endResetModel();
}

void ComponentModel::appendItem(const ComponentData& item)
{
    beginInsertRows(QModelIndex(), int(m_items.size()), int(m_items.size()));
    m_items.append(item);
    endInsertRows();
}

void ComponentModel::removeAt(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_items.removeAt(row);
    endRemoveRows();
}

void ComponentModel::setPosition(int row, double x, double z)
{
    if (row < 0 || row >= m_items.size())
        return;
    ComponentData& c = m_items[row];
    if (qFuzzyCompare(c.x + 1.0, x + 1.0) && qFuzzyCompare(c.z + 1.0, z + 1.0))
        return;
    c.x = x;
    c.z = z;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {XRole, ZRole});
}

void ComponentModel::setRotation(int row, double rotation)
{
    if (row < 0 || row >= m_items.size())
        return;
    ComponentData& c = m_items[row];
    if (qFuzzyCompare(c.rotation + 1.0, rotation + 1.0))
        return;
    c.rotation = rotation;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {RotationRole});
}

void ComponentModel::setSelected(int row, bool selected)
{
    if (row < 0 || row >= m_items.size())
        return;
    ComponentData& c = m_items[row];
    if (c.selected == selected)
        return;
    c.selected = selected;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {SelectedRole});
}

void ComponentModel::setProps(int row, const QVariantMap& props)
{
    if (row < 0 || row >= m_items.size())
        return;
    m_items[row].props = props;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {PropsRole});
}

void ComponentModel::setNameKey(int row, const QString& nameKey)
{
    if (row < 0 || row >= m_items.size())
        return;
    m_items[row].nameKey = nameKey;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {NameKeyRole});
}

// ---- WireModel -----------------------------------------------------------

WireModel::WireModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int WireModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant WireModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const WireData& w = m_items.at(index.row());
    switch (role) {
    case IdRole:
        return w.id;
    case FromComponentRole:
        return w.fromComponent;
    case FromPinRole:
        return w.fromPin;
    case ToComponentRole:
        return w.toComponent;
    case ToPinRole:
        return w.toPin;
    case ColorRole:
        return w.color;
    case SolderedRole:
        return w.soldered;
    case SelectedRole:
        return w.selected;
    case X1Role:
        return w.x1;
    case Y1Role:
        return w.y1;
    case Z1Role:
        return w.z1;
    case X2Role:
        return w.x2;
    case Y2Role:
        return w.y2;
    case Z2Role:
        return w.z2;
    case FromPinLabelRole:
        return w.fromPinLabel;
    case ToPinLabelRole:
        return w.toPinLabel;
    case FromPartIdRole:
        return w.fromPartId;
    case ToPartIdRole:
        return w.toPartId;
    case FromNameKeyRole:
        return w.fromNameKey;
    case ToNameKeyRole:
        return w.toNameKey;
    case FromIsBoardRole:
        return w.fromIsBoard;
    case ToIsBoardRole:
        return w.toIsBoard;
    default:
        return {};
    }
}

QHash<int, QByteArray> WireModel::roleNames() const
{
    return {{IdRole, "id"},
            {FromComponentRole, "fromComponent"},
            {FromPinRole, "fromPin"},
            {ToComponentRole, "toComponent"},
            {ToPinRole, "toPin"},
            {ColorRole, "color"},
            {SolderedRole, "soldered"},
            {SelectedRole, "selected"},
            {X1Role, "x1"},
            {Y1Role, "y1"},
            {Z1Role, "z1"},
            {X2Role, "x2"},
            {Y2Role, "y2"},
            {Z2Role, "z2"},
            {FromPinLabelRole, "fromPinLabel"},
            {ToPinLabelRole, "toPinLabel"},
            {FromPartIdRole, "fromPartId"},
            {ToPartIdRole, "toPartId"},
            {FromNameKeyRole, "fromNameKey"},
            {ToNameKeyRole, "toNameKey"},
            {FromIsBoardRole, "fromIsBoard"},
            {ToIsBoardRole, "toIsBoard"}};
}

int WireModel::indexOf(const QString& id) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).id == id)
            return i;
    }
    return -1;
}

const WireData* WireModel::find(const QString& id) const
{
    const int row = indexOf(id);
    return row >= 0 ? &m_items.at(row) : nullptr;
}

const WireData* WireModel::at(int row) const
{
    if (row < 0 || row >= m_items.size())
        return nullptr;
    return &m_items.at(row);
}

void WireModel::resetItems(const QVector<WireData>& items)
{
    beginResetModel();
    m_items = items;
    endResetModel();
}

void WireModel::appendItem(const WireData& item)
{
    beginInsertRows(QModelIndex(), int(m_items.size()), int(m_items.size()));
    m_items.append(item);
    endInsertRows();
}

void WireModel::removeAt(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_items.removeAt(row);
    endRemoveRows();
}

void WireModel::setSoldered(int row, bool soldered)
{
    if (row < 0 || row >= m_items.size())
        return;
    if (m_items.at(row).soldered == soldered)
        return;
    m_items[row].soldered = soldered;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {SolderedRole});
}

void WireModel::setSelected(int row, bool selected)
{
    if (row < 0 || row >= m_items.size())
        return;
    if (m_items.at(row).selected == selected)
        return;
    m_items[row].selected = selected;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {SelectedRole});
}

void WireModel::setGeometry(int row, float x1, float y1, float z1, float x2, float y2, float z2)
{
    if (row < 0 || row >= m_items.size())
        return;
    WireData& w = m_items[row];
    w.x1 = x1;
    w.y1 = y1;
    w.z1 = z1;
    w.x2 = x2;
    w.y2 = y2;
    w.z2 = z2;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {X1Role, Y1Role, Z1Role, X2Role, Y2Role, Z2Role});
}

void WireModel::setMetadata(int row, const WireData& meta)
{
    if (row < 0 || row >= m_items.size())
        return;
    WireData& w = m_items[row];
    w.fromPinLabel = meta.fromPinLabel;
    w.toPinLabel = meta.toPinLabel;
    w.fromPartId = meta.fromPartId;
    w.toPartId = meta.toPartId;
    w.fromNameKey = meta.fromNameKey;
    w.toNameKey = meta.toNameKey;
    w.fromIsBoard = meta.fromIsBoard;
    w.toIsBoard = meta.toIsBoard;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx,
                     {FromPinLabelRole, ToPinLabelRole, FromPartIdRole, ToPartIdRole, FromNameKeyRole,
                      ToNameKeyRole, FromIsBoardRole, ToIsBoardRole});
}

} // namespace swmcu::app
