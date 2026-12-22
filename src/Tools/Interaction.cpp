#include "Interaction.hpp"

namespace unform {
namespace {
std::array<QPointF, 4> localCorners(const QRectF& rect) {
    return {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()};
}
}

std::array<QPointF, 4> SelectionFrame::corners(const Camera& camera) const {
    auto points = localCorners(bounds);
    for (auto& point : points) point = camera.screen(localToWorld.map(point));
    return points;
}

QPointF SelectionFrame::rotationHandle(const Camera& camera) const {
    const auto points = corners(camera);
    const auto top = (points[0] + points[1]) / 2;
    const auto bottom = (points[2] + points[3]) / 2;
    const auto direction = top - bottom;
    return top + direction * (24 / std::max(.001, length(direction)));
}

SelectionFrame Interaction::frame() {
    SelectionFrame result;
    int found = 0;
    const Object* only = nullptr;
    QRectF group;
    bool locked = false;
    const auto& scene = editor_.document().scene;
    for (const auto& object : scene.objects) {
        if (!scene.isVisible(object) || !isRootSelection(scene, object, editor_.selection())) continue;
        const auto bounds = geometry_.worldBounds(scene, object);
        if (bounds.isEmpty() && object.source.shape != Shape::Path) continue;
        locked |= scene.isLocked(object);
        ++found;
        only = &object;
        group |= bounds;
    }
    if (!found) return result;
    result.valid = true;
    result.editable = !locked;
    if (found == 1 && only->source.shape != Shape::Group) {
        result.bounds = geometry_.get(scene, *only)->bounds;
        if (result.bounds.width() < 1e-4) result.bounds.adjust(-.5, 0, .5, 0);
        if (result.bounds.height() < 1e-4) result.bounds.adjust(0, -.5, 0, .5);
        result.localToWorld = scene.worldMatrix(*only);
        result.pivot = result.localToWorld.map(only->transform.pivot);
    } else {
        result.bounds = group;
        result.pivot = group.center();
    }
    return result;
}

bool Interaction::isRootSelection(const Scene& scene, const Object& object, const QSet<ObjectId>& selected) const {
    return selected.contains(object.id) && std::ranges::none_of(selected, [&](ObjectId id) {
        return scene.descendsFrom(object, id);
    });
}

ObjectId Interaction::layerAt(const Scene& scene, const Object& object, bool drill) const {
    if (drill) return object.id;
    auto* node = &object;
    while (!node->parent.isNull() && node->parent != isolation) {
        const auto* parent = scene.find(node->parent);
        if (!parent) break;
        node = parent;
    }
    return node->id;
}

ObjectId Interaction::hit(QPointF position, bool drill) {
    const auto& scene = editor_.document().scene;
    QSet<ObjectId> masks;
    QHash<ObjectId, std::vector<const Object*>> levels;
    for (const auto& object : scene.objects) {
        levels[object.parent].push_back(&object);
        if (!object.mask.isNull()) masks.insert(object.mask);
    }
    const auto* isolated = scene.find(isolation);
    const auto search = [&](auto&& recurse, ObjectId root, bool clipped) -> ObjectId {
        const auto list = levels.value(root);
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            const auto* object = *it;
            if (scene.isLocked(*object) || !scene.isVisible(*object) || (masks.contains(object->id) && isolation != object->id)) continue;
            if (isolated && object->id != isolation && !scene.descendsFrom(*object, isolation)
                && !scene.descendsFrom(*isolated, object->id)) continue;
            if (object->source.shape == Shape::Group) {
                const auto match = recurse(recurse, object->id, clipped || !object->mask.isNull());
                if (!match.isNull()) return match;
                continue;
            }
            if ((clipped || !object->mask.isNull())
                && !geometry_.maskArea(scene, *object, QRectF(QPointF(), editor_.document().size)).contains(position)) continue;
            bool invertible = false;
            const auto p = scene.worldMatrix(*object).inverted(&invertible).map(position);
            if (!invertible) continue;
            const auto geometry = geometry_.get(scene, *object);
            const bool filled = isTextured(object->source.shape) || object->fill.alpha() || object->gradient.kind != FillKind::Solid;
            if ((filled && geometry->fillPath.contains(p)) || (object->stroke.alpha() && geometry->strokePath.contains(p))
                || geometry->emojiPath.contains(p))
                return layerAt(scene, *object, drill);
        }
        return {};
    };
    bool clipped = false;
    if (isolated) {
        for (auto parent = scene.find(isolated->parent); parent; parent = scene.find(parent->parent))
            clipped |= !parent->mask.isNull();
    }
    return search(search, isolated ? isolated->parent : ObjectId{}, clipped);
}

QRectF Interaction::marquee() const {
    return drag_ == Drag::Marquee && moved_ ? QRectF(start_, end_).normalized() : QRectF{};
}

Qt::CursorShape Interaction::cursor(QPointF p, bool space) {
    if (drag_ == Drag::Pan) return Qt::ClosedHandCursor;
    if (tool == Tool::Pan || space) return Qt::OpenHandCursor;
    if (tool != Tool::Select) return Qt::CrossCursor;
    const auto box = frame();
    if (box.valid && box.editable) {
        if (length(p - box.rotationHandle(camera)) <= 9) return Qt::CrossCursor;
        const auto points = box.corners(camera);
        for (size_t i = 0; i < points.size(); ++i)
            if (length(p - points[i]) <= 9) return i % 2 ? Qt::SizeBDiagCursor : Qt::SizeFDiagCursor;
    }
    return Qt::ArrowCursor;
}

QPointF Interaction::snapped(QPointF point) const {
    return snapToGrid ? snap(point, editor_.document().grid) : point;
}

bool Interaction::press(QPointF p, Qt::MouseButton button, Qt::KeyboardModifiers keys, bool space) {
    if (active() || (button != Qt::LeftButton && button != Qt::MiddleButton)) return false;
    start_ = end_ = p;
    moved_ = false;
    snapLines.clear();
    if (button == Qt::MiddleButton || tool == Tool::Pan || space) {
        drag_ = Drag::Pan;
        cameraStart_ = camera.offset;
        return true;
    }
    before_ = editor_.state();
    if (tool >= Tool::Rectangle && tool <= Tool::Text) {
        drag_ = Drag::Create;
        const auto shape = Shape(int(tool) - int(Tool::Rectangle));
        auto object = makeObject(shape, snapped(camera.world(p)));
        const auto& scene = before_.document.scene;
        const auto* group = scene.find(isolation);
        if (group && group->source.shape == Shape::Group) {
            object.parent = group->id;
            object.transform.base = scene.worldMatrix(*group).inverted();
        }
        created_ = object.id;
        auto current = before_;
        current.selection = {object.id};
        current.document.scene.objects.push_back(std::move(object));
        editor_.preview(std::move(current));
        return true;
    }
    frame_ = frame();
    if (frame_.valid && frame_.editable) {
        if (length(p - frame_.rotationHandle(camera)) <= 9) {
            drag_ = Drag::Rotate;
            return true;
        }
        const auto points = frame_.corners(camera);
        for (int i = 0; i < 4; ++i) {
            if (length(p - points[i]) > 9) continue;
            scaleCorner_ = i;
            drag_ = Drag::Scale;
            return true;
        }
    }
    additive_ = keys.testFlag(Qt::ShiftModifier) || keys.testFlag(Qt::ControlModifier);
    const auto object = hit(camera.world(p), keys.testFlag(Qt::AltModifier));
    auto selection = additive_ ? before_.selection : QSet<ObjectId>();
    if (object.isNull()) {
        drag_ = Drag::Marquee;
    } else {
        if (additive_ && selection.contains(object)) {
            selection.remove(object);
            editor_.select(std::move(selection));
            drag_ = Drag::None;
            return true;
        }
        if (!additive_ && before_.selection.contains(object)) selection = before_.selection;
        selection.insert(object);
        drag_ = Drag::Move;
    }
    editor_.select(std::move(selection));
    if (drag_ == Drag::Move) before_ = editor_.state();
    return true;
}

void Interaction::moveObjects(EditorState& current, QPointF end, Qt::KeyboardModifiers keys) {
    auto& scene = current.document.scene;
    const auto selected = [&](const Object& o) {
        return isRootSelection(scene, o, current.selection) && scene.isVisible(o) && !scene.isLocked(o);
    };
    const QPointF begin = camera.world(start_);
    const bool constrain = keys.testFlag(Qt::ShiftModifier);
    if (drag_ == Drag::Move) {
        auto delta = end - begin;
        if (constrain) {
            if (std::abs(delta.x()) > std::abs(delta.y())) delta.setY(0);
            else delta.setX(0);
        }
        const auto primary = std::ranges::find_if(scene.objects, selected);
        if (primary == scene.objects.end()) return;
        const auto anchor = scene.worldMatrix(*primary).map(primary->transform.pivot);
        delta = snapped(anchor + delta) - anchor;
        snapLines.clear();
        if (smartSnap) {
            QRectF moving;
            const auto paper = QRectF(QPointF(), current.document.size);
            std::vector<double> x{paper.left(), paper.center().x(), paper.right()};
            std::vector<double> y{paper.top(), paper.center().y(), paper.bottom()};
            x.insert(x.end(), current.document.guidesX.begin(), current.document.guidesX.end());
            y.insert(y.end(), current.document.guidesY.begin(), current.document.guidesY.end());
            for (const auto& other : scene.objects) {
                if (!scene.isVisible(other) || scene.isLocked(other)) continue;
                if (selected(other)) {
                    moving |= geometry_.worldBounds(scene, other);
                    continue;
                }
                if (std::ranges::any_of(current.selection, [&](ObjectId id) { return scene.descendsFrom(other, id); })) continue;
                const auto box = geometry_.worldBounds(scene, other);
                if (box.isEmpty()) continue;
                x.insert(x.end(), {box.left(), box.center().x(), box.right()});
                y.insert(y.end(), {box.top(), box.center().y(), box.bottom()});
            }
            moving.translate(delta);
            const auto nearest = [&](const std::vector<double>& candidates, std::array<double,3> values, bool horizontal) {
                const double tolerance = 6 / camera.zoom;
                double gap = tolerance, shift = 0, match = 0;
                for (auto candidate : candidates) for (auto value : values) {
                    if (std::abs(candidate - value) < gap) {
                        match = candidate; shift = candidate - value; gap = std::abs(shift);
                    }
                }
                if (gap < tolerance)
                    snapLines.push_back(horizontal ? QLineF(match, paper.top(), match, paper.bottom())
                                                   : QLineF(paper.left(), match, paper.right(), match));
                return shift;
            };
            if (!constrain || delta.x() != 0) delta.rx() += nearest(x, {moving.left(), moving.center().x(), moving.right()}, true);
            if (!constrain || delta.y() != 0) delta.ry() += nearest(y, {moving.top(), moving.center().y(), moving.bottom()}, false);
        }
        for (auto& object : scene.objects) {
            if (!selected(object)) continue;
            const auto inverse = (object.transform.base * scene.parentMatrix(object)).inverted();
            object.transform.position += inverse.map(delta) - inverse.map(QPointF());
        }
        return;
    }
    if (drag_ == Drag::Rotate) {
        const auto from = begin - frame_.pivot;
        const auto to = end - frame_.pivot;
        double angle = std::remainder((std::atan2(to.y(), to.x()) - std::atan2(from.y(), from.x())) * 180 / pi, 360);
        if (constrain) angle = std::round(angle / 15) * 15;
        QTransform rotation;
        rotation.translate(frame_.pivot.x(), frame_.pivot.y()).rotate(angle).translate(-frame_.pivot.x(), -frame_.pivot.y());
        for (auto& object : scene.objects) {
            if (!selected(object)) continue;
            if (object.parent.isNull() && object.transform.base.isIdentity()) {
                object.transform.rotation = std::remainder(object.transform.rotation + angle, 360);
                object.transform.position = rotation.map(object.transform.position);
            } else {
                const auto parent = scene.parentMatrix(object);
                object.transform.base = boundedAffine(object.transform.base * parent * rotation * parent.inverted());
            }
        }
        return;
    }
    const auto corners = localCorners(frame_.bounds);
    const QPointF opposite = corners[(scaleCorner_ + 2) % 4];
    const QPointF old = corners[scaleCorner_] - opposite;
    const auto inverse = frame_.localToWorld.inverted();
    const auto changed = inverse.map(snapped(end)) - inverse.map(begin) + old;
    double x = std::clamp(changed.x() / old.x(), .01, 100.0);
    double y = std::clamp(changed.y() / old.y(), .01, 100.0);
    const int count = int(std::ranges::count_if(scene.objects, selected));
    if (constrain || count > 1) x = y = std::clamp(dot(changed, old) / dot(old, old), .01, 100.0);
    QTransform scale;
    scale.translate(opposite.x(), opposite.y()).scale(x,y).translate(-opposite.x(), -opposite.y());
    const auto operation = inverse * scale * frame_.localToWorld;
    for (auto& object : scene.objects) {
        if (!selected(object)) continue;
        auto& transform = object.transform;
        if (object.parent.isNull() && transform.base.isIdentity()) {
            transform.position = operation.map(transform.position);
            transform.scale = {std::clamp(transform.scale.x() * x, -1e4, 1e4), std::clamp(transform.scale.y() * y, -1e4, 1e4)};
        } else {
            const auto parent = scene.parentMatrix(object);
            transform.base = boundedAffine(transform.base * parent * operation * parent.inverted());
        }
    }
}

void Interaction::move(QPointF p, Qt::KeyboardModifiers keys) {
    if (!active()) return;
    end_ = p;
    moved_ = moved_ || length(end_ - start_) >= 3;
    if (drag_ == Drag::Pan) {
        camera.offset = cameraStart_ + p - start_;
        return;
    }
    if (drag_ == Drag::Marquee || !moved_) return;
    auto current = before_;
    if (drag_ == Drag::Create) {
        auto object = *editor_.document().scene.find(created_);
        const auto from = snapped(camera.world(start_));
        auto to = snapped(camera.world(end_));
        if (keys.testFlag(Qt::ShiftModifier)) {
            const auto delta = to - from;
            const double side = std::max(std::abs(delta.x()), std::abs(delta.y()));
            to = from + QPointF(std::copysign(side, delta.x()), std::copysign(side, delta.y()));
        }
        const auto rect = QRectF(from, to).normalized();
        object.transform.position = rect.center();
        if (object.source.shape != Shape::Text)
            object.source.size = {std::max(1.0, rect.width()), std::max(1.0, rect.height())};
        current.selection = {object.id};
        current.document.scene.objects.push_back(std::move(object));
    } else {
        moveObjects(current, camera.world(p), keys);
    }
    editor_.preview(std::move(current));
}

bool Interaction::release(QPointF p, Qt::KeyboardModifiers keys) {
    if (!active()) return false;
    move(p, keys);
    if (drag_ == Drag::Marquee && moved_) {
        auto selection = additive_ ? before_.selection : QSet<ObjectId>();
        QPainterPath box;
        box.addRect(QRectF(camera.world(start_), camera.world(end_)).normalized());
        const auto& scene = editor_.document().scene;
        QSet<ObjectId> masks;
        for (const auto& layer : scene.objects) if (!layer.mask.isNull()) masks.insert(layer.mask);
        for (const auto& object : scene.objects) {
            if (!scene.isVisible(object) || scene.isLocked(object) || object.source.shape == Shape::Group) continue;
            if (masks.contains(object.id) && object.id != isolation) continue;
            bool booleanOperand = false;
            for (auto parent = scene.find(object.parent); parent && parent->id != isolation; parent = scene.find(parent->parent))
                booleanOperand |= parent->source.shape == Shape::Boolean;
            if (booleanOperand && object.id != isolation) continue;
            if (!isolation.isNull() && scene.find(isolation) && isolation != object.id && !scene.descendsFrom(object, isolation)) continue;
            const auto geometry = geometry_.get(scene, object);
            const auto transform = scene.worldMatrix(object);
            if (((object.fill.alpha() || isTextured(object.source.shape) || object.gradient.kind != FillKind::Solid)
                 && transform.map(geometry->fillPath).intersects(box)) || transform.map(geometry->emojiPath).intersects(box)
                || (object.stroke.alpha() && transform.map(geometry->strokePath).intersects(box)))
                selection.insert(layerAt(scene, object, false));
        }
        editor_.select(std::move(selection));
    } else if (drag_ == Drag::Create) {
        editor_.finishPreview("Create " + shapeName(editor_.document().scene.find(created_)->source.shape), std::move(before_));
        tool = Tool::Select;
    } else if (moved_ && drag_ != Drag::Pan && drag_ != Drag::Marquee) {
        editor_.finishPreview(drag_ == Drag::Move ? "Move objects" : drag_ == Drag::Scale ? "Scale objects" : "Rotate objects",
                              std::move(before_));
    }
    before_ = {};
    drag_ = Drag::None;
    snapLines.clear();
    return true;
}

bool Interaction::cancel() {
    if (!active()) return false;
    if (drag_ == Drag::Pan) camera.offset = cameraStart_;
    else editor_.preview(std::move(before_));
    drag_ = Drag::None;
    before_ = {};
    snapLines.clear();
    return true;
}
}
