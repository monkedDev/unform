#include "Modifiers.hpp"
#include <cstdint>

namespace unform {
namespace {
double lattice(int x, int y, int seed) {
    uint32_t v = uint32_t(x) * 0x9e3779b9u ^ uint32_t(y) * 0x85ebca6bu ^ uint32_t(seed);
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return (v / double(UINT32_MAX)) * 2 - 1;
}

double noise(QPointF point, int seed) {
    point = {std::fmod(point.x(), 1048576.), std::fmod(point.y(), 1048576.)};
    const int x = int(std::floor(point.x()));
    const int y = int(std::floor(point.y()));
    const auto smooth = [](double t) { return t * t * (3 - 2 * t); };
    const double u = smooth(point.x() - x);
    const double v = smooth(point.y() - y);
    return std::lerp(std::lerp(lattice(x, y, seed), lattice(x + 1, y, seed), u),
                     std::lerp(lattice(x, y + 1, seed), lattice(x + 1, y + 1, seed), u), v);
}
}

QString modifierName(ModifierKind kind) {
    switch (kind) {
    case ModifierKind::Twist: return "Twist";
    case ModifierKind::Wave: return "Wave";
    case ModifierKind::Bend: return "Bend";
    case ModifierKind::Noise: return "Noise Displacement";
    case ModifierKind::Skew: return "Skew";
    case ModifierKind::Taper: return "Taper";
    case ModifierKind::Bulge: return "Bulge";
    case ModifierKind::Pinch: return "Pinch";
    case ModifierKind::Polar: return "Polar";
    case ModifierKind::Perspective: return "Perspective";
    case ModifierKind::Mirror: return "Mirror";
    case ModifierKind::Zigzag: return "Zigzag";
    }
    return {};
}

Modifier defaultModifier(ModifierKind kind) {
    Modifier result;
    result.kind = kind;
    switch (kind) {
    case ModifierKind::Twist: result.amount = 65; break;
    case ModifierKind::Wave: result.amount = 24; break;
    case ModifierKind::Bend: result.amount = 45; break;
    case ModifierKind::Noise: result.amount = 18; result.frequency = 5; break;
    case ModifierKind::Skew: result.amount = 20; break;
    case ModifierKind::Taper: result.amount = 45; break;
    case ModifierKind::Bulge: case ModifierKind::Pinch: result.amount = 40; break;
    case ModifierKind::Polar: result.amount = 100; break;
    case ModifierKind::Perspective:
        result.corners = {QPointF(.15, .12), QPointF(-.15, .12), QPointF(), QPointF()};
        break;
    case ModifierKind::Mirror: result.direction = 90; break;
    case ModifierKind::Zigzag: result.amount = 20; result.frequency = 4; break;
    }
    return result;
}

QPointF deform(QPointF point, const Modifier& modifier, QSizeF size) {
    if (!modifier.enabled) return point;
    if (std::abs(modifier.amount) < 1e-8 && modifier.kind != ModifierKind::Mirror
        && modifier.kind != ModifierKind::Perspective && modifier.kind != ModifierKind::Skew) return point;
    const double span = std::max({size.width(), size.height(), 1.0});
    const double direction = radians(modifier.direction);
    switch (modifier.kind) {
    case ModifierKind::Twist: {
        const QPointF delta = point - modifier.center;
        return modifier.center + rotate(delta, radians(modifier.amount) * length(delta) / (span / 2));
    }
    case ModifierKind::Wave: {
        auto local = rotate(point, -direction);
        local.ry() += modifier.amount * std::sin(2 * pi * modifier.frequency * local.x() / span
                                                  + radians(modifier.phase));
        return rotate(local, direction);
    }
    case ModifierKind::Bend: {
        const auto local = rotate(point, -direction);
        const double radius = span / radians(modifier.amount);
        const double angle = local.x() / radius;
        return rotate({(radius - local.y()) * std::sin(angle),
                       2 * radius * std::pow(std::sin(angle / 2), 2) + local.y() * std::cos(angle)}, direction);
    }
    case ModifierKind::Noise: {
        const auto domain = point * (modifier.frequency / span);
        return point + QPointF(noise(domain, modifier.seed),
                               noise(domain + QPointF(53.3, 29.7), modifier.seed)) * modifier.amount;
    }
    case ModifierKind::Skew:
        return QPointF(point.x() + point.y() * std::tan(radians(std::clamp(modifier.amount, -85., 85.))),
                       point.y() + point.x() * std::tan(radians(std::clamp(modifier.secondary, -85., 85.))));
    case ModifierKind::Taper: {
        auto p = rotate(point - modifier.center, -direction);
        p.ry() *= 1 + std::clamp(p.x() / span, -4., 4.) * modifier.amount / 100;
        return modifier.center + rotate(p, direction);
    }
    case ModifierKind::Bulge:
    case ModifierKind::Pinch: {
        const auto relative = point - modifier.center;
        const auto t = std::clamp(length(relative) / (span * std::max(.01, modifier.radius)), 0., 1.);
        const auto sign = modifier.kind == ModifierKind::Pinch ? -1 : 1;
        return modifier.center + relative * std::max(.01, 1 + sign * (modifier.amount / 100) * (1 - t) * (1 - t));
    }
    case ModifierKind::Polar: {
        const auto p = rotate(point - modifier.center, -direction);
        const double ratio = std::clamp(modifier.amount / 100, -1., 1.);
        const auto mapped = modifier.option
            ? QPointF(std::atan2(p.y(), p.x()) / (2 * pi) * span, length(p) - span / 2)
            : rotate(QPointF(span / 2 + p.y(), 0), p.x() / span * 2 * pi);
        return point + (modifier.center + rotate(mapped, direction) - point) * ratio;
    }
    case ModifierKind::Perspective: {
        const double w = std::max(1., size.width()), h = std::max(1., size.height());
        const double u = point.x() / w + .5, v = point.y() / h + .5;
        const auto a = modifier.corners[0];
        const auto b = modifier.corners[1] + QPointF(1,0);
        const auto c = modifier.corners[2] + QPointF(1,1);
        const auto d = modifier.corners[3] + QPointF(0,1);
        const auto x = b - c, y = d - c, z = a - b + c - d;
        const double det = x.x() * y.y() - x.y() * y.x();
        const double g = std::abs(det) < 1e-8 ? 0 : (z.x() * y.y() - z.y() * y.x()) / det;
        const double f = std::abs(det) < 1e-8 ? 0 : (x.x() * z.y() - x.y() * z.x()) / det;
        const double denom = std::copysign(std::max(.001, std::abs(1 + g * u + f * v)), 1 + g * u + f * v);
        const auto p = (a + (b * (1 + g) - a) * u + (d * (1 + f) - a) * v) / denom;
        return {(p.x() - .5) * w, (p.y() - .5) * h};
    }
    case ModifierKind::Mirror: {
        const auto p = rotate(point - modifier.center, -direction);
        return modifier.center + rotate({p.x(), -p.y()}, direction);
    }
    case ModifierKind::Zigzag: {
        auto p = rotate(point - modifier.center, -direction);
        const double angle = p.x() * modifier.frequency / span + modifier.phase / 360;
        const double wave = modifier.option ? std::sin(2 * pi * angle) : (1 - 4 * std::abs(angle - std::round(angle)));
        p.ry() += modifier.amount * wave;
        return modifier.center + rotate(p, direction);
    }
    }
    return point;
}

QPointF evaluateModifiers(QPointF point, const std::vector<Modifier>& modifiers, QSizeF size) {
    for (const auto& modifier : modifiers) {
        const auto p = deform(point, modifier, size);
        if (std::isfinite(p.x()) && std::isfinite(p.y()))
            point = {std::clamp(p.x(), -5e7, 5e7), std::clamp(p.y(), -5e7, 5e7)};
    }
    return point;
}

bool WarpGrid::active() const {
    return columns >= 2 && rows >= 2 && domain.width() > 0 && domain.height() > 0
        && offsets.size() == size_t(columns * rows);
}

QPointF WarpGrid::point(int index) const {
    return domain.topLeft() + QPointF(domain.width() * (index % columns) / (columns - 1),
        domain.height() * (index / columns) / (rows - 1)) + offsets[index];
}

QPointF WarpGrid::map(QPointF p) const {
    if (!active()) return p;
    const double x = std::clamp((p.x() - domain.left()) / domain.width() * (columns - 1), 0., double(columns - 1));
    const double y = std::clamp((p.y() - domain.top()) / domain.height() * (rows - 1), 0., double(rows - 1));
    const int col = std::min(int(x), columns - 2), row = std::min(int(y), rows - 2);
    const double u = x - col, v = y - row;
    const int a = row * columns + col, b = a + columns;
    return p + (offsets[a] * (1 - u) + offsets[a + 1] * u) * (1 - v)
             + (offsets[b] * (1 - u) + offsets[b + 1] * u) * v;
}

WarpGrid WarpGrid::make(QRectF domain, int columns, int rows) {
    columns = std::clamp(columns, 2, 16);
    rows = std::clamp(rows, 2, 16);
    return {columns, rows, domain.normalized(), std::vector<QPointF>(columns * rows)};
}
}
