#include "Geometry.hpp"
#include <QPainterPathStroker>
#include <QThreadPool>
#include <array>
#include <deque>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
#include <GL/glu.h>

namespace unform {
namespace {
using Coordinate = std::array<GLdouble, 3>;

Vertex vertex(QPointF p, float u = 0, float v = 0) {
    return {float(p.x()), float(p.y()), u, v};
}

struct Tessellation {
    std::deque<Coordinate> coordinates;
    std::vector<Vertex> vertices;
};

void CALLBACK tessVertex(void* value, void* data) {
    const auto& point = *static_cast<Coordinate*>(value);
    static_cast<Tessellation*>(data)->vertices.push_back(vertex({point[0], point[1]}));
}

void CALLBACK tessCombine(GLdouble coords[3], void*[4], GLfloat[4], void** out, void* data) {
    auto& points = static_cast<Tessellation*>(data)->coordinates;
    points.push_back({coords[0], coords[1], coords[2]});
    *out = &points.back();
}

void CALLBACK tessEdge(GLboolean) {} // Require triangles instead of strips and fans.

std::vector<Vertex> triangulate(const QPainterPath& path) {
    if (path.isEmpty()) return {};
    using TessPtr = std::unique_ptr<GLUtesselator, decltype(&gluDeleteTess)>;
    const TessPtr tess(gluNewTess(), gluDeleteTess);
    if (!tess) return {};
    Tessellation result;
    using TessCallback = void (CALLBACK*)();
    gluTessCallback(tess.get(), GLU_TESS_EDGE_FLAG, reinterpret_cast<TessCallback>(tessEdge));
    gluTessCallback(tess.get(), GLU_TESS_VERTEX_DATA, reinterpret_cast<TessCallback>(tessVertex));
    gluTessCallback(tess.get(), GLU_TESS_COMBINE_DATA, reinterpret_cast<TessCallback>(tessCombine));
    gluTessProperty(tess.get(), GLU_TESS_WINDING_RULE,
                    path.fillRule() == Qt::WindingFill ? GLU_TESS_WINDING_NONZERO : GLU_TESS_WINDING_ODD);
    gluTessNormal(tess.get(), 0, 0, 1);
    gluTessBeginPolygon(tess.get(), &result);
    for (const auto& polygon : path.toSubpathPolygons()) {
        if (polygon.size() < 3) continue;
        gluTessBeginContour(tess.get());
        const auto count = polygon.size() - (polygon.front() == polygon.back() ? 1 : 0);
        for (qsizetype i = 0; i < count; ++i) {
            const auto& point = polygon[i];
            result.coordinates.push_back({point.x(), point.y(), 0});
            auto& coordinate = result.coordinates.back();
            gluTessVertex(tess.get(), coordinate.data(), &coordinate);
        }
        gluTessEndContour(tess.get());
    }
    gluTessEndPolygon(tess.get());
    return result.vertices;
}

}

QPainterPath sourcePath(const Source& source) {
    const auto [width, height] = std::pair(source.size.width(), source.size.height());
    const QRectF centered(-width / 2, -height / 2, width, height);
    QPainterPath path;
    switch (source.shape) {
    case Shape::Rectangle:
    case Shape::Image: case Shape::Emoji: path.addRect(centered); break;
    case Shape::Ellipse: path.addEllipse(centered); break;
    case Shape::Polygon:
    case Shape::Star: {
        const int count = source.sides * (source.shape == Shape::Star ? 2 : 1);
        for (int i = 0; i < count; ++i) {
            const double angle = 2 * pi * i / count - pi / 2;
            const double radius = source.shape == Shape::Star && i % 2 ? source.inner : 1;
            const QPointF point(std::cos(angle) * width * radius / 2, std::sin(angle) * height * radius / 2);
            if (i == 0) path.moveTo(point);
            else path.lineTo(point);
        }
        path.closeSubpath();
        break;
    }
    case Shape::Spiral: {
        const int steps = int(std::ceil(source.turns * 100));
        path.moveTo(0, 0);
        for (int i = 1; i <= steps; ++i) {
            const double t = double(i) / steps;
            const double angle = t * source.turns * 2 * pi;
            path.lineTo(std::cos(angle) * width * t / 2, std::sin(angle) * height * t / 2);
        }
        break;
    }
    case Shape::Text: return source.glyphs;
    case Shape::Path: case Shape::Boolean: return source.outline.path();
    case Shape::Group: break;
    }
    return path;
}

std::vector<Vertex> tessellate(const QPainterPath& path) { return triangulate(path); }

namespace {
bool active(const std::vector<Modifier>& modifiers, const WarpGrid& warp) {
    return warp.active() || std::ranges::any_of(modifiers, &Modifier::enabled);
}

double samplingStep(QSizeF size, const std::vector<DeformSpace>& spaces, bool draft) {
    double samples = 100;
    for (const auto& space : spaces) {
        for (const auto& m : space.modifiers) {
            if (!m.enabled) continue;
            if (m.kind == ModifierKind::Wave || m.kind == ModifierKind::Noise || m.kind == ModifierKind::Zigzag)
                samples = std::max(samples, std::abs(m.frequency) * 16);
            if (m.kind == ModifierKind::Twist || m.kind == ModifierKind::Bend)
                samples = std::max(samples, std::abs(m.amount) / 2);
        }
    }
    return std::max({size.width(), size.height(), 1.0}) / std::clamp(samples, 100., draft ? 240. : 1200.);
}

struct Branch {
    std::vector<DeformSpace> spaces;
    std::vector<QTransform> inverses;
    QPointF map(QPointF p) const {
        for (size_t i = 0; i < spaces.size(); ++i) {
            const auto& s = spaces[i];
            const auto q = inverses[i].map(s.warp.map(evaluateModifiers(s.localToSpace.map(p), s.modifiers, s.size)));
            if (std::isfinite(q.x()) && std::isfinite(q.y()))
                p = {std::clamp(q.x(), -5e7, 5e7), std::clamp(q.y(), -5e7, 5e7)};
        }
        return p;
    }
};

std::vector<Branch> branches(std::vector<DeformSpace> spaces) {
    Branch first{std::move(spaces), {}};
    for (const auto& s : first.spaces) first.inverses.push_back(s.localToSpace.inverted());
    std::vector<Branch> result{std::move(first)};
    for (size_t s = 0; s < result.front().spaces.size(); ++s) {
        for (size_t i = 0; i < result.front().spaces[s].modifiers.size(); ++i) {
            const auto& modifier = result.front().spaces[s].modifiers[i];
            if (!modifier.enabled || modifier.kind != ModifierKind::Mirror || !modifier.option || result.size() >= 16) continue;
            const auto count = result.size();
            for (size_t n = 0; n < count; ++n) {
                auto branch = result[n];
                branch.spaces[s].modifiers[i].enabled = false;
                result.push_back(std::move(branch));
            }
        }
    }
    return result;
}

QPainterPath deformedPath(const QPainterPath& source, const Branch& branch, double step, bool draft) {
    const double scale = draft ? 1 : 2;
    const auto scaled = QTransform::fromScale(scale, scale);
    QPainterPath path;
    path.setFillRule(source.fillRule());
    const auto polygons = source.toSubpathPolygons(scaled);
    double perimeter = 0;
    for (const auto& polygon : polygons)
        for (qsizetype i = 1; i < polygon.size(); ++i) perimeter += length(polygon[i] - polygon[i - 1]) / scale;
    step = std::max(step, perimeter / (draft ? 18000. : 120000.));
    for (const auto& polygon : polygons) {
        if (polygon.isEmpty()) continue;
        auto last = polygon.front() / scale;
        const auto first = last;
        path.moveTo(branch.map(last));
        for (qsizetype i = 1; i < polygon.size(); ++i) {
            const auto current = polygon[i] / scale;
            const int segments = int(std::clamp(std::ceil(length(current - last) / step), 1., 2048.));
            for (int j = 1; j <= segments; ++j) {
                const auto p = last + (current - last) * (double(j) / segments);
                path.lineTo(branch.map(p));
            }
            last = current;
        }
        if (length(last - first) < 1e-8) path.closeSubpath();
    }
    return path;
}

std::vector<Vertex> textureGrid(std::vector<Vertex>& triangles, int columns, int rows, const auto& point) {
    std::vector<Vertex> points;
    points.reserve((rows + 1) * (columns + 1));
    for (int row = 0; row <= rows; ++row) {
        const double v = double(row) / rows;
        for (int col = 0; col <= columns; ++col) {
            const double u = double(col) / columns;
            points.push_back(point(u, v));
        }
    }
    triangles.reserve(triangles.size() + 6 * rows * columns);
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            const int a = y * (columns + 1) + x;
            const int b = a + columns + 1;
            triangles.insert(triangles.end(), {points[a], points[a + 1], points[b + 1], points[a], points[b + 1], points[b]});
        }
    }
    return points;
}

void imageMesh(const Object& object, Geometry& geometry, const Branch& branch, double step, bool deformed, int limit) {
    const auto size = object.source.size;
    const int columns = deformed ? int(std::clamp(std::ceil(size.width() / step), 2., double(limit))) : 1;
    const int rows = deformed ? int(std::clamp(std::ceil(size.height() / step), 2., double(limit))) : 1;
    const auto crop = object.source.crop;
    textureGrid(geometry.image, columns, rows, [&](double u, double v) {
        const QPointF p((u - .5) * size.width(), (v - .5) * size.height());
        return vertex(deformed ? branch.map(p) : p, float(crop.left() + u * crop.width()), float(crop.top() + v * crop.height()));
    });
}

void inlineEmojiMesh(const TextEmoji& glyph, Geometry& geometry, const Branch& branch, double step, bool deformed, bool draft) {
    const auto box = glyph.box;
    const bool bent = std::abs(glyph.bend) > .001;
    const int limit = draft ? 12 : 36;
    const auto span = glyph.placement.mapRect(box).size();
    const auto divisions = [&](double length) {
        if (!deformed && !bent) return 1;
        return int(std::clamp(std::ceil(length / step), bent ? 8. : 3., double(limit)));
    };
    const int columns = divisions(span.width()), rows = divisions(span.height());
    geometry.emoji.push_back({emojiLookup(glyph.sequence), {}, {}});
    auto& run = geometry.emoji.back();
    Modifier bend = defaultModifier(ModifierKind::Bend);
    bend.amount = glyph.bend;
    auto points = textureGrid(run.vertices, columns, rows, [&](double u, double v) {
        QPointF p(box.left() + u * box.width(), box.top() + v * box.height());
        if (bent) p = deform(p, bend, box.size());
        p = glyph.placement.map(p);
        if (deformed) p = branch.map(p);
        return vertex(p, float(u), float(v));
    });
    const auto at = [&](int row, int column) {
        const auto& p = points[row * (columns + 1) + column];
        return QPointF(p.x, p.y);
    };
    auto& path = geometry.emojiPath;
    path.moveTo(at(0, 0));
    for (int x = 1; x <= columns; ++x) path.lineTo(at(0, x));
    for (int y = 1; y <= rows; ++y) path.lineTo(at(y, columns));
    for (int x = columns - 1; x >= 0; --x) path.lineTo(at(rows, x));
    for (int y = rows - 1; y >= 0; --y) path.lineTo(at(y, 0));
    path.closeSubpath();
    for (auto v : points) run.bounds |= QRectF(v.x, v.y, .001, .001);
    geometry.bounds |= run.bounds;
}

Geometry build(const Object& object, std::vector<DeformSpace> spaces, bool draft) {
    Geometry result;
    if (active(object.modifiers, object.warp))
        spaces.insert(spaces.begin(), {{}, object.source.size, object.modifiers, object.warp});
    const bool deformed = !spaces.empty();
    const bool spiral = object.source.shape == Shape::Spiral;
    const bool raster = isTextured(object.source.shape);
    const auto source = sourcePath(object.source);
    const bool custom = object.source.shape == Shape::Path || object.source.shape == Shape::Boolean;
    const auto closed = spiral ? QPainterPath{} : custom ? object.source.outline.path(true) : source;
    const auto step = samplingStep(object.source.size, spaces, draft);
    const auto variants = branches(std::move(spaces));
    result.emojiPath.setFillRule(Qt::WindingFill);
    for (const auto& branch : variants) {
        const auto contour = deformed ? deformedPath(source, branch, step, draft) : source;
        const auto area = custom || spiral ? (deformed ? deformedPath(closed, branch, step, draft) : closed) : contour;
        if (result.fillPath.isEmpty()) result.fillPath = area;
        else result.fillPath = result.fillPath.united(area);
        if (raster) imageMesh(object, result, branch, step, deformed, draft ? 48 : (variants.size() > 1 ? 92 : 192));
        if (object.source.shape == Shape::Text)
            for (const auto& glyph : object.source.typography.emojiQuads)
                inlineEmojiMesh(glyph, result, branch, step, deformed, draft);
        if (object.strokeWidth > 0) {
            QPainterPathStroker stroker;
            const auto position = object.strokeStyle.placement;
            stroker.setWidth(object.strokeWidth);
            stroker.setJoinStyle(object.strokeStyle.join);
            stroker.setCapStyle(object.strokeStyle.cap);
            stroker.setDashPattern(object.strokeStyle.dash);
            auto stroke = stroker.createStroke(contour);
            if (!area.isEmpty() && position != StrokePlacement::Center) {
                stroker.setWidth(object.strokeWidth * 2);
                auto boundary = stroker.createStroke(area);
                stroke = stroke.subtracted(boundary);
                stroke = stroke.united(position == StrokePlacement::Inside ? boundary.intersected(area) : boundary.subtracted(area));
            }
            if (result.strokePath.isEmpty()) result.strokePath = stroke;
            else result.strokePath = result.strokePath.united(stroke);
        }
        result.bounds |= contour.boundingRect();
    }
    if (!raster) result.fill = triangulate(result.fillPath);
    result.stroke = triangulate(result.strokePath);
    result.bounds |= result.strokePath.boundingRect();
    if (raster) {
        for (const auto& v : result.image)
            result.bounds |= QRectF(v.x, v.y, .001, .001);
    }
    return result;
}

Outline evaluateBoolean(const std::vector<QPainterPath>& inputs, BooleanOp op) {
    QPainterPath result = inputs.empty() ? QPainterPath{} : inputs.front();
    if (op == BooleanOp::Divide) {
        result = {};
        result.setFillRule(Qt::OddEvenFill);
        for (const auto& region : divideRegions(inputs)) result.addPath(region);
    } else {
        for (size_t i = 1; i < inputs.size(); ++i) result = combinePaths(result, inputs[i], op);
    }
    return Outline::fromPath(result, true);
}
}

Geometry buildGeometry(const Object& object) { return build(object, object.retainedDeforms, false); }

std::shared_ptr<const Geometry> GeometryCache::get(const Object& object) { return getLocal(nullptr, object, false); }
std::shared_ptr<const Geometry> GeometryCache::get(const Scene& scene, const Object& object) { return getLocal(&scene, object, true); }

std::vector<QPainterPath> GeometryCache::divideParts(const Scene& scene, const Object& object) {
    std::vector<QPainterPath> inputs;
    for (const auto& child : scene.objects)
        if (child.parent == object.id && child.visible)
            inputs.push_back(child.transform.matrix().map(getLocal(&scene, child, false)->fillPath));
    return divideRegions(inputs);
}

std::shared_ptr<const Geometry> GeometryCache::getLocal(const Scene* scene, const Object& object, bool inherited) {
    if (scene && object.source.shape == Shape::Boolean) {
        std::vector<QPainterPath> inputs;
        for (const auto& child : scene->objects) {
            if (child.parent != object.id || !child.visible) continue;
            inputs.push_back(child.transform.matrix().map(getLocal(scene, child, false)->fillPath));
        }
        auto& cached = booleans_[object.id];
        if (auto job = cached.pending) {
            const std::lock_guard lock(job->mutex);
            if (job->result) {
                cached.result = std::move(*job->result);
                cached.pending.reset();
            }
        }
        const bool changed = cached.inputs != inputs || cached.op != object.booleanOp;
        if (!background_ && (changed || cached.pending)) {
            cached = {inputs, object.booleanOp, evaluateBoolean(inputs, object.booleanOp), {}};
        } else if (changed && !cached.pending) {
            qsizetype complexity = 0;
            for (const auto& input : inputs) complexity += input.elementCount();
            cached.inputs = inputs;
            cached.op = object.booleanOp;
            if (complexity > 700 || inputs.size() > 5) {
                auto job = std::make_shared<BooleanCache::Job>();
                cached.pending = job;
                QThreadPool::globalInstance()->start([job, input = std::move(inputs), op = object.booleanOp] {
                    auto result = evaluateBoolean(input, op);
                    const std::lock_guard lock(job->mutex);
                    job->result = std::move(result);
                });
            } else cached.result = evaluateBoolean(inputs, object.booleanOp);
        }
        auto materialized = object;
        materialized.source.shape = Shape::Path;
        materialized.source.outline = cached.result;
        return getLocal(scene, materialized, inherited);
    }
    auto spaces = object.retainedDeforms;
    bool draft = inherited && draft_.contains(object.id);
    if (scene && inherited) {
        auto transform = object.transform.matrix();
        auto parent = scene->find(object.parent);
        for (size_t i = 0; parent && i < scene->objects.size(); ++i) {
            if (active(parent->modifiers, parent->warp))
                spaces.push_back({transform, parent->source.size, parent->modifiers, parent->warp});
            for (auto space : parent->retainedDeforms) {
                space.localToSpace = boundedAffine(transform * space.localToSpace);
                spaces.push_back(std::move(space));
            }
            draft |= draft_.contains(parent->id);
            transform = boundedAffine(transform * parent->transform.matrix());
            parent = scene->find(parent->parent);
        }
    }
    draft = draft && (!spaces.empty() || active(object.modifiers, object.warp));
    auto& entry = entries_[object.id];
    if (!entry.geometry || entry.strokeWidth != object.strokeWidth || entry.modifiers != object.modifiers
        || entry.warp != object.warp || entry.strokeStyle != object.strokeStyle || entry.spaces != spaces
        || entry.draft != draft || !entry.source.sameGeometry(object.source)) {
        entry = {object.source, object.modifiers, object.strokeWidth, object.strokeStyle, object.warp,
                 spaces, draft, std::make_shared<Geometry>(build(object, std::move(spaces), draft))};
        entry.source.image = {};
        entry.source.emoji.bytes.clear();
        entry.source.typography.glyphs.clear();
        entry.source.typography.appleArtwork.clear();
    }
    return entry.geometry;
}

QRectF GeometryCache::worldBounds(const Scene& scene, const Object& object) {
    if (object.source.shape != Shape::Group) return scene.worldMatrix(object).mapRect(get(scene, object)->bounds);
    QRectF bounds;
    for (const auto& child : scene.objects) {
        if (child.parent == object.id && child.visible) bounds |= worldBounds(scene, child);
    }
    return bounds;
}

QPainterPath GeometryCache::worldArea(const Scene& scene, const Object& object) {
    if (object.source.shape != Shape::Group) {
        const auto geometry = get(scene, object);
        const auto area = geometry->emojiPath.isEmpty() ? geometry->fillPath : geometry->fillPath.united(geometry->emojiPath);
        return scene.worldMatrix(object).map(area);
    }
    QPainterPath path;
    for (const auto& child : scene.objects)
        if (child.parent == object.id && child.visible) path = path.united(worldArea(scene, child));
    return path;
}

QPainterPath GeometryCache::maskArea(const Scene& scene, const Object& object, const QRectF& canvas) {
    std::vector<std::pair<QPainterPath, bool>> inputs;
    for (auto node = &object; node; node = scene.find(node->parent)) {
        if (const auto* mask = scene.find(node->mask)) inputs.emplace_back(worldArea(scene, *mask), node->invertMask);
    }
    auto& cached = masks_[object.id];
    if (cached.canvas != canvas || cached.inputs != inputs) {
        QPainterPath result;
        result.addRect(canvas);
        for (const auto& [area, invert] : inputs) result = invert ? result.subtracted(area) : result.intersected(area);
        cached = {canvas, std::move(inputs), std::move(result)};
    }
    return cached.result;
}

bool GeometryCache::hasPending() const {
    return std::ranges::any_of(booleans_, [](const BooleanCache& item) { return bool(item.pending); });
}

void GeometryCache::prune(const QSet<ObjectId>& live) {
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (!live.contains(it.key())) it = entries_.erase(it);
        else ++it;
    }
    for (auto it = booleans_.begin(); it != booleans_.end();)
        if (!live.contains(it.key())) it = booleans_.erase(it);
        else ++it;
    for (auto it = masks_.begin(); it != masks_.end();)
        if (!live.contains(it.key())) it = masks_.erase(it);
        else ++it;
}
}
