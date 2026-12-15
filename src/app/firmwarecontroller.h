// SPDX-License-Identifier: MIT
#pragma once

#include "sim/firmware.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace swmcu::app {

// Owns the firmware hub: built-in demo images, user-imported firmware and the
// progress of a flash operation. Firmware bytes never leave this process.
class FirmwareController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QString activeId READ activeId NOTIFY activeChanged)
    Q_PROPERTY(QVariantMap activeItem READ activeItem NOTIFY activeChanged)
    Q_PROPERTY(QString targetBoard READ targetBoard NOTIFY targetBoardChanged)
    Q_PROPERTY(QString flashState READ flashState NOTIFY flashStateChanged)
    Q_PROPERTY(double flashProgress READ flashProgress NOTIFY flashStateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY flashStateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY flashStateChanged)

public:
    explicit FirmwareController(QObject* parent = nullptr);

    QVariantList items() const;
    QString activeId() const { return m_activeId; }
    QVariantMap activeItem() const;
    QString targetBoard() const { return m_targetBoard; }
    QString flashState() const { return m_flashState; }
    double flashProgress() const { return m_flashProgress; }
    bool busy() const { return m_busy; }
    QString lastError() const { return m_lastError; }

    // Called by the application backend when the project changes.
    void setTargetBoard(const QString& boardId);
    bool adoptProjectFirmware(const QVariantMap& ref, const QString& boardId, sim::FirmwareImage* outImage,
                              QString* error);

    Q_INVOKABLE QString importFirmware(const QUrl& url, const QString& boardId, const QString& format = QString(),
                                       int loadAddress = 0);
    Q_INVOKABLE void selectFirmware(const QString& id);
    Q_INVOKABLE void flashSelected();
    Q_INVOKABLE void removeFirmware(const QString& id);
    Q_INVOKABLE void clearFlashState();
    Q_INVOKABLE QString formatHint() const;

signals:
    void itemsChanged();
    void activeChanged();
    void targetBoardChanged();
    void flashStateChanged();
    void errorOccurred(QString message);
    void flashStarted();
    void flashCompleted(const swmcu::sim::FirmwareImage& image, const QVariantMap& ref, const QString& boardId);

private:
    struct Item {
        QString id;
        QString name;
        QString nameKey;
        QString descKey;
        QString boardId;
        QString projectId;
        QString source; // builtin, imported, embedded
        QString format;
        QString resourcePath;
        QByteArray bytes;
        uint32_t loadAddress = 0;
        uint32_t size = 0;
        uint32_t crc = 0;
        bool hasEntry = false;
        uint32_t entry = 0;
        bool valid = false;
    };

    void loadBuiltinManifest();
    QString validateAndDecode(const Item& item, const QString& boardId, sim::FirmwareImage* out,
                              uint32_t loadAddressOverride = 0) const;
    QVariantMap itemToVariant(const Item& item) const;
    const Item* findItem(const QString& id) const;
    Item* findItemMutable(const QString& id);
    QVariantMap embeddedRef(const Item& item) const;
    void setFlashState(const QString& state, double progress, const QString& error = QString());
    void startProgress(const sim::FirmwareImage& image, const QVariantMap& ref, const QString& boardId);
    void finishProgress();

    QVector<Item> m_items;
    QString m_activeId;
    QString m_targetBoard;
    QString m_flashState = QStringLiteral("idle");
    double m_flashProgress = 0.0;
    bool m_busy = false;
    QString m_lastError;

    sim::FirmwareImage m_pendingImage;
    QVariantMap m_pendingRef;
    QString m_pendingBoard;
    QTimer m_flashTimer;
    int m_flashStep = 0;
};

} // namespace swmcu::app
