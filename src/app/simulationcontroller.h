// SPDX-License-Identifier: MIT
#pragma once

#include "sim/firmware.h"

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace swmcu::sim {
class Machine;
}

namespace swmcu::app {

// Runs the simulation on a dedicated worker thread and exposes throttled
// snapshots (30 Hz) to QML. Commands are queued so the UI thread never blocks on
// the simulator.
class SimulationController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool faulted READ faulted NOTIFY stateChanged)
    Q_PROPERTY(QString faultMessage READ faultMessage NOTIFY stateChanged)
    Q_PROPERTY(bool hasFirmware READ hasFirmware NOTIFY firmwareChanged)
    Q_PROPERTY(QString firmwareName READ firmwareName NOTIFY firmwareChanged)
    Q_PROPERTY(QString boardId READ boardId NOTIFY firmwareChanged)
    Q_PROPERTY(quint32 clockHz READ clockHz NOTIFY firmwareChanged)
    Q_PROPERTY(uint flashUsed READ flashUsed NOTIFY firmwareChanged)
    Q_PROPERTY(uint flashSize READ flashSize NOTIFY firmwareChanged)
    Q_PROPERTY(quint64 cycles READ cycles NOTIFY telemetryChanged)
    Q_PROPERTY(double simTimeMs READ simTimeMs NOTIFY telemetryChanged)
    Q_PROPERTY(double speed READ speed NOTIFY telemetryChanged)
    Q_PROPERTY(double realtimeFactor READ realtimeFactor NOTIFY telemetryChanged)
    Q_PROPERTY(bool shortCircuit READ shortCircuit NOTIFY telemetryChanged)
    Q_PROPERTY(bool onboardLedOn READ onboardLedOn NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantMap cpuState READ cpuState NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantMap deviceStates READ deviceStates NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList pinStates READ pinStates NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList traces READ traces NOTIFY telemetryChanged)
    Q_PROPERTY(QString serialText READ serialText NOTIFY serialChanged)
    Q_PROPERTY(bool serialTimestamps READ serialTimestamps WRITE setSerialTimestamps NOTIFY serialTimestampsChanged)
    Q_PROPERTY(bool turbo READ turbo WRITE setTurbo NOTIFY turboChanged)

public:
    explicit SimulationController(QObject* parent = nullptr);
    ~SimulationController() override;

    QString state() const { return m_state; }
    bool running() const { return m_state == QLatin1String("running"); }
    bool faulted() const { return m_state == QLatin1String("fault"); }
    QString faultMessage() const { return m_faultMessage; }
    bool hasFirmware() const { return m_hasFirmware; }
    QString firmwareName() const { return m_firmwareName; }
    QString boardId() const { return m_boardId; }
    quint32 clockHz() const { return m_clockHz; }
    uint flashUsed() const { return m_flashUsed; }
    uint flashSize() const { return m_flashSize; }
    quint64 cycles() const { return m_cycles; }
    double simTimeMs() const { return m_simTimeMs; }
    double speed() const { return m_speed; }
    double realtimeFactor() const { return m_realtimeFactor; }
    bool shortCircuit() const { return m_shortCircuit; }
    bool onboardLedOn() const { return m_onboardLedOn; }
    QVariantMap cpuState() const { return m_cpuState; }
    QVariantMap deviceStates() const { return m_deviceStates; }
    QVariantList pinStates() const { return m_pinStates; }
    QVariantList traces() const { return m_traces; }
    QString serialText() const { return m_serialText; }
    bool serialTimestamps() const { return m_serialTimestamps; }
    void setSerialTimestamps(bool enabled);
    bool turbo() const { return m_turbo; }
    void setTurbo(bool enabled);

    // Application-level API (called by the backend on the UI thread).
    void loadProject(const QJsonObject& project, const sim::FirmwareImage& image);
    void updateCircuit(const QJsonObject& project);
    void loadFirmwareAndRun(const sim::FirmwareImage& image);
    void setAutoRun(bool enabled);

    Q_INVOKABLE void start();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void toggleRun();
    Q_INVOKABLE void reset();
    Q_INVOKABLE void setButtonPressed(const QString& componentId, bool pressed);
    Q_INVOKABLE void sendSerial(const QString& text);
    Q_INVOKABLE void clearSerial();

signals:
    void stateChanged();
    void firmwareChanged();
    void telemetryChanged();
    void serialChanged();
    void serialTimestampsChanged();
    void turboChanged();
    void errorOccurred(QString message);

private:
    enum class CommandType {
        Configure,
        UpdateCircuit,
        LoadFirmware,
        Reset,
        Start,
        Pause,
        SetButton,
        SerialInput,
        SetTurbo,
        SetAutoRun,
        ClearSerial,
    };

    struct Command {
        CommandType type = CommandType::Pause;
        QJsonObject project;
        sim::FirmwareImage image;
        bool flag = false;
        QString text;
        QByteArray bytes;
    };

    struct Snapshot {
        quint64 seq = 0;
        QString state = QStringLiteral("empty");
        QString faultMessage;
        bool hasFirmware = false;
        QString firmwareName;
        QString boardId;
        quint32 clockHz = 0;
        uint flashUsed = 0;
        uint flashSize = 0;
        quint64 cycles = 0;
        double simTimeMs = 0.0;
        double speed = 0.0;
        double realtimeFactor = 0.0;
        bool shortCircuit = false;
        bool onboardLedOn = false;
        uint resetEpoch = 0;
        QVariantMap cpuState;
        QVariantMap deviceStates;
        QVariantList pinStates;
        QVariantList traces;
        QByteArray serialDelta;
        QString error;
    };

    struct SerialEntry {
        double timeMs = 0.0;
        QString text;
        bool tx = false;
    };

    void pushCommand(Command cmd);
    void workerLoop();
    void publishSnapshot(sim::Machine& machine, const QString& state, bool running, bool hasFirmware,
                         double speed, double realtimeFactor, const QString& error);
    void pollSnapshot();
    void appendSerial(const QByteArray& bytes);
    void appendSerialEntry(const QString& text, bool tx);
    void rebuildSerialText();
    QString formatSerialTime(double ms) const;

    std::thread m_thread;
    std::atomic<bool> m_stop{false};
    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<Command> m_commands;
    Snapshot m_shared;
    quint64 m_sharedSeq = 0;

    QTimer* m_pollTimer = nullptr;
    quint64 m_lastSeq = 0;
    QString m_state = QStringLiteral("empty");
    QString m_faultMessage;
    bool m_hasFirmware = false;
    QString m_firmwareName;
    QString m_boardId;
    quint32 m_clockHz = 0;
    uint m_flashUsed = 0;
    uint m_flashSize = 0;
    quint64 m_cycles = 0;
    double m_simTimeMs = 0.0;
    double m_speed = 0.0;
    double m_realtimeFactor = 0.0;
    bool m_shortCircuit = false;
    bool m_onboardLedOn = false;
    QVariantMap m_cpuState;
    QVariantMap m_deviceStates;
    QVariantList m_pinStates;
    QVariantList m_traces;
    uint m_lastResetEpoch = 0;
    QString m_lastError;
    bool m_turbo = false;
    bool m_autoRun = true;

    QVector<SerialEntry> m_serialEntries;
    QString m_serialPartial;
    QString m_serialText;
    bool m_serialTimestamps = true;
    double m_serialTimeMs = 0.0;
};

} // namespace swmcu::app
