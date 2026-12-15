// SPDX-License-Identifier: MIT
#include "backend.h"

#include "appcontroller.h"
#include "firmwarecontroller.h"
#include "i18n.h"
#include "projectcontroller.h"
#include "simulationcontroller.h"
#include "sim/firmware.h"

using namespace swmcu::sim;

namespace swmcu::app {

AppBackend::AppBackend(AppController* app, ProjectController* project, FirmwareController* firmware,
                       SimulationController* sim, QObject* parent)
    : QObject(parent)
    , m_app(app)
    , m_project(project)
    , m_firmware(firmware)
    , m_sim(sim)
{
    connect(m_project, &ProjectController::projectLoaded, this, &AppBackend::onProjectLoaded);
    connect(m_project, &ProjectController::circuitChanged, this, &AppBackend::onCircuitChanged);
    connect(m_project, &ProjectController::buttonPressedChanged, this, &AppBackend::onButtonPressed);
    connect(m_project, &ProjectController::errorOccurred, this,
            [this](const QString& message) { m_app->notify(message, QStringLiteral("error")); });
    connect(m_firmware, &FirmwareController::errorOccurred, this,
            [this](const QString& message) { m_app->notify(message, QStringLiteral("error")); });
    connect(m_firmware, &FirmwareController::flashCompleted, this, &AppBackend::onFlashCompleted);
    connect(m_sim, &SimulationController::errorOccurred, this,
            [this](const QString& message) { m_app->notify(message, QStringLiteral("error")); });

    connect(m_app, &AppController::turboChanged, m_sim, [this]() { m_sim->setTurbo(m_app->turbo()); });
    connect(m_app, &AppController::autoRunChanged, m_sim, [this]() { m_sim->setAutoRun(m_app->autoRun()); });
    connect(m_app, &AppController::serialTimestampsChanged, m_sim,
            [this]() { m_sim->setSerialTimestamps(m_app->serialTimestamps()); });
}

void AppBackend::start(const QString& exampleId)
{
    m_sim->setTurbo(m_app->turbo());
    m_sim->setAutoRun(m_app->autoRun());
    m_sim->setSerialTimestamps(m_app->serialTimestamps());

    const QString id = exampleId.isEmpty() ? QStringLiteral("stm32-blinky") : exampleId;
    QString err = m_project->loadExample(id);
    if (!err.isEmpty() && id != QLatin1String("stm32-blinky")) {
        m_app->notify(err, QStringLiteral("error"));
        err = m_project->loadExample(QStringLiteral("stm32-blinky"));
    }
    if (!err.isEmpty()) {
        m_app->notify(err, QStringLiteral("error"));
        m_project->newProject(QStringLiteral("stm32f103-bluepill"));
    }
}

void AppBackend::onProjectLoaded()
{
    FirmwareImage image;
    QString error;
    const bool ok = m_firmware->adoptProjectFirmware(m_project->firmwareRef(), m_project->boardId(), &image, &error);
    if (!ok && !error.isEmpty())
        m_app->notify(error, QStringLiteral("error"));
    m_sim->setTurbo(m_app->turbo());
    m_sim->setAutoRun(m_app->autoRun());
    m_sim->loadProject(m_project->projectJson(), (ok && image.valid) ? image : FirmwareImage());
}

void AppBackend::onCircuitChanged()
{
    m_sim->updateCircuit(m_project->circuitJson());
}

void AppBackend::onButtonPressed(const QString& id, bool pressed)
{
    m_sim->setButtonPressed(id, pressed);
}

void AppBackend::onFlashCompleted(const FirmwareImage& image, const QVariantMap& ref, const QString& boardId)
{
    if (ref.contains(QStringLiteral("builtin")) && m_project->boardId() != boardId) {
        // Built-in firmware for another MCU: load its complete demo project.
        const QString id = ref.value(QStringLiteral("builtin")).toString();
        const QVariantList items = m_firmware->items();
        QString projectId;
        for (const QVariant& v : items) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("id")).toString() == id) {
                projectId = m.value(QStringLiteral("projectId")).toString();
                break;
            }
        }
        if (!projectId.isEmpty()) {
            const QString err = m_project->loadExample(projectId);
            if (err.isEmpty())
                return;
            m_app->notify(err, QStringLiteral("error"));
        }
        return;
    }
    m_project->setFirmwareRef(ref);
    m_sim->loadFirmwareAndRun(image);
}

} // namespace swmcu::app
