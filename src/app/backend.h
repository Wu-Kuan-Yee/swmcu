// SPDX-License-Identifier: MIT
#pragma once

#include "sim/firmware.h"

#include <QObject>
#include <QVariantMap>

namespace swmcu::app {

class AppController;
class FirmwareController;
class ProjectController;
class SimulationController;

// Coordinates project, firmware and simulation controllers. QML talks to the
// controllers directly; this class owns the application-level wire-up and
// startup sequence.
class AppBackend : public QObject {
    Q_OBJECT
public:
    AppBackend(AppController* app, ProjectController* project, FirmwareController* firmware,
               SimulationController* sim, QObject* parent = nullptr);

    // Loads the default starter project. Call after QML context properties are
    // registered and before loading the QML scene.
    void start(const QString& exampleId = QString());

private slots:
    void onProjectLoaded();
    void onCircuitChanged();
    void onButtonPressed(const QString& id, bool pressed);
    void onFlashCompleted(const swmcu::sim::FirmwareImage& image, const QVariantMap& ref, const QString& boardId);

private:
    AppController* m_app = nullptr;
    ProjectController* m_project = nullptr;
    FirmwareController* m_firmware = nullptr;
    SimulationController* m_sim = nullptr;
};

} // namespace swmcu::app
