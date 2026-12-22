#pragma once

#include "Core/Math.hpp"
#include <QSizeF>
#include <QStringList>
#include <array>
#include <vector>

namespace unform {
enum class ModifierKind { Twist, Wave, Bend, Noise, Skew, Taper, Bulge, Pinch, Polar, Perspective, Mirror, Zigzag };

struct Modifier {
    ModifierKind kind = ModifierKind::Twist;
    bool enabled = true;
    double amount = 0;
    double frequency = 2;
    double direction = 0;
    double phase = 0;
    QPointF center;
    int seed = 1;
    double secondary = 0;
    double radius = 1;
    bool option = false;
    std::array<QPointF, 4> corners{};
    bool operator==(const Modifier&) const = default;
};

QString modifierName(ModifierKind kind);
Modifier defaultModifier(ModifierKind kind);
QPointF deform(QPointF point, const Modifier& modifier, QSizeF sourceSize);
QPointF evaluateModifiers(QPointF point, const std::vector<Modifier>& modifiers, QSizeF sourceSize);

struct WarpGrid {
    int columns = 0;
    int rows = 0;
    QRectF domain;
    std::vector<QPointF> offsets;
    bool active() const;
    QPointF point(int index) const;
    QPointF map(QPointF p) const;
    static WarpGrid make(QRectF domain, int columns, int rows);
    bool operator==(const WarpGrid&) const = default;
};
struct DeformSpace {
    QTransform localToSpace;
    QSizeF size;
    std::vector<Modifier> modifiers;
    WarpGrid warp;
    bool operator==(const DeformSpace&) const = default;
};
}
