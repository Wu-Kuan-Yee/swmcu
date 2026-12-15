// SPDX-License-Identifier: MIT
#include "simulationcontroller.h"

#include "sim/machine.h"

#include <QDateTime>
#include <QMetaObject>

#include <algorithm>
#include <chrono>

using namespace swmcu::sim;

namespace swmcu::app {

namespace {
constexpr auto kSnapshotInterval = std::chrono::milliseconds(33);
constexpr int kMaxSerialEntries = 800;
} // namespace

SimulationController::SimulationController(QObject* parent)
    : QObject(parent)
{
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(33);
    m_pollTimer->setTimerType(Qt::PreciseTimer);
    connect(m_pollTimer, &QTimer::timeout, this, &SimulationController::pollSnapshot);
    m_pollTimer->start();
    m_thread = std::thread([this]() { workerLoop(); });
}

SimulationController::~SimulationController()
{
    m_stop.store(true);
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

void SimulationController::pushCommand(Command cmd)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_commands.push_back(std::move(cmd));
    }
    m_cv.notify_all();
}

void SimulationController::loadProject(const QJsonObject& project, const FirmwareImage& image)
{
    Command cmd;
    cmd.type = CommandType::Configure;
    cmd.project = project;
    cmd.image = image;
    cmd.flag = m_autoRun;
    pushCommand(std::move(cmd));
}

void SimulationController::updateCircuit(const QJsonObject& project)
{
    Command cmd;
    cmd.type = CommandType::UpdateCircuit;
    cmd.project = project;
    pushCommand(std::move(cmd));
}

void SimulationController::loadFirmwareAndRun(const FirmwareImage& image)
{
    Command cmd;
    cmd.type = CommandType::LoadFirmware;
    cmd.image = image;
    cmd.flag = true;
    pushCommand(std::move(cmd));
}

void SimulationController::setAutoRun(bool enabled)
{
    m_autoRun = enabled;
    Command cmd;
    cmd.type = CommandType::SetAutoRun;
    cmd.flag = enabled;
    pushCommand(std::move(cmd));
}

void SimulationController::start()
{
    if (m_state == QLatin1String("paused")) {
        Command cmd;
        cmd.type = CommandType::Start;
        pushCommand(std::move(cmd));
    }
}

void SimulationController::pause()
{
    if (m_state == QLatin1String("running")) {
        Command cmd;
        cmd.type = CommandType::Pause;
        pushCommand(std::move(cmd));
    }
}

void SimulationController::toggleRun()
{
    if (m_state == QLatin1String("running")) {
        pause();
    } else if (m_state == QLatin1String("paused")) {
        start();
    } else if (m_state == QLatin1String("fault")) {
        reset();
    }
}

void SimulationController::reset()
{
    Command cmd;
    cmd.type = CommandType::Reset;
    cmd.flag = (m_state != QLatin1String("paused"));
    pushCommand(std::move(cmd));
}

void SimulationController::setButtonPressed(const QString& componentId, bool pressed)
{
    Command cmd;
    cmd.type = CommandType::SetButton;
    cmd.text = componentId;
    cmd.flag = pressed;
    pushCommand(std::move(cmd));
}

void SimulationController::sendSerial(const QString& text)
{
    if (text.isEmpty())
        return;
    QString line = text;
    if (!line.endsWith(QLatin1Char('\n')))
        line.append(QLatin1Char('\n'));
    appendSerialEntry(line.trimmed(), true);
    rebuildSerialText();
    emit serialChanged();
    Command cmd;
    cmd.type = CommandType::SerialInput;
    cmd.bytes = line.toUtf8();
    pushCommand(std::move(cmd));
}

void SimulationController::clearSerial()
{
    m_serialEntries.clear();
    m_serialPartial.clear();
    m_serialText.clear();
    emit serialChanged();
    Command cmd;
    cmd.type = CommandType::ClearSerial;
    pushCommand(std::move(cmd));
}

void SimulationController::setSerialTimestamps(bool enabled)
{
    if (m_serialTimestamps == enabled)
        return;
    m_serialTimestamps = enabled;
    rebuildSerialText();
    emit serialTimestampsChanged();
    emit serialChanged();
}

void SimulationController::setTurbo(bool enabled)
{
    if (m_turbo == enabled)
        return;
    m_turbo = enabled;
    Command cmd;
    cmd.type = CommandType::SetTurbo;
    cmd.flag = enabled;
    pushCommand(std::move(cmd));
    emit turboChanged();
}

QString SimulationController::formatSerialTime(double ms) const
{
    const qint64 total = qint64(ms);
    const qint64 minutes = total / 60000;
    const qint64 seconds = (total / 1000) % 60;
    const qint64 millis = total % 1000;
    return QStringLiteral("%1:%2.%3")
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'))
        .arg(millis, 3, 10, QLatin1Char('0'));
}

void SimulationController::rebuildSerialText()
{
    QString out;
    out.reserve(m_serialText.size() + 128);
    for (const SerialEntry& e : m_serialEntries) {
        if (m_serialTimestamps)
            out += QStringLiteral("[%1] ").arg(formatSerialTime(e.timeMs));
        if (e.tx)
            out += QStringLiteral("> ");
        out += e.text;
        out += QLatin1Char('\n');
    }
    if (!m_serialPartial.isEmpty()) {
        if (m_serialTimestamps)
            out += QStringLiteral("[%1] ").arg(formatSerialTime(m_serialTimeMs));
        out += m_serialPartial;
    }
    m_serialText = out;
}

void SimulationController::appendSerialEntry(const QString& text, bool tx)
{
    SerialEntry e;
    e.timeMs = m_serialTimeMs;
    e.text = text;
    e.tx = tx;
    m_serialEntries.append(e);
    if (m_serialEntries.size() > kMaxSerialEntries)
        m_serialEntries.remove(0, m_serialEntries.size() - kMaxSerialEntries);
}

void SimulationController::appendSerial(const QByteArray& bytes)
{
    if (bytes.isEmpty())
        return;
    const QString chunk = QString::fromUtf8(bytes);
    for (QChar ch : chunk) {
        if (ch == QLatin1Char('\r'))
            continue;
        if (ch == QLatin1Char('\n')) {
            appendSerialEntry(m_serialPartial, false);
            m_serialPartial.clear();
        } else {
            m_serialPartial.append(ch);
            if (m_serialPartial.size() > 4096) {
                appendSerialEntry(m_serialPartial, false);
                m_serialPartial.clear();
            }
        }
    }
    rebuildSerialText();
}

void SimulationController::publishSnapshot(Machine& machine, const QString& state, bool running, bool hasFirmware,
                                           double speed, double realtimeFactor, const QString& error)
{
    Q_UNUSED(running);
    Snapshot s;
    s.state = state;
    s.faultMessage = machine.faultMessage();
    s.hasFirmware = hasFirmware;
    s.firmwareName = machine.firmwareName();
    s.boardId = machine.boardId();
    s.clockHz = machine.clockHz();
    s.flashUsed = machine.flashUsed();
    s.flashSize = machine.board() ? machine.board()->flashSize : 0;
    s.cycles = machine.cycles();
    s.simTimeMs = double(machine.simTimeUs()) / 1000.0;
    s.speed = speed;
    s.realtimeFactor = realtimeFactor;
    s.shortCircuit = machine.shortCircuit();
    s.onboardLedOn = machine.onboardLedOn();
    s.resetEpoch = machine.resetEpoch();
    s.cpuState = machine.cpuState();
    s.deviceStates = machine.deviceStates();
    s.pinStates = machine.pinStates();
    s.serialDelta = machine.takeSerial();
    machine.sampleTraces();
    s.traces = machine.traces();
    s.error = error;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        s.seq = ++m_sharedSeq;
        m_shared = std::move(s);
    }
    m_cv.notify_all();
}

void SimulationController::workerLoop()
{
    Machine machine;
    bool hasFirmware = false;
    bool running = false;
    bool turbo = false;
    bool autoRun = true;
    FirmwareImage currentImage;
    QJsonObject lastProject;

    auto now = std::chrono::steady_clock::now();
    auto lastPublish = now;
    auto lastSpeedTime = now;
    quint64 lastSpeedCycles = 0;
    double measuredSpeed = 0.0;
    double measuredFactor = 0.0;
    QString pendingError;

    while (true) {
        std::deque<Command> commands;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            if (!running) {
                m_cv.wait_for(lock, std::chrono::milliseconds(5),
                              [this]() { return m_stop.load() || !m_commands.empty(); });
            }
            if (m_stop.load() && m_commands.empty())
                break;
            commands.swap(m_commands);
        }
        if (m_stop.load())
            break;

        bool forcePublish = false;
        for (Command& cmd : commands) {
            switch (cmd.type) {
            case CommandType::Configure: {
                QString err;
                const FirmwareImage& img = cmd.image;
                const bool ok = machine.configure(cmd.project, img.valid ? &img : nullptr, &err);
                hasFirmware = ok && img.valid;
                currentImage = img;
                lastProject = cmd.project;
                running = hasFirmware && cmd.flag;
                measuredSpeed = 0.0;
                measuredFactor = 0.0;
                if (!ok)
                    pendingError = err;
                forcePublish = true;
                break;
            }
            case CommandType::UpdateCircuit: {
                lastProject = cmd.project;
                if (!machine.applyCircuit(cmd.project)) {
                    const bool wasRunning = running;
                    QString err;
                    FirmwareImage* img = hasFirmware ? &currentImage : nullptr;
                    const bool ok = machine.configure(cmd.project, img, &err);
                    hasFirmware = ok && hasFirmware;
                    running = ok && wasRunning && hasFirmware;
                    if (!ok)
                        pendingError = err;
                }
                forcePublish = true;
                break;
            }
            case CommandType::LoadFirmware: {
                QString err;
                const bool ok = machine.loadFirmware(cmd.image, &err);
                if (ok) {
                    hasFirmware = true;
                    currentImage = cmd.image;
                    running = cmd.flag;
                    measuredSpeed = 0.0;
                    measuredFactor = 0.0;
                } else {
                    pendingError = err;
                }
                forcePublish = true;
                break;
            }
            case CommandType::Reset: {
                if (hasFirmware) {
                    machine.reset();
                    running = cmd.flag;
                    measuredSpeed = 0.0;
                    measuredFactor = 0.0;
                }
                forcePublish = true;
                break;
            }
            case CommandType::Start: {
                if (hasFirmware && !machine.isFaulted()) {
                    running = true;
                    forcePublish = true;
                }
                break;
            }
            case CommandType::Pause: {
                running = false;
                forcePublish = true;
                break;
            }
            case CommandType::SetButton: {
                machine.setButtonPressed(cmd.text, cmd.flag);
                forcePublish = true;
                break;
            }
            case CommandType::SerialInput: {
                machine.feedSerial(cmd.bytes);
                break;
            }
            case CommandType::SetTurbo: {
                turbo = cmd.flag;
                break;
            }
            case CommandType::SetAutoRun: {
                autoRun = cmd.flag;
                Q_UNUSED(autoRun);
                break;
            }
            case CommandType::ClearSerial: {
                machine.takeSerial();
                forcePublish = true;
                break;
            }
            }
        }

        if (running && hasFirmware) {
            if (machine.isFaulted()) {
                running = false;
                forcePublish = true;
            } else {
                const quint32 hz = machine.clockHz();
                const uint64_t slice = turbo ? qMax<uint64_t>(hz / 250u, 5000u) : qMax<uint64_t>(hz / 1000u, 1000u);
                const auto sliceStart = std::chrono::steady_clock::now();
                machine.runCycles(slice);
                if (machine.isFaulted()) {
                    running = false;
                    forcePublish = true;
                }
                now = std::chrono::steady_clock::now();
                if (!turbo) {
                    const auto target = sliceStart + std::chrono::milliseconds(1);
                    if (now < target) {
                        std::this_thread::sleep_until(target);
                        now = std::chrono::steady_clock::now();
                    }
                }
            }
        } else {
            now = std::chrono::steady_clock::now();
        }

        const bool due = (now - lastPublish) >= kSnapshotInterval;
        const bool shouldPublish = forcePublish || (running && hasFirmware && due)
                                   || (!running && !forcePublish && false);
        if (shouldPublish) {
            if (running && hasFirmware) {
                const double dt = std::chrono::duration<double>(now - lastSpeedTime).count();
                if (dt > 0.001) {
                    measuredSpeed = double(machine.cycles() - lastSpeedCycles) / dt;
                    const double hz = double(machine.clockHz());
                    measuredFactor = hz > 0.0 ? measuredSpeed / hz : 0.0;
                }
            } else {
                measuredSpeed = 0.0;
                measuredFactor = 0.0;
            }
            QString state;
            if (!hasFirmware)
                state = QStringLiteral("empty");
            else if (machine.isFaulted())
                state = QStringLiteral("fault");
            else if (running)
                state = QStringLiteral("running");
            else
                state = QStringLiteral("paused");
            const QString err = pendingError;
            pendingError.clear();
            publishSnapshot(machine, state, running, hasFirmware, measuredSpeed, measuredFactor, err);
            lastPublish = now;
            lastSpeedTime = now;
            lastSpeedCycles = machine.cycles();
        }
    }
}

void SimulationController::pollSnapshot()
{
    Snapshot s;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_sharedSeq == m_lastSeq)
            return;
        m_lastSeq = m_sharedSeq;
        s = m_shared;
    }

    const bool stateDidChange = (s.state != m_state) || (s.faultMessage != m_faultMessage);
    const bool firmwareDidChange = (s.hasFirmware != m_hasFirmware) || (s.firmwareName != m_firmwareName)
                                   || (s.boardId != m_boardId) || (s.clockHz != m_clockHz)
                                   || (s.flashUsed != m_flashUsed) || (s.flashSize != m_flashSize);

    m_state = s.state;
    m_faultMessage = s.faultMessage;
    m_hasFirmware = s.hasFirmware;
    m_firmwareName = s.firmwareName;
    m_boardId = s.boardId;
    m_clockHz = s.clockHz;
    m_flashUsed = s.flashUsed;
    m_flashSize = s.flashSize;
    m_cycles = s.cycles;
    m_simTimeMs = s.simTimeMs;
    m_speed = s.speed;
    m_realtimeFactor = s.realtimeFactor;
    m_shortCircuit = s.shortCircuit;
    m_onboardLedOn = s.onboardLedOn;
    m_cpuState = s.cpuState;
    m_deviceStates = s.deviceStates;
    m_pinStates = s.pinStates;
    m_traces = s.traces;

    bool serialChangedNow = false;
    m_serialTimeMs = s.simTimeMs;
    if (s.resetEpoch != m_lastResetEpoch) {
        m_lastResetEpoch = s.resetEpoch;
        m_serialEntries.clear();
        m_serialPartial.clear();
        m_serialText.clear();
        serialChangedNow = true;
    }
    if (!s.serialDelta.isEmpty()) {
        appendSerial(s.serialDelta);
        serialChangedNow = true;
    }

    if (!s.error.isEmpty() && s.error != m_lastError) {
        m_lastError = s.error;
        emit errorOccurred(s.error);
    } else if (s.error.isEmpty()) {
        m_lastError.clear();
    }

    if (stateDidChange)
        emit stateChanged();
    if (firmwareDidChange)
        emit firmwareChanged();
    if (serialChangedNow)
        emit serialChanged();
    emit telemetryChanged();
}

} // namespace swmcu::app
