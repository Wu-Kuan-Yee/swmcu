// SPDX-License-Identifier: MIT
#pragma once

#include <QQuick3DGeometry>
#include <QVector3D>

namespace swmcu::scene {

// Procedural jumper-wire tube. The geometry is generated in world space, so a
// Model using it must stay at position (0, 0, 0) with no rotation or scale.
//
// The tube follows a cubic Bezier arc that leaves both endpoints upward and
// bows gently to one side (the side is derived from `seed`), which gives the
// wires a natural hand-routed look. Endpoints land exactly on `start` and
// `end`.
class WireGeometry : public QQuick3DGeometry
{
    Q_OBJECT
    Q_PROPERTY(QVector3D start READ start WRITE setStart NOTIFY startChanged)
    Q_PROPERTY(QVector3D end READ end WRITE setEnd NOTIFY endChanged)
    Q_PROPERTY(float radius READ radius WRITE setRadius NOTIFY radiusChanged)
    Q_PROPERTY(float arch READ arch WRITE setArch NOTIFY archChanged)
    Q_PROPERTY(int seed READ seed WRITE setSeed NOTIFY seedChanged)

public:
    explicit WireGeometry(QQuick3DObject* parent = nullptr);

    QVector3D start() const { return m_start; }
    void setStart(const QVector3D& value);

    QVector3D end() const { return m_end; }
    void setEnd(const QVector3D& value);

    float radius() const { return m_radius; }
    void setRadius(float value);

    // Multiplier for the arch height (1.0 is the default look).
    float arch() const { return m_arch; }
    void setArch(float value);

    int seed() const { return m_seed; }
    void setSeed(int value);

    // Centerline point for t in [0, 1], in world space. Used by the QML layer
    // for accurate screen-space wire picking.
    Q_INVOKABLE QVector3D pointAt(float t) const;

    // World-space bounding box of the generated tube.
    Q_INVOKABLE QVector3D boundsMinimum() const { return m_boundsMin; }
    Q_INVOKABLE QVector3D boundsMaximum() const { return m_boundsMax; }

signals:
    void startChanged();
    void endChanged();
    void radiusChanged();
    void archChanged();
    void seedChanged();

private:
    struct Curve {
        QVector3D p0;
        QVector3D p1;
        QVector3D p2;
        QVector3D p3;
    };

    Curve computeCurve() const;
    void rebuild();

    QVector3D m_start{0.0f, 0.0f, 0.0f};
    QVector3D m_end{1.0f, 0.5f, 0.0f};
    float m_radius = 0.06f;
    float m_arch = 1.0f;
    int m_seed = 0;

    QVector3D m_boundsMin;
    QVector3D m_boundsMax;
};

} // namespace swmcu::scene
