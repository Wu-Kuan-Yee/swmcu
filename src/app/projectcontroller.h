// SPDX-License-Identifier: MIT
#pragma once

#include "projectmodels.h"

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QVector3D>

namespace swmcu::app {

// Owns the editable project: MCU board, components, wires, selection, tools,
// undo/redo and project serialization. Electrical simulation lives elsewhere.
class ProjectController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* components READ components CONSTANT)
    Q_PROPERTY(QAbstractItemModel* wires READ wires CONSTANT)
    Q_PROPERTY(QVariantList examples READ examples NOTIFY examplesChanged)
    Q_PROPERTY(QString projectName READ projectName NOTIFY projectChanged)
    Q_PROPERTY(QString boardId READ boardId NOTIFY projectChanged)
    Q_PROPERTY(QVariantMap firmwareRef READ firmwareRef NOTIFY firmwareRefChanged)
    Q_PROPERTY(QString currentFilePath READ currentFilePath NOTIFY projectChanged)
    Q_PROPERTY(QString tool READ tool NOTIFY toolChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedKind READ selectedKind NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QVariantMap pressedButtons READ pressedButtons NOTIFY pressedButtonsChanged)
    Q_PROPERTY(QString wireStartKey READ wireStartKey NOTIFY wireStartChanged)

public:
    explicit ProjectController(QObject* parent = nullptr);

    QAbstractItemModel* components() const;
    QAbstractItemModel* wires() const;
    QVariantList examples() const { return m_examples; }
    QString projectName() const { return m_projectName; }
    QString boardId() const { return m_boardId; }
    QVariantMap firmwareRef() const { return m_firmwareRef; }
    QString currentFilePath() const { return m_currentFilePath; }
    QString tool() const { return m_tool; }
    QString selectedId() const { return m_selectedId; }
    QString selectedKind() const { return m_selectedKind; }
    QVariantMap selection() const;
    bool dirty() const { return m_dirty; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QVariantMap pressedButtons() const { return m_pressedButtons; }
    QString wireStartKey() const;

    // Project lifecycle. Methods that can fail return an empty string on
    // success or a translated error message on failure.
    Q_INVOKABLE QString loadExample(const QString& id);
    Q_INVOKABLE bool newProject(const QString& boardId, const QString& name = QString());
    Q_INVOKABLE QString openProject(const QUrl& url);
    Q_INVOKABLE QString saveProject(const QUrl& url);
    Q_INVOKABLE QString saveCurrentProject();
    Q_INVOKABLE void setProjectName(const QString& name);
    Q_INVOKABLE void markClean();

    // Editing.
    Q_INVOKABLE QString addComponent(const QString& partId, double x, double z);
    Q_INVOKABLE void beginMove(const QString& id);
    Q_INVOKABLE void moveComponent(const QString& id, double x, double z);
    Q_INVOKABLE void endMove();
    Q_INVOKABLE void nudgeSelected(double dx, double dz);
    Q_INVOKABLE void rotateSelected(double delta = 90.0);
    Q_INVOKABLE void duplicateSelected();
    Q_INVOKABLE void removeSelected();
    Q_INVOKABLE void eraseObject(const QString& kind, const QString& id);
    Q_INVOKABLE void setComponentProperty(const QString& id, const QString& key, const QVariant& value,
                                          bool live = false);
    Q_INVOKABLE void beginLiveEdit();
    Q_INVOKABLE void endLiveEdit();

    // Tools and selection.
    Q_INVOKABLE void setTool(const QString& tool);
    Q_INVOKABLE void selectObject(const QString& kind, const QString& id);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void toggleWirePin(const QString& compId, const QString& pinId);
    Q_INVOKABLE void cancelWire();
    Q_INVOKABLE void toggleSolder(const QString& wireId);
    Q_INVOKABLE void solderAtPin(const QString& compId, const QString& pinId);
    Q_INVOKABLE void solderAll();
    Q_INVOKABLE void setButtonPressed(const QString& id, bool pressed);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // Geometry / pin queries for the 3D layer.
    Q_INVOKABLE QVector3D pinPosition(const QString& compId, const QString& pinId) const;
    Q_INVOKABLE QVariantMap pinMeta(const QString& compId, const QString& pinId) const;
    Q_INVOKABLE QVariantMap componentMeta(const QString& compId) const;
    Q_INVOKABLE QVariantList componentsInfo() const;
    Q_INVOKABLE QVariantList pinsInfo() const;
    Q_INVOKABLE QVariantList wiresInfo() const;

    // Serialization / integration.
    QJsonObject circuitJson() const;
    QJsonObject projectJson() const;
    void setFirmwareRef(const QVariantMap& ref);

signals:
    void projectLoaded();
    void circuitChanged();
    void projectChanged();
    void selectionChanged();
    void toolChanged();
    void historyChanged();
    void dirtyChanged();
    void pressedButtonsChanged();
    void buttonPressedChanged(QString id, bool pressed);
    void wireStartChanged();
    void firmwareRefChanged();
    void examplesChanged();
    void errorOccurred(QString message);

private:
    struct ResolvedPin {
        bool valid = false;
        QVector3D pos;
        QString label;
        QString partId;
        QString nameKey;
        bool isBoard = false;
        QString componentId;
    };

    void loadExamples();
    QString applyProject(const QJsonObject& obj, const QString& filePath, bool emitLoaded);
    QString setCircuitData(const QJsonObject& circuit, bool clearSelection);
    void refreshWireGeometry(bool metadata);
    ResolvedPin resolvePin(const QString& compId, const QString& pinId) const;
    WireData buildWireData(const QString& id, const QString& fromComp, const QString& fromPin,
                           const QString& toComp, const QString& toPin, const QString& color,
                           bool soldered) const;
    void recordUndo(const QJsonObject& before);
    void setDirty(bool dirty);
    void clearSelectionInternal();
    void updateSelectionFlags();
    int componentRow(const QString& id) const;
    int wireRow(const QString& id) const;
    QString nextComponentId();
    QString nextWireId();
    void refreshCounters();
    bool pinExists(const QString& compId, const QString& pinId) const;
    QString defaultWireColor(int index) const;

    ComponentModel* m_components = nullptr;
    WireModel* m_wires = nullptr;
    QVariantList m_examples;
    QString m_projectName = QStringLiteral("Untitled");
    QString m_boardId = QStringLiteral("stm32f103-bluepill");
    QVariantMap m_firmwareRef;
    QString m_currentFilePath;
    QString m_tool = QStringLiteral("select");
    QString m_selectedKind;
    QString m_selectedId;
    bool m_dirty = false;

    QVector<QJsonObject> m_undo;
    QVector<QJsonObject> m_redo;
    static constexpr int kMaxUndo = 80;

    QString m_wireStartComp;
    QString m_wireStartPin;
    QString m_moveId;
    QJsonObject m_moveBefore;
    bool m_moveChanged = false;
    bool m_liveActive = false;
    QJsonObject m_liveSnapshot;
    QVariantMap m_pressedButtons;
};

} // namespace swmcu::app
