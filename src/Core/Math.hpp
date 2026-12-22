#pragma once

#include <QPointF>
#include <QRectF>
#include <QTransform>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace unform {
using ObjectId = QUuid;
inline constexpr double pi = std::numbers::pi_v<double>;
inline double radians(double degrees) { return degrees * pi / 180.0; }
inline double length(QPointF p) { return std::hypot(p.x(), p.y()); }
inline double dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
inline QPointF rotate(QPointF point, double angle) {
    const double s = std::sin(angle);
    const double c = std::cos(angle);
    return {point.x() * c - point.y() * s, point.x() * s + point.y() * c};
}
inline QPointF snap(QPointF point, double step) {
    if (step <= 0) return point;
    return {std::round(point.x() / step) * step, std::round(point.y() / step) * step};
}
inline QTransform boundedAffine(const QTransform& matrix) {
    const auto clamp = [](double value) { return std::isfinite(value) ? std::clamp(value, -1e14, 1e14) : 0.; };
    return {clamp(matrix.m11()), clamp(matrix.m12()), clamp(matrix.m21()), clamp(matrix.m22()),
            clamp(matrix.dx()), clamp(matrix.dy())};
}

struct Transform {
    QPointF position;
    QPointF scale{1, 1};
    double rotation = 0;
    QPointF pivot;
    QTransform base;

    QTransform matrix() const {
        QTransform matrix;
        matrix.translate(position.x(), position.y());
        matrix.rotate(rotation);
        matrix.scale(scale.x(), scale.y());
        matrix.translate(-pivot.x(), -pivot.y());
        return boundedAffine(matrix * base);
    }
    bool operator==(const Transform&) const = default;
};

struct Camera {
    QPointF offset;
    double zoom = 1;

    QPointF screen(QPointF worldPoint) const { return worldPoint * zoom + offset; }
    QPointF world(QPointF screenPoint) const { return (screenPoint - offset) / zoom; }
    QTransform matrix() const { return QTransform::fromScale(zoom, zoom) * QTransform::fromTranslate(offset.x(), offset.y()); }
    void zoomAt(QPointF screenPoint, double factor) {
        const auto anchor = world(screenPoint);
        zoom = std::clamp(zoom * factor, 0.002, 64.0);
        offset = screenPoint - anchor * zoom;
    }
    void fit(QSizeF document, QSizeF viewport, double margin = 52) {
        const double x = std::max(1.0, viewport.width() - 2 * margin) / document.width();
        const double y = std::max(1.0, viewport.height() - 2 * margin) / document.height();
        zoom = std::clamp(std::min(x, y), 0.002, 64.0);
        offset = {(viewport.width() - document.width() * zoom) / 2,
                  (viewport.height() - document.height() * zoom) / 2};
    }
};
}
