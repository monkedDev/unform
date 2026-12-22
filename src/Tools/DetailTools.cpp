#include "DetailTools.hpp"
#include <QKeyEvent>

namespace unform {
namespace {
const QColor accent("#a897ff");

auto nodeList(const Outline& outline) {
    std::vector<const Node*> result;
    for (const auto& c : outline.contours)
        for (const auto& node : c.nodes) result.push_back(&node);
    return result;
}

auto nodeList(Outline& outline) {
    std::vector<Node*> result;
    for (auto& c : outline.contours)
        for (auto& node : c.nodes) result.push_back(&node);
    return result;
}

int nearest(const std::vector<QPointF>& points, QPointF p, double distance = 8) {
    int found = -1;
    for (size_t i = 0; i < points.size(); ++i) {
        const auto d = length(points[i] - p);
        if (d <= distance) { found = int(i); distance = d; }
    }
    return found;
}

QPointF safePoint(QPointF point) {
    return {std::clamp(point.x(), -1e8, 1e8), std::clamp(point.y(), -1e8, 1e8)};
}

QPointF normalizedCorner(int index, QSizeF size, QPointF offset) {
    const double x = index == 1 || index == 2 ? .5 : -.5;
    const double y = index >= 2 ? .5 : -.5;
    return {(x + offset.x()) * size.width(), (y + offset.y()) * size.height()};
}
}

ObjectId DetailTools::selectedId() const {
    return editor_.selection().size() == 1 ? *editor_.selection().begin() : ObjectId{};
}

const Object* DetailTools::selectedObject() const {
    const auto& scene = editor_.document().scene;
    const auto* object = scene.find(selectedId());
    return object && !scene.isLocked(*object) ? object : nullptr;
}

QTransform DetailTools::world(const Object& object) const { return editor_.document().scene.worldMatrix(object); }
QPointF DetailTools::toScreen(const Object& object, QPointF p) const { return view_.camera.screen(world(object).map(p)); }

QPointF DetailTools::at(QPointF p) const {
    const auto q = view_.camera.world(p);
    return safePoint(view_.snapToGrid ? snap(q, editor_.document().grid) : q);
}

void DetailTools::sync() {
    if (lastObject_ == selectedId() && lastTool_ == view_.tool) return;
    if (gesture_ != Gesture::None) return;
    selected_.clear();
    lastObject_ = selectedId();
    lastTool_ = view_.tool;
}

void DetailTools::commit(Outline outline, const QString& name, bool append) {
    if (outline.contours.empty()) return;
    auto* existing = selectedObject();
    if (append && existing && existing->source.shape == Shape::Path) {
        const auto inverse = world(*existing).inverted();
        editor_.changeObject(existing->id, "Add contour", [&](Object& o) {
            for (auto& contour : outline.contours) {
                for (auto& n : contour.nodes) {
                    n.in = inverse.map(n.point + n.in) - inverse.map(n.point);
                    n.out = inverse.map(n.point + n.out) - inverse.map(n.point);
                    n.point = inverse.map(n.point);
                }
                o.source.outline.contours.push_back(std::move(contour));
            }
        });
        return;
    }
    const auto bounds = outline.path().boundingRect();
    if (bounds.isNull() && outline.contours.front().nodes.size() < 2) return;
    auto object = makeObject(Shape::Path, bounds.center());
    object.name = name;
    object.source.size = {std::max(1., bounds.width()), std::max(1., bounds.height())};
    if (std::ranges::none_of(outline.contours, &Contour::closed)) {
        object.stroke = object.fill;
        object.strokeWidth = std::clamp(2.5 / view_.camera.zoom, 1., 40.);
    }
    for (auto& contour : outline.contours)
        for (auto& node : contour.nodes) node.point -= bounds.center();
    object.source.outline = std::move(outline);
    if (!view_.isolation.isNull()) {
        const auto& scene = editor_.document().scene;
        const auto* group = scene.find(view_.isolation);
        if (group && group->source.shape == Shape::Group) {
            object.parent = group->id;
            object.transform.base = scene.worldMatrix(*group).inverted();
        }
    }
    editor_.insert(std::move(object));
}

void DetailTools::finishPen(bool closed, bool append) {
    if (pen_.nodes.size() < 2) return;
    pen_.closed = closed && pen_.nodes.size() >= 3;
    auto contour = std::exchange(pen_, {});
    commit({{std::move(contour)}}, "Pen path", append);
}

std::vector<QPointF> DetailTools::points(const Object& object) const {
    std::vector<QPointF> result;
    if (view_.tool == Tool::Node && object.source.shape == Shape::Path) {
        for (const auto* n : nodeList(object.source.outline)) result.push_back(toScreen(object, n->point));
    } else if (view_.tool == Tool::Warp && object.warp.active()) {
        for (size_t i = 0; i < object.warp.offsets.size(); ++i) result.push_back(toScreen(object, object.warp.point(int(i))));
    } else if (view_.tool == Tool::Warp && perspective(object) >= 0) {
        const auto& m = object.modifiers[perspective(object)];
        for (int i = 0; i < 4; ++i) result.push_back(toScreen(object, normalizedCorner(i, object.source.size, m.corners[i])));
    }
    return result;
}

int DetailTools::perspective(const Object& object) const {
    for (size_t i = 0; i < object.modifiers.size(); ++i)
        if (object.modifiers[i].kind == ModifierKind::Perspective && object.modifiers[i].enabled) return int(i);
    return -1;
}

QRectF DetailTools::pointBounds(const Object& object) const {
    const auto p = points(object);
    QRectF box;
    for (auto i : selected_)
        if (i >= 0 && size_t(i) < p.size()) box |= QRectF(p[i] - QPointF(.001, .001), QSizeF(.002, .002));
    return box;
}

std::vector<QPointF> DetailTools::gradientPoints(const Object& object) const {
    const auto map = [&](QPointF p) { return toScreen(object, {p.x() * object.source.size.width(), p.y() * object.source.size.height()}); };
    const auto a = object.gradient.start, b = object.gradient.end;
    std::vector<QPointF> result{map(a), map(b)};
    for (const auto& stop : object.gradient.stops) result.push_back(map(a + (b - a) * stop.offset));
    return result;
}

bool DetailTools::press(QPointF p, Qt::KeyboardModifiers keys) {
    sync();
    start_ = cursor_ = p;
    moved_ = false;
    additive_ = keys.testFlag(Qt::ShiftModifier);
    if (view_.tool == Tool::Pen) {
        if (pen_.nodes.size() > 2 && length(view_.camera.screen(pen_.nodes.front().point) - p) < 9) {
            finishPen(true, additive_);
            return true;
        }
        pen_.nodes.push_back(Node{at(p), {}, {}});
        gesture_ = Gesture::PenHandle;
        return true;
    }
    if (view_.tool == Tool::Line || view_.tool == Tool::Arc || view_.tool == Tool::Freehand) {
        gesture_ = Gesture::Draw;
        freehand_.clear();
        freehand_ << at(p);
        return true;
    }
    auto* object = selectedObject();
    if (!object) return true;
    before_ = editor_.state();
    if (view_.tool == Tool::Gradient && object->gradient.kind != FillKind::Solid && !isTextured(object->source.shape)) {
        auto handles = gradientPoints(*object);
        detail_ = nearest({handles[0], handles[1]}, p);
        if (detail_ < 0) detail_ = nearest(handles, p);
        if (detail_ >= 0) gesture_ = Gesture::Gradient;
        return true;
    }
    if (view_.tool == Tool::Letter && object->source.shape == Shape::Text) {
        if (object->source.typography.glyphs.empty() && !object->source.text.isEmpty()) {
            editor_.changeObject(object->id, "Prepare editable glyphs", [](Object& next) { updateGlyphs(next.source); });
            object = selectedObject();
            before_ = editor_.state();
        }
        if (!object) return true;
        const auto local = world(*object).inverted().map(view_.camera.world(p));
        detail_ = -1;
        const auto& glyphs = object->source.typography.glyphs;
        for (auto it = glyphs.rbegin(); it != glyphs.rend(); ++it) {
            const auto edit = object->source.typography.letters.value(it->index);
            const auto matrix = edit.transform.matrix() * it->placement.matrix();
            const auto point = matrix.inverted().map(local);
            if (it->outline.boundingRect().adjusted(-3, -3, 3, 3).contains(point)) {
                detail_ = it->index;
                break;
            }
        }
        selected_.clear();
        if (detail_ >= 0) { selected_.insert(detail_); gesture_ = Gesture::Letter; }
        return true;
    }
    if (view_.tool != Tool::Node && view_.tool != Tool::Warp) return true;
    const auto nodes = points(*object);
    if (view_.tool == Tool::Warp && !object->warp.active() && perspective(*object) >= 0) {
        detail_ = nearest(nodes, p);
        if (detail_ >= 0) gesture_ = Gesture::Perspective;
        return true;
    }
    if (view_.tool == Tool::Node && object->source.shape == Shape::Path) {
        const auto list = nodeList(object->source.outline);
        for (auto index : selected_) {
            if (index < 0 || size_t(index) >= list.size()) continue;
            const auto& node = *list[index];
            for (const bool incoming : {false, true}) {
                const auto handle = incoming ? node.in : node.out;
                if (length(handle) > .001 && length(toScreen(*object, node.point + handle) - p) < 7) {
                    gesture_ = Gesture::Handle;
                    detail_ = index;
                    incoming_ = incoming;
                    return true;
                }
            }
        }
        if (selected_.size() > 1) {
            const auto box = pointBounds(*object);
            if (length(p - box.bottomRight()) < 8) { gesture_ = Gesture::Scale; return true; }
            if (length(p - QPointF(box.center().x(), box.top() - 19)) < 8) { gesture_ = Gesture::Rotate; return true; }
        }
    }
    detail_ = nearest(nodes, p);
    if (detail_ >= 0) {
        if (additive_ && selected_.contains(detail_)) { selected_.remove(detail_); return true; }
        if (!additive_ && !selected_.contains(detail_)) selected_.clear();
        selected_.insert(detail_);
        gesture_ = Gesture::Move;
    } else {
        if (!additive_) selected_.clear();
        gesture_ = Gesture::Box;
    }
    return true;
}

void DetailTools::move(QPointF p, Qt::KeyboardModifiers keys) {
    cursor_ = p;
    if (!dragging()) return;
    moved_ = moved_ || length(cursor_ - start_) > 2;
    if (!moved_) return;
    if (gesture_ == Gesture::Draw) {
        arcBend_ = keys.testFlag(Qt::AltModifier) ? -.65 : .65;
        if (view_.tool == Tool::Freehand && freehand_.size() < 12000 && length(view_.camera.screen(freehand_.back()) - p) > 1.5)
            freehand_ << at(p);
        return;
    }
    if (gesture_ == Gesture::PenHandle) {
        auto& node = pen_.nodes.back();
        node.out = at(p) - node.point;
        node.in = -node.out;
        node.segment = Segment::Cubic;
        node.mode = NodeMode::Symmetric;
        if (pen_.nodes.size() > 1) pen_.nodes[pen_.nodes.size() - 2].segment = Segment::Cubic;
        return;
    }
    if (gesture_ == Gesture::Box) return;
    auto state = before_;
    const auto id = selectedId();
    auto* object = state.document.scene.find(id);
    if (!object) return;
    const auto inverse = state.document.scene.worldMatrix(*object).inverted();
    const auto from = inverse.map(at(start_)), to = inverse.map(at(p));
    const auto delta = to - from;
    if (gesture_ == Gesture::Gradient) {
        auto& gradient = object->gradient;
        const QPointF d(delta.x() / object->source.size.width(), delta.y() / object->source.size.height());
        if (detail_ == 0) gradient.start = safePoint(gradient.start + d);
        else if (detail_ == 1) gradient.end = safePoint(gradient.end + d);
        else {
            const auto axis = gradient.end - gradient.start;
            const auto index = size_t(detail_ - 2);
            auto& stop = gradient.stops[index];
            const double low = index == 0 ? 0 : gradient.stops[index - 1].offset;
            const double high = index + 1 == gradient.stops.size() ? 1 : gradient.stops[index + 1].offset;
            stop.offset = std::clamp(stop.offset + dot(axis, d) / std::max(1e-8, dot(axis, axis)), low, high);
        }
    } else if (gesture_ == Gesture::Letter) {
        auto& letter = object->source.typography.letters[detail_];
        const auto glyph = std::ranges::find(object->source.typography.glyphs, detail_, &Glyph::index);
        if (glyph == object->source.typography.glyphs.end()) return;
        if (keys.testFlag(Qt::AltModifier))
            letter.transform.rotation = std::remainder(letter.transform.rotation + (p.x() - start_.x()) * 1.2, 360.);
        else if (keys.testFlag(Qt::ControlModifier))
            letter.transform.scale = {std::clamp(letter.transform.scale.x() * std::exp((p.x() - start_.x()) / 75), .005, 1000.),
                std::clamp(letter.transform.scale.y() * std::exp((start_.y() - p.y()) / 75), .005, 1000.)};
        else if (keys.testFlag(Qt::ShiftModifier))
            letter.bend = std::clamp(letter.bend + (p.x() - start_.x()) * 2, -2160., 2160.);
        else letter.transform.position = safePoint(letter.transform.position + rotate(delta, -radians(glyph->placement.rotation)));
        composeGlyphs(object->source);
    } else if (gesture_ == Gesture::Perspective) {
        const int index = perspective(*object);
        if (index < 0) return;
        auto& corner = object->modifiers[index].corners[detail_];
        corner += QPointF(delta.x() / object->source.size.width(), delta.y() / object->source.size.height());
        corner = {std::clamp(corner.x(), -8., 8.), std::clamp(corner.y(), -8., 8.)};
    } else if (view_.tool == Tool::Warp && object->warp.active()) {
        for (auto index : selected_) object->warp.offsets[index] = safePoint(object->warp.offsets[index] + delta);
    } else if (view_.tool == Tool::Node && object->source.shape == Shape::Path) {
        auto list = nodeList(object->source.outline);
        if (gesture_ == Gesture::Handle && size_t(detail_) < list.size()) {
            auto& node = *list[detail_];
            setHandle(node, incoming_, safePoint((incoming_ ? node.in : node.out) + delta));
        } else {
            const auto box = pointBounds(*object);
            const auto pivot = inverse.map(view_.camera.world(box.center()));
            const auto startDelta = start_ - box.center(), endDelta = p - box.center();
            const double angle = std::atan2(endDelta.y(), endDelta.x()) - std::atan2(startDelta.y(), startDelta.x());
            const double gain = std::clamp(length(endDelta) / std::max(1., length(startDelta)), .005, 1000.);
            for (auto index : selected_) {
                if (size_t(index) >= list.size()) continue;
                auto& node = *list[index];
                if (gesture_ == Gesture::Scale) {
                    node.point = safePoint(pivot + (node.point - pivot) * gain);
                    node.in = safePoint(node.in * gain);
                    node.out = safePoint(node.out * gain);
                } else if (gesture_ == Gesture::Rotate) {
                    node.point = safePoint(pivot + rotate(node.point - pivot, angle));
                    node.in = safePoint(rotate(node.in, angle));
                    node.out = safePoint(rotate(node.out, angle));
                } else node.point = safePoint(node.point + delta);
            }
        }
    }
    geometry_.setDraft({id});
    editor_.preview(std::move(state));
}

void DetailTools::pickPoints(const Object& object) {
    const auto box = QRectF(start_, cursor_).normalized();
    const auto all = points(object);
    for (size_t i = 0; i < all.size(); ++i)
        if (box.contains(all[i])) selected_.insert(int(i));
}

void DetailTools::release(QPointF p, Qt::KeyboardModifiers keys) {
    if (!dragging()) return;
    const auto gesture = gesture_;
    if (moved_ || length(p - start_) > 2) move(p, keys);
    gesture_ = Gesture::None;
    geometry_.setDraft({});
    if (!moved_) return;
    if (gesture == Gesture::Box) {
        if (const auto* object = selectedObject()) pickPoints(*object);
    } else if (gesture == Gesture::Draw) {
        if (view_.tool == Tool::Freehand)
            commit(fitFreehand(freehand_, smoothing_, simplify_ / view_.camera.zoom), "Freehand");
        else if (view_.tool == Tool::Line)
            commit({{Contour{{Node{at(start_), {}, {}}, Node{at(p), {}, {}}}, false}}}, "Line");
        else commit(makeArc(at(start_), at(p), arcBend_), "Arc");
        freehand_.clear();
    } else if (gesture != Gesture::PenHandle) {
        const auto label = view_.tool == Tool::Warp ? "Deform mesh" : view_.tool == Tool::Letter ? "Transform character"
                         : view_.tool == Tool::Gradient ? "Edit gradient" : "Edit nodes";
        editor_.finishPreview(label, std::move(before_));
    }
    before_ = {};
}

bool DetailTools::splitAt(QPointF p) {
    const auto* object = selectedObject();
    if (!object || object->source.shape != Shape::Path) return false;
    size_t contourIndex = 0, segmentIndex = 0;
    double distance = 10, time = -1;
    const auto& contours = object->source.outline.contours;
    for (size_t c = 0; c < contours.size(); ++c) {
        const auto& contour = contours[c];
        for (size_t i = 0; i < contour.nodes.size(); ++i) {
            if (i + 1 == contour.nodes.size() && !contour.closed) break;
            const auto& a = contour.nodes[i];
            const auto& b = contour.nodes[(i + 1) % contour.nodes.size()];
            auto start = toScreen(*object, a.point);
            for (int j = 1; j <= 32; ++j) {
                const auto end = toScreen(*object, segmentPoint(a,b,j / 32.));
                const auto d = end - start;
                const double t = std::clamp(dot(p - start, d) / std::max(1e-10, dot(d,d)), 0., 1.);
                const double gap = length(p - start - d * t);
                if (gap < distance) {
                    contourIndex = c; segmentIndex = i; time = (j - 1 + t) / 32.; distance = gap;
                }
                start = end;
            }
        }
    }
    if (time < 0) return false;
    editor_.changeObject(object->id, "Split segment", [&](Object& next) {
        splitSegment(next.source.outline.contours[contourIndex], segmentIndex, time);
    });
    selected_.clear();
    return true;
}

bool DetailTools::doubleClick(QPointF p) {
    if (view_.tool == Tool::Node) { gesture_ = Gesture::None; return splitAt(p); }
    if (view_.tool == Tool::Pen) { finishPen(false, false); return true; }
    const auto* object = selectedObject();
    if (view_.tool != Tool::Gradient || !object || object->gradient.kind == FillKind::Solid || object->gradient.stops.size() >= 32) return false;
    const auto handles = gradientPoints(*object);
    const auto axis = handles[1] - handles[0];
    const double t = std::clamp(dot(p - handles[0], axis) / std::max(1e-8, dot(axis,axis)), 0., 1.);
    if (length(p - handles[0] - axis * t) > 12) return false;
    gesture_ = Gesture::None;
    editor_.changeObject(object->id, "Add gradient stop", [&](Object& next) {
        auto& stops = next.gradient.stops;
        const auto after = std::ranges::upper_bound(stops, t, {}, &ColorStop::offset);
        const auto color = after == stops.begin() ? after->color : std::prev(after)->color;
        stops.insert(after, {t, color});
    });
    return true;
}

bool DetailTools::key(int key, Qt::KeyboardModifiers mods) {
    if (key == Qt::Key_Return && view_.tool == Tool::Pen) { finishPen(false, mods.testFlag(Qt::ShiftModifier)); return true; }
    if (key == Qt::Key_Backspace && view_.tool == Tool::Pen && !pen_.nodes.empty()) { pen_.nodes.pop_back(); return true; }
    if (key == Qt::Key_Delete && (view_.tool == Tool::Node || view_.tool == Tool::Warp || view_.tool == Tool::Letter)) {
        deletePoints();
        return true;
    }
    if (key == Qt::Key_Escape && (dragging() || !pen_.nodes.empty() || !selected_.isEmpty())) { cancel(); return true; }
    return false;
}

void DetailTools::cancel() {
    if (dragging() && moved_ && gesture_ != Gesture::Box && gesture_ != Gesture::Draw && gesture_ != Gesture::PenHandle)
        editor_.preview(std::move(before_));
    gesture_ = Gesture::None;
    before_ = {};
    pen_ = {};
    selected_.clear();
    freehand_.clear();
    geometry_.setDraft({});
}

void DetailTools::nodeMode(NodeMode mode) {
    const auto* object = selectedObject();
    if (!object || object->source.shape != Shape::Path || selected_.isEmpty()) return;
    editor_.changeObject(object->id, "Change node type", [&](Object& next) {
        auto nodes = nodeList(next.source.outline);
        for (int index : selected_) {
            if (size_t(index) >= nodes.size()) continue;
            auto& node = *nodes[index];
            node.mode = mode;
            if (length(node.out) > .001) setHandle(node, false, node.out);
            else if (length(node.in) > .001) setHandle(node, true, node.in);
        }
    });
}

void DetailTools::segment(Segment type) {
    const auto* object = selectedObject();
    if (!object || object->source.shape != Shape::Path || selected_.isEmpty()) return;
    editor_.changeObject(object->id, "Change segment type", [&](Object& next) {
        int index = 0;
        for (auto& contour : next.source.outline.contours) {
            for (size_t i = 0; i < contour.nodes.size(); ++i, ++index) {
                if (!selected_.contains(index) || (!contour.closed && i + 1 == contour.nodes.size())) continue;
                auto& a = contour.nodes[i];
                auto& b = contour.nodes[(i + 1) % contour.nodes.size()];
                a.segment = type;
                if (type != Segment::Line && length(a.out) < 1e-6) {
                    const auto d = b.point - a.point;
                    a.out = d / 3 + QPointF(-d.y(), d.x()) / 8;
                }
                if (type == Segment::Cubic && length(b.in) < 1e-6) b.in = (a.point - b.point) / 3;
            }
        }
    });
}

void DetailTools::toggleClosed() {
    const auto* object = selectedObject();
    if (!object || object->source.shape != Shape::Path) return;
    editor_.changeObject(object->id, "Toggle closed contour", [&](Object& next) {
        int index = 0;
        for (auto& contour : next.source.outline.contours) {
            bool selected = selected_.isEmpty();
            for (size_t i = 0; i < contour.nodes.size(); ++i, ++index) selected |= selected_.contains(index);
            if (selected && contour.nodes.size() >= 3) contour.closed = !contour.closed;
        }
    });
}

void DetailTools::createWarp(int density) {
    if (editor_.selection().size() > 1) editor_.groupSelection();
    const auto* object = selectedObject();
    if (!object) return;
    const auto& scene = editor_.document().scene;
    const auto bounds = object->warp.active() ? object->warp.domain
        : object->source.shape == Shape::Group ? world(*object).inverted().mapRect(geometry_.worldBounds(scene, *object))
                                              : geometry_.get(scene, *object)->bounds;
    if (bounds.isEmpty()) return;
    editor_.changeObject(object->id, "Set warp grid density", [&](Object& next) {
        auto grid = WarpGrid::make(bounds, density, density);
        for (size_t i = 0; i < grid.offsets.size(); ++i) grid.offsets[i] = next.warp.map(grid.point(int(i))) - grid.point(int(i));
        next.warp = std::move(grid);
    });
    selected_.clear();
}

void DetailTools::resetWarp(bool all) {
    const auto* object = selectedObject();
    if (!object || !object->warp.active() || (!all && selected_.isEmpty())) return;
    editor_.changeObject(object->id, all ? "Reset warp grid" : "Reset warp points", [&](Object& next) {
        for (size_t i = 0; i < next.warp.offsets.size(); ++i)
            if (all || selected_.contains(int(i))) next.warp.offsets[i] = {};
    });
}

void DetailTools::deletePoints() {
    const auto* object = selectedObject();
    if (!object || selected_.isEmpty()) return;
    if (view_.tool == Tool::Warp) { resetWarp(false); return; }
    if (view_.tool == Tool::Letter && object->source.shape == Shape::Text) {
        editor_.changeObject(object->id, "Reset character", [&](Object& next) {
            for (int index : selected_) next.source.typography.letters.remove(index);
            composeGlyphs(next.source);
        });
    } else if (view_.tool == Tool::Node && object->source.shape == Shape::Path) {
        editor_.changeObject(object->id, "Delete nodes", [&](Object& next) {
            int index = 0;
            for (auto& contour : next.source.outline.contours) {
                std::erase_if(contour.nodes, [&](const Node&) { return selected_.contains(index++); });
                if (contour.nodes.size() < 3) contour.closed = false;
            }
            std::erase_if(next.source.outline.contours, [](const auto& contour) { return contour.nodes.size() < 2; });
        });
        selected_.clear();
    }
}

void DetailTools::setFreehand(double smooth, double simplify) {
    smoothing_ = std::clamp(smooth, 0., 1.);
    simplify_ = std::clamp(simplify, .1, 15.);
}

void DetailTools::draw(QPainter& p) {
    sync();
    p.setPen(QPen(accent, 1));
    p.setBrush(Qt::NoBrush);
    const auto point = [&](QPointF position, bool selected, bool circle = false) {
        p.setBrush(selected ? accent : QColor("#25202f"));
        if (circle) p.drawEllipse(position, 4, 4);
        else p.drawRect(QRectF(position - QPointF(3.5, 3.5), QSizeF(7, 7)));
        p.setBrush(Qt::NoBrush);
    };
    const auto screen = view_.camera.matrix();
    if (view_.tool == Tool::Pen && !pen_.nodes.empty()) {
        p.drawPath(screen.map(Outline{{pen_}}.path()));
        p.drawLine(view_.camera.screen(pen_.nodes.back().point), cursor_);
        for (const auto& node : pen_.nodes) point(view_.camera.screen(node.point), false);
        return;
    }
    if (gesture_ == Gesture::Draw) {
        if (view_.tool == Tool::Freehand) p.drawPolyline(screen.map(freehand_));
        else if (view_.tool == Tool::Line) p.drawLine(view_.camera.screen(at(start_)), view_.camera.screen(at(cursor_)));
        else p.drawPath(screen.map(makeArc(at(start_), at(cursor_), arcBend_).path()));
        return;
    }
    const auto* object = selectedObject();
    if (!object) return;
    const auto nodes = points(*object);
    if (view_.tool == Tool::Node && object->source.shape == Shape::Path) {
        p.drawPath((world(*object) * screen).map(object->source.outline.path()));
        const auto list = nodeList(object->source.outline);
        for (size_t i = 0; i < nodes.size(); ++i) {
            const auto active = selected_.contains(int(i));
            if (active) {
                const auto& node = *list[i];
                for (const auto handle : {node.in, node.out}) {
                    if (length(handle) <= .001) continue;
                    const auto end = toScreen(*object, node.point + handle);
                    p.drawLine(nodes[i], end);
                    point(end, false, true);
                }
            }
            point(nodes[i], active, list[i]->mode != NodeMode::Corner);
        }
        if (selected_.size() > 1) {
            const auto box = pointBounds(*object);
            p.setPen(QPen(accent, 1, Qt::DashLine));
            p.drawRect(box);
            p.setPen(QPen(accent, 1));
            point(box.bottomRight(), false);
            point({box.center().x(), box.top() - 19}, false, true);
        }
    } else if (view_.tool == Tool::Warp) {
        if (object->warp.active()) {
            const int columns = object->warp.columns;
            for (int i = 0; i < int(nodes.size()); ++i) {
                if (i % columns + 1 < columns) p.drawLine(nodes[i], nodes[i + 1]);
                if (i + columns < int(nodes.size())) p.drawLine(nodes[i], nodes[i + columns]);
            }
        } else if (nodes.size() == 4) {
            p.drawPolygon(QPolygonF{nodes[0], nodes[1], nodes[2], nodes[3]});
        }
        for (size_t i = 0; i < nodes.size(); ++i) point(nodes[i], selected_.contains(int(i)));
    } else if (view_.tool == Tool::Letter) {
        for (const auto& glyph : object->source.typography.glyphs) {
            const auto edit = object->source.typography.letters.value(glyph.index);
            const auto matrix = edit.transform.matrix() * glyph.placement.matrix() * world(*object) * screen;
            const bool active = selected_.contains(glyph.index);
            p.setPen(QPen(accent, 1, active ? Qt::SolidLine : Qt::DotLine));
            p.drawPolygon(matrix.map(QPolygonF(glyph.outline.boundingRect())));
        }
    } else if (view_.tool == Tool::Gradient && object->gradient.kind != FillKind::Solid && !isTextured(object->source.shape)) {
        const auto all = gradientPoints(*object);
        p.drawLine(all[0], all[1]);
        if (object->gradient.kind == FillKind::Radial) p.drawEllipse(all[0], length(all[1] - all[0]), length(all[1] - all[0]));
        for (size_t i = 0; i < all.size(); ++i) point(all[i], int(i) == detail_, i < 2);
    }
    if (gesture_ == Gesture::Box && moved_) {
        p.setPen(QPen(accent, 1, Qt::DashLine));
        p.setBrush(QColor(160, 137, 255, 34));
        p.drawRect(QRectF(start_, cursor_).normalized());
    }
}
}
