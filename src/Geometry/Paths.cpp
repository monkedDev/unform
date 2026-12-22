#include "Paths.hpp"

namespace unform {
namespace {
QPointF mix(QPointF a, QPointF b, double t) { return a + (b - a) * t; }

void append(QPainterPath& path, const Node& a, const Node& b) {
    if (a.segment == Segment::Line) path.lineTo(b.point);
    else if (a.segment == Segment::Quadratic) path.quadTo(a.point + a.out, b.point);
    else path.cubicTo(a.point + a.out, b.point + b.in, b.point);
}

double segmentDistance(QPointF p, QPointF a, QPointF b) {
    const auto d = b - a;
    const auto t = std::clamp(dot(p - a, d) / std::max(dot(d, d), 1e-12), 0., 1.);
    return length(p - a - t * d);
}
}

QPainterPath Outline::path(bool closedOnly) const {
    QPainterPath result;
    result.setFillRule(fillRule);
    for (const auto& contour : contours) {
        if (contour.nodes.empty() || (closedOnly && !contour.closed)) continue;
        const auto& nodes = contour.nodes;
        result.moveTo(nodes.front().point);
        for (size_t i = 1; i < nodes.size(); ++i) append(result, nodes[i - 1], nodes[i]);
        if (contour.closed && nodes.size() > 1) {
            append(result, nodes.back(), nodes.front());
            result.closeSubpath();
        }
    }
    return result;
}

Outline Outline::fromPath(const QPainterPath& input, bool close) {
    Outline result;
    result.fillRule = input.fillRule();
    const auto finalize = [&] {
        if (result.contours.empty()) return;
        auto& contour = result.contours.back();
        auto& nodes = contour.nodes;
        contour.closed = close;
        if (nodes.size() > 1 && length(nodes.front().point - nodes.back().point) < 1e-7) {
            contour.closed = true;
            nodes.front().in = nodes.back().in;
            nodes.pop_back();
        }
    };
    for (int i = 0; i < input.elementCount(); ++i) {
        const auto e = input.elementAt(i);
        if (e.isMoveTo() || result.contours.empty()) {
            finalize();
            result.contours.push_back({});
            result.contours.back().nodes.push_back(Node{{e.x, e.y}, {}, {}});
        } else if (e.isLineTo()) {
            result.contours.back().nodes.push_back(Node{{e.x, e.y}, {}, {}});
        } else if (e.isCurveTo() && i + 2 < input.elementCount()) {
            const auto c = input.elementAt(++i);
            const auto p = input.elementAt(++i);
            auto& nodes = result.contours.back().nodes;
            nodes.back().segment = Segment::Cubic;
            nodes.back().out = QPointF(e.x, e.y) - nodes.back().point;
            nodes.push_back(Node{{p.x, p.y}, {c.x - p.x, c.y - p.y}, {}});
        }
    }
    finalize();
    return result;
}

QPointF segmentPoint(const Node& a, const Node& b, double t) {
    const auto p = a.point;
    const auto q = b.point;
    if (a.segment == Segment::Line) return mix(p, q, t);
    const auto x = mix(p, p + a.out, t);
    if (a.segment == Segment::Quadratic) return mix(x, mix(p + a.out, q, t), t);
    const auto y = mix(p + a.out, q + b.in, t);
    const auto z = mix(q + b.in, q, t);
    return mix(mix(x, y, t), mix(y, z, t), t);
}

bool splitSegment(Contour& contour, size_t index, double t) {
    auto& nodes = contour.nodes;
    if (index >= nodes.size() || (!contour.closed && index + 1 == nodes.size()) || nodes.size() < 2) return false;
    t = std::clamp(t, .001, .999);
    auto& a = nodes[index];
    auto& b = nodes[(index + 1) % nodes.size()];
    Node node{segmentPoint(a, b, t), {}, {}, a.segment};
    if (a.segment == Segment::Quadratic) {
        const auto control = a.point + a.out;
        a.out = mix(a.point, control, t) - a.point;
        node.out = mix(control, b.point, t) - node.point;
    } else if (a.segment == Segment::Cubic) {
        const auto p = a.point + a.out;
        const auto q = b.point + b.in;
        const auto x = mix(a.point, p, t);
        const auto y = mix(p, q, t);
        const auto z = mix(q, b.point, t);
        a.out = x - a.point;
        b.in = z - b.point;
        node.in = mix(x, y, t) - node.point;
        node.out = mix(y, z, t) - node.point;
        node.mode = NodeMode::Smooth;
    }
    nodes.insert(nodes.begin() + index + 1, node);
    return true;
}

void setHandle(Node& node, bool incoming, QPointF offset) {
    auto& hand = incoming ? node.in : node.out;
    auto& other = incoming ? node.out : node.in;
    hand = offset;
    if (node.mode == NodeMode::Symmetric) other = -hand;
    if (node.mode == NodeMode::Smooth && length(hand) > 1e-9) other = -hand * (length(other) / length(hand));
}

QPainterPath combinePaths(const QPainterPath& a, const QPainterPath& b, BooleanOp operation) {
    switch (operation) {
    case BooleanOp::Union: return a.united(b);
    case BooleanOp::Difference: return a.subtracted(b);
    case BooleanOp::Intersection: return a.intersected(b);
    case BooleanOp::Xor: return a.subtracted(b).united(b.subtracted(a));
    case BooleanOp::Divide: {
        QPainterPath result;
        result.setFillRule(Qt::OddEvenFill);
        for (const auto& region : divideRegions({a, b})) result.addPath(region);
        return result;
    }
    }
    return {};
}

std::vector<QPainterPath> divideRegions(const std::vector<QPainterPath>& inputs) {
    std::vector<QPainterPath> regions;
    QPainterPath covered;
    for (const auto& input : inputs) {
        std::vector<QPainterPath> next;
        for (const auto& region : regions) {
            auto rest = region.subtracted(input);
            auto shared = region.intersected(input);
            if (!rest.isEmpty()) next.push_back(std::move(rest));
            if (!shared.isEmpty()) next.push_back(std::move(shared));
        }
        auto remainder = input.subtracted(covered);
        if (!remainder.isEmpty()) next.push_back(std::move(remainder));
        regions = std::move(next);
        covered = covered.united(input);
    }
    return regions;
}

Outline fitFreehand(const QPolygonF& points, double smoothing, double tolerance) {
    if (points.size() < 2) return {};
    QPolygonF smoothed = points;
    for (qsizetype i = 1; i + 1 < points.size(); ++i)
        smoothed[i] = mix(points[i], (points[i - 1] + points[i + 1]) / 2, std::clamp(smoothing, 0., 1.));
    std::vector<bool> keep(smoothed.size());
    keep.front() = keep.back() = true;
    std::vector<std::pair<qsizetype, qsizetype>> spans{{0, smoothed.size() - 1}};
    while (!spans.empty()) {
        const auto [a,b] = spans.back();
        spans.pop_back();
        double maximum = std::max(.01, tolerance);
        qsizetype split = a;
        for (qsizetype i = a + 1; i < b; ++i) {
            const double distance = segmentDistance(smoothed[i], smoothed[a], smoothed[b]);
            if (distance > maximum) { split = i; maximum = distance; }
        }
        if (split != a) {
            keep[split] = true;
            spans.emplace_back(a, split);
            spans.emplace_back(split, b);
        }
    }
    Contour contour;
    for (qsizetype i = 0; i < smoothed.size(); ++i)
        if (keep[i]) contour.nodes.push_back(Node{smoothed[i], {}, {}});
    auto& nodes = contour.nodes;
    if (smoothing > .001) {
        for (size_t i = 0; i < nodes.size(); ++i) {
            const auto prev = nodes[i == 0 ? 0 : i - 1].point;
            const auto next = nodes[std::min(nodes.size() - 1, i + 1)].point;
            const auto tangent = (next - prev) * (smoothing / 6);
            nodes[i].in = -tangent;
            nodes[i].out = tangent;
            nodes[i].mode = NodeMode::Symmetric;
            nodes[i].segment = Segment::Cubic;
        }
    }
    return Outline{{std::move(contour)}};
}

Outline makeArc(QPointF start, QPointF end, double bend) {
    const auto d = end - start;
    const double chord = length(d);
    if (chord < 1e-8 || std::abs(bend) < .001)
        return Outline{{Contour{{Node{start, {}, {}}, Node{end, {}, {}}}, false}}};
    const auto normal = QPointF(-d.y(), d.x()) / chord;
    const auto middle = (start + end) / 2;
    const double rise = std::clamp(bend, -3., 3.) * chord / 2;
    const double half = chord / 2;
    const auto center = middle + normal * ((rise * rise - half * half) / (2 * rise));
    const double radius = length(start - center);
    const auto angle = [&](QPointF p) { return std::atan2(center.y() - p.y(), p.x() - center.x()) * 180 / pi; };
    const double a = angle(start);
    const auto positive = [](double x) { return std::fmod(x + 360, 360); };
    const double b = positive(angle(end) - a);
    const double sweep = positive(angle(middle + normal * rise) - a) <= b ? b : b - 360;
    const int steps = std::max(1, int(std::ceil(std::abs(sweep) / 90)));
    const double step = radians(sweep / steps);
    const double lever = 4. / 3 * std::tan(step / 4) * radius;
    const auto tangent = [lever](double t) { return QPointF(-std::sin(t), -std::cos(t)) * lever; };
    Contour arc;
    arc.nodes.push_back({start, {}, {}, Segment::Cubic});
    for (int i = 1; i <= steps; ++i) {
        const double t = radians(a) + step * i;
        const auto next = i == steps ? end : center + QPointF(std::cos(t), -std::sin(t)) * radius;
        arc.nodes.back().out = tangent(t - step);
        arc.nodes.push_back({next, -tangent(t), {}, Segment::Cubic, NodeMode::Smooth});
    }
    return Outline{{std::move(arc)}};
}
}
