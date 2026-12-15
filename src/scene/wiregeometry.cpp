// SPDX-License-Identifier: MIT
#include "wiregeometry.h"

#include <QtMath>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace swmcu::scene {

namespace {

constexpr int kRadialSegments = 10;
constexpr float kMinArch = 0.45f;
constexpr float kDeskClearance = 0.16f;
constexpr float kPi = 3.14159265358979323846f;

QVector3D bezierPoint(const QVector3D& p0, const QVector3D& p1, const QVector3D& p2, const QVector3D& p3, float t)
{
    const float u = 1.0f - t;
    const float b0 = u * u * u;
    const float b1 = 3.0f * u * u * t;
    const float b2 = 3.0f * u * t * t;
    const float b3 = t * t * t;
    return p0 * b0 + p1 * b1 + p2 * b2 + p3 * b3;
}

QVector3D bezierTangent(const QVector3D& p0, const QVector3D& p1, const QVector3D& p2, const QVector3D& p3,
                        float t)
{
    const float u = 1.0f - t;
    return (p1 - p0) * (3.0f * u * u) + (p2 - p1) * (6.0f * u * t) + (p3 - p2) * (3.0f * t * t);
}

} // namespace

WireGeometry::WireGeometry(QQuick3DObject* parent)
    : QQuick3DGeometry(parent)
{
    rebuild();
}

void WireGeometry::setStart(const QVector3D& value)
{
    if (m_start == value)
        return;
    m_start = value;
    emit startChanged();
    rebuild();
}

void WireGeometry::setEnd(const QVector3D& value)
{
    if (m_end == value)
        return;
    m_end = value;
    emit endChanged();
    rebuild();
}

void WireGeometry::setRadius(float value)
{
    const float clamped = qBound(0.015f, value, 0.20f);
    if (qFuzzyCompare(m_radius, clamped))
        return;
    m_radius = clamped;
    emit radiusChanged();
    rebuild();
}

void WireGeometry::setArch(float value)
{
    const float clamped = qBound(0.35f, value, 2.5f);
    if (qFuzzyCompare(m_arch, clamped))
        return;
    m_arch = clamped;
    emit archChanged();
    rebuild();
}

void WireGeometry::setSeed(int value)
{
    if (m_seed == value)
        return;
    m_seed = value;
    emit seedChanged();
    rebuild();
}

WireGeometry::Curve WireGeometry::computeCurve() const
{
    Curve c;
    c.p0 = m_start;
    c.p3 = m_end;

    const float dx = m_end.x() - m_start.x();
    const float dz = m_end.z() - m_start.z();
    const float horiz = std::hypot(dx, dz);

    QVector3D dirH(1.0f, 0.0f, 0.0f);
    if (horiz > 1e-4f)
        dirH = QVector3D(dx / horiz, 0.0f, dz / horiz);
    // Horizontal normal of the chord; wires bow along this axis.
    const QVector3D side(dirH.z(), 0.0f, -dirH.x());

    // Deterministic per-wire variation from the seed.
    const quint32 h = quint32(m_seed) * 2654435761u + 0x9e3779b9u;
    const float s1 = float((h >> 8) & 0xFFu) / 255.0f;
    const float s2 = float((h >> 16) & 0xFFu) / 255.0f;
    const float sideSign = (h & 1u) ? 1.0f : -1.0f;

    const float archHeight = qBound(kMinArch, 0.35f + 0.085f * horiz, 2.6f) * m_arch * (0.88f + 0.24f * s1);
    const float bow = qMin(0.95f, 0.16f + 0.12f * horiz) * (0.50f + 0.50f * s2)
                      * qBound(0.25f, horiz / 2.0f, 1.0f) * sideSign;

    // Control points lift off vertically out of the pins and lean slightly
    // toward the other endpoint, so the cable never kinks at the ends.
    c.p1 = m_start + QVector3D(0.0f, archHeight, 0.0f) + side * bow + dirH * (horiz * 0.12f);
    c.p2 = m_end + QVector3D(0.0f, archHeight, 0.0f) + side * bow - dirH * (horiz * 0.12f);

    // Never let the control cage pull the tube below the desk.
    const float floorY = qMax(m_start.y(), m_end.y());
    if (m_start.y() < kDeskClearance || m_end.y() < kDeskClearance) {
        c.p0.setY(qMax(m_start.y(), kDeskClearance));
        c.p3.setY(qMax(m_end.y(), kDeskClearance));
    }
    c.p1.setY(qMax(c.p1.y(), floorY + 0.12f));
    c.p2.setY(qMax(c.p2.y(), floorY + 0.12f));
    return c;
}

QVector3D WireGeometry::pointAt(float t) const
{
    const Curve c = computeCurve();
    return bezierPoint(c.p0, c.p1, c.p2, c.p3, qBound(0.0f, t, 1.0f));
}

void WireGeometry::rebuild()
{
    clear();

    const Curve c = computeCurve();
    const QVector3D chord = c.p3 - c.p0;
    const float span = chord.length();

    // Degenerate wire (pins almost on top of each other): keep an empty mesh
    // with a valid bounds box so picking stays well-defined.
    if (span < 0.02f) {
        m_boundsMin = c.p0 - QVector3D(0.05f, 0.05f, 0.05f);
        m_boundsMax = c.p0 + QVector3D(0.05f, 0.05f, 0.05f);
        setBounds(m_boundsMin, m_boundsMax);
        setPrimitiveType(QQuick3DGeometry::PrimitiveType::Triangles);
        update();
        return;
    }

    const float horiz = std::hypot(chord.x(), chord.z());
    QVector3D dirH(1.0f, 0.0f, 0.0f);
    if (horiz > 1e-4f)
        dirH = QVector3D(chord.x() / horiz, 0.0f, chord.z() / horiz);
    const QVector3D side(dirH.z(), 0.0f, -dirH.x());

    const int lengthSegments = qBound(20, 18 + int(std::ceil(span * 1.5f)), 28);
    const int radial = kRadialSegments;
    const float radius = m_radius;

    // Sample the centerline.
    QVector<QVector3D> center(lengthSegments + 1);
    QVector<QVector3D> framesN(lengthSegments + 1);
    QVector<QVector3D> framesB(lengthSegments + 1);

    QVector3D prevN;
    for (int i = 0; i <= lengthSegments; ++i) {
        const float t = float(i) / float(lengthSegments);
        center[i] = bezierPoint(c.p0, c.p1, c.p2, c.p3, t);
        QVector3D tangent = bezierTangent(c.p0, c.p1, c.p2, c.p3, t);
        if (tangent.lengthSquared() < 1e-8f)
            tangent = chord;
        tangent.normalize();

        QVector3D ref = side;
        if (i > 0)
            ref = prevN;
        QVector3D n = ref - tangent * QVector3D::dotProduct(ref, tangent);
        if (n.lengthSquared() < 1e-6f) {
            ref = QVector3D(0.0f, 1.0f, 0.0f);
            n = ref - tangent * QVector3D::dotProduct(ref, tangent);
            if (n.lengthSquared() < 1e-6f) {
                ref = QVector3D(1.0f, 0.0f, 0.0f);
                n = ref - tangent * QVector3D::dotProduct(ref, tangent);
            }
        }
        n.normalize();
        prevN = n;
        framesN[i] = n;
        framesB[i] = QVector3D::crossProduct(tangent, n).normalized();
    }

    QVector<float> vertices;
    vertices.reserve(((lengthSegments + 1) * radial + 2 + 2 * radial) * 6);
    QVector<quint32> indices;
    indices.reserve(lengthSegments * radial * 6 + radial * 6);

    QVector3D bmin(1e9f, 1e9f, 1e9f);
    QVector3D bmax(-1e9f, -1e9f, -1e9f);
    auto grow = [&](const QVector3D& p) {
        bmin.setX(std::min(bmin.x(), p.x()));
        bmin.setY(std::min(bmin.y(), p.y()));
        bmin.setZ(std::min(bmin.z(), p.z()));
        bmax.setX(std::max(bmax.x(), p.x()));
        bmax.setY(std::max(bmax.y(), p.y()));
        bmax.setZ(std::max(bmax.z(), p.z()));
    };
    auto pushVertex = [&](const QVector3D& p, const QVector3D& n) {
        vertices.append(p.x());
        vertices.append(p.y());
        vertices.append(p.z());
        vertices.append(n.x());
        vertices.append(n.y());
        vertices.append(n.z());
        grow(p);
    };

    // Tube rings.
    for (int i = 0; i <= lengthSegments; ++i) {
        const QVector3D& n = framesN[i];
        const QVector3D& b = framesB[i];
        for (int j = 0; j < radial; ++j) {
            const float angle = 2.0f * kPi * float(j) / float(radial);
            const float cs = std::cos(angle);
            const float sn = std::sin(angle);
            const QVector3D normal = n * cs + b * sn;
            pushVertex(center[i] + normal * radius, normal);
        }
    }
    auto ringIndex = [radial](int i, int j) -> quint32 {
        return quint32(i * radial + (j % radial));
    };
    for (int i = 0; i < lengthSegments; ++i) {
        for (int j = 0; j < radial; ++j) {
            const quint32 a = ringIndex(i, j);
            const quint32 b = ringIndex(i, j + 1);
            const quint32 cc = ringIndex(i + 1, j + 1);
            const quint32 d = ringIndex(i + 1, j);
            indices.append(a);
            indices.append(b);
            indices.append(cc);
            indices.append(a);
            indices.append(cc);
            indices.append(d);
        }
    }

    // End caps: flat discs aligned with the tangent, with crisp normals.
    const QVector3D t0 = bezierTangent(c.p0, c.p1, c.p2, c.p3, 0.0f).normalized();
    const QVector3D t1 = bezierTangent(c.p0, c.p1, c.p2, c.p3, 1.0f).normalized();

    const quint32 startCenter = quint32(vertices.size() / 6);
    pushVertex(c.p0, -t0);
    const quint32 startRimBase = quint32(vertices.size() / 6);
    for (int j = 0; j < radial; ++j) {
        const float angle = 2.0f * kPi * float(j) / float(radial);
        const QVector3D offset = (framesN[0] * std::cos(angle) + framesB[0] * std::sin(angle)) * radius;
        pushVertex(c.p0 + offset, -t0);
    }
    for (int j = 0; j < radial; ++j) {
        indices.append(startCenter);
        indices.append(startRimBase + quint32((j + 1) % radial));
        indices.append(startRimBase + quint32(j));
    }

    const quint32 endCenter = quint32(vertices.size() / 6);
    pushVertex(c.p3, t1);
    const quint32 endRimBase = quint32(vertices.size() / 6);
    for (int j = 0; j < radial; ++j) {
        const float angle = 2.0f * kPi * float(j) / float(radial);
        const QVector3D offset = (framesN[lengthSegments] * std::cos(angle)
                                  + framesB[lengthSegments] * std::sin(angle))
                                 * radius;
        pushVertex(c.p3 + offset, t1);
    }
    for (int j = 0; j < radial; ++j) {
        indices.append(endCenter);
        indices.append(endRimBase + quint32(j));
        indices.append(endRimBase + quint32((j + 1) % radial));
    }

    QByteArray vertexBytes;
    vertexBytes.resize(int(vertices.size() * sizeof(float)));
    std::memcpy(vertexBytes.data(), vertices.constData(), size_t(vertexBytes.size()));
    QByteArray indexBytes;
    indexBytes.resize(int(indices.size() * sizeof(quint32)));
    std::memcpy(indexBytes.data(), indices.constData(), size_t(indexBytes.size()));

    addAttribute(QQuick3DGeometry::Attribute::PositionSemantic, 0, QQuick3DGeometry::Attribute::F32Type);
    addAttribute(QQuick3DGeometry::Attribute::NormalSemantic, 3 * int(sizeof(float)),
                 QQuick3DGeometry::Attribute::F32Type);
    addAttribute(QQuick3DGeometry::Attribute::IndexSemantic, 0, QQuick3DGeometry::Attribute::U32Type);
    setStride(6 * int(sizeof(float)));
    setPrimitiveType(QQuick3DGeometry::PrimitiveType::Triangles);
    setVertexData(vertexBytes);
    setIndexData(indexBytes);
    setBounds(bmin, bmax);
    m_boundsMin = bmin;
    m_boundsMax = bmax;
    update();
}

} // namespace swmcu::scene
