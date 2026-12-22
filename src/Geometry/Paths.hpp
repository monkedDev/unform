#pragma once

#include "Core/Math.hpp"
#include <QPainterPath>
#include <QPolygonF>
#include <vector>

namespace unform {
enum class Segment { Line, Quadratic, Cubic };
enum class NodeMode { Corner, Smooth, Symmetric };
enum class BooleanOp { Union, Difference, Intersection, Xor, Divide };
struct Node {
    QPointF point, in, out;
    Segment segment = Segment::Line;
    NodeMode mode = NodeMode::Corner;
    bool operator==(const Node&) const = default;
};
struct Contour {
    std::vector<Node> nodes;
    bool closed = false;
    bool operator==(const Contour&) const = default;
};
struct Outline {
    std::vector<Contour> contours;
    Qt::FillRule fillRule = Qt::WindingFill;
    QPainterPath path(bool closedOnly = false) const;
    static Outline fromPath(const QPainterPath& path, bool close = false);
    bool operator==(const Outline&) const = default;
};

QPointF segmentPoint(const Node& a, const Node& b, double t);
bool splitSegment(Contour& contour, size_t index, double t);
void setHandle(Node& node, bool incoming, QPointF offset);
QPainterPath combinePaths(const QPainterPath& a, const QPainterPath& b, BooleanOp operation);
std::vector<QPainterPath> divideRegions(const std::vector<QPainterPath>& inputs);
Outline fitFreehand(const QPolygonF& points, double smoothing, double tolerance);
Outline makeArc(QPointF start, QPointF end, double bend);
}
