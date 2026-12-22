#include "Editor.hpp"
#include "Geometry/Geometry.hpp"
#include "Serialization/Project.hpp"

namespace unform {
namespace {
std::vector<ObjectId> roots(const EditorState& state) {
    std::vector<ObjectId> result;
    for (const auto& object : state.document.scene.objects) {
        if (!state.selection.contains(object.id) || state.document.scene.isLocked(object)) continue;
        if (std::ranges::none_of(state.selection, [&](ObjectId id) { return state.document.scene.descendsFrom(object, id); }))
            result.push_back(object.id);
    }
    return result;
}

bool vectorArea(Shape shape) {
    return shape != Shape::Spiral && !isTextured(shape) && shape != Shape::Group;
}
}

void Editor::convertToPath() {
    auto ids = roots(state_);
    std::erase_if(ids, [&](ObjectId id) {
        const auto& source = document().scene.find(id)->source;
        return isTextured(source.shape) || source.shape == Shape::Group || source.shape == Shape::Path
            || !source.typography.emojiQuads.empty();
    });
    if (ids.empty()) return;
    change("Convert to path", [&](EditorState& next) {
        GeometryCache cache;
        auto& scene = next.document.scene;
        for (const auto& id : ids) {
            auto& o = *scene.find(id);
            if (o.source.shape == Shape::Boolean) {
                auto input = o;
                input.parent = ObjectId{};
                input.modifiers.clear();
                input.warp = {};
                input.retainedDeforms.clear();
                o.source.outline = Outline::fromPath(cache.get(scene, input)->fillPath, true);
                const auto previous = o.parent;
                for (auto& child : scene.objects) {
                    if (child.parent != id) continue;
                    child.transform.base *= o.transform.matrix();
                    child.parent = previous;
                    child.visible = false;
                }
            } else {
                o.source.outline = Outline::fromPath(sourcePath(o.source), o.source.shape != Shape::Spiral);
            }
            o.source.shape = Shape::Path;
        }
    });
}

void Editor::groupSelection(bool boolean, BooleanOp operation) {
    const auto ids = roots(state_);
    if (ids.size() < 2) return;
    const auto& original = document().scene;
    if (boolean && std::ranges::any_of(ids, [&](ObjectId id) {
        const auto& source = original.find(id)->source;
        return !vectorArea(source.shape) || !source.typography.emojiQuads.empty();
    })) return;
    change(boolean ? "Create live Boolean" : "Group layers", [&](EditorState& next) {
        auto& scene = next.document.scene;
        GeometryCache cache;
        QRectF bounds;
        const auto top = *scene.find(ids.back());
        ObjectId parent = top.parent;
        for (auto id : ids) {
            const auto& child = *scene.find(id);
            if (child.parent != parent) parent = ObjectId{};
            bounds |= cache.worldBounds(scene, child);
        }
        auto group = makeObject(boolean ? Shape::Boolean : Shape::Group, {});
        group.parent = parent;
        group.transform.position = scene.parentMatrix(group).inverted().map(bounds.center());
        const auto localBounds = scene.parentMatrix(group).inverted().mapRect(bounds);
        group.source.size = {std::clamp(localBounds.width(), 1., 1e7), std::clamp(localBounds.height(), 1., 1e7)};
        group.booleanOp = operation;
        if (boolean) {
            group.fill = top.fill;
            group.gradient = top.gradient;
            group.stroke = top.stroke;
            group.strokeWidth = top.strokeWidth;
            group.strokeStyle = top.strokeStyle;
            const QStringList names{"Union", "Difference", "Intersection", "XOR", "Divide"};
            group.name = names[int(operation)];
        }
        const auto inverse = scene.worldMatrix(group).inverted();
        for (auto id : ids) {
            auto& child = *scene.find(id);
            child.transform.base = boundedAffine(child.transform.base * scene.parentMatrix(child) * inverse);
            child.parent = group.id;
        }
        next.selection = {group.id};
        const auto at = std::ranges::find(scene.objects, ids.back(), &Object::id);
        scene.objects.insert(at + 1, std::move(group));
    });
}

void Editor::ungroupSelection() {
    auto ids = roots(state_);
    std::erase_if(ids, [&](ObjectId id) {
        const auto shape = document().scene.find(id)->source.shape;
        return shape != Shape::Group && shape != Shape::Boolean;
    });
    if (ids.empty()) return;
    change("Ungroup layers", [&](EditorState& next) {
        auto& scene = next.document.scene;
        next.selection.clear();
        for (auto id : ids) {
            const auto group = *scene.find(id);
            auto destination = std::ranges::find(scene.objects, id, &Object::id);
            const auto size = size_t(destination - scene.objects.begin());
            size_t before = 0;
            std::vector<Object> children;
            for (size_t i = 0; i < scene.objects.size(); ++i) {
                auto& child = scene.objects[i];
                if (child.mask == id) child.mask = ObjectId{};
                if (child.parent != id) continue;
                if (group.source.shape == Shape::Group) {
                    if (!group.modifiers.empty() || group.warp.active())
                        child.retainedDeforms.push_back({child.transform.matrix(), group.source.size, group.modifiers, group.warp});
                    for (auto field : group.retainedDeforms) {
                        field.localToSpace = boundedAffine(child.transform.matrix() * field.localToSpace);
                        child.retainedDeforms.push_back(std::move(field));
                    }
                }
                child.transform.base = boundedAffine(child.transform.base * group.transform.matrix());
                child.parent = group.parent;
                child.opacity *= group.opacity;
                child.visible &= group.visible;
                if (child.mask.isNull()) { child.mask = group.mask; child.invertMask = group.invertMask; }
                next.selection.insert(child.id);
                children.push_back(child);
                before += i < size ? 1 : 0;
            }
            std::erase_if(scene.objects, [&](const Object& o) {
                return o.id == id || std::ranges::find(children, o.id, &Object::id) != children.end();
            });
            scene.objects.insert(scene.objects.begin() + size - before, children.begin(), children.end());
        }
    });
}

void Editor::separateDivide() {
    const auto ids = roots(state_);
    if (ids.size() != 1) return;
    const auto id = ids.front();
    const auto& scene = document().scene;
    const auto& source = *scene.find(id);
    if (source.source.shape != Shape::Boolean || source.booleanOp != BooleanOp::Divide) return;
    GeometryCache cache;
    auto regions = cache.divideParts(scene, source);
    if (regions.empty()) return;
    change("Extract divided regions", [&](EditorState& state) {
        auto& next = state.document.scene;
        const auto index = std::ranges::find(next.objects, id, &Object::id) - next.objects.begin();
        next.objects[index].visible = false;
        state.selection.clear();
        std::vector<Object> parts;
        for (const auto& region : regions) {
            auto piece = source;
            piece.id = ObjectId::createUuid();
            piece.source.shape = Shape::Path;
            piece.name = QString("Region %1").arg(parts.size() + 1);
            piece.source.outline = Outline::fromPath(region, true);
            state.selection.insert(piece.id);
            parts.push_back(std::move(piece));
        }
        next.objects.insert(next.objects.begin() + index + 1, parts.begin(), parts.end());
    });
}

void Editor::makeMask(bool inverted) {
    const auto ids = roots(state_);
    if (ids.size() < 2) return;
    const auto id = ids.back();
    if (!vectorArea(document().scene.find(id)->source.shape)) return;
    change(inverted ? "Apply inverse clip" : "Apply clip", [&](EditorState& state) {
        for (size_t i = 0; i + 1 < ids.size(); ++i) {
            auto& object = *state.document.scene.find(ids[i]);
            object.mask = id;
            object.invertMask = inverted;
        }
        state.selection.remove(id);
    });
}

void Editor::clearMasks() {
    auto ids = roots(state_);
    std::erase_if(ids, [&](ObjectId id) { return document().scene.find(id)->mask.isNull(); });
    if (ids.empty()) return;
    change("Release clip", [&](EditorState& state) {
        for (auto id : ids) state.document.scene.find(id)->mask = ObjectId{};
    });
}

void Editor::align(int axis, int edge, bool toCanvas, bool distribute) {
    auto ids = roots(state_);
    if (ids.size() < size_t(distribute ? 3 : toCanvas ? 1 : 2)) return;
    const auto& scene = document().scene;
    struct Measure { ObjectId id; double low, high; };
    std::vector<Measure> measured;
    GeometryCache cache;
    for (auto id : ids) {
        const auto bounds = cache.worldBounds(scene, *scene.find(id));
        if (bounds.isEmpty()) continue;
        measured.push_back({id, axis ? bounds.top() : bounds.left(), axis ? bounds.bottom() : bounds.right()});
    }
    if (measured.size() < size_t(distribute ? 3 : 1)) return;
    const auto value = [edge](const Measure& m) { return std::lerp(m.low, m.high, edge / 2.); };
    std::ranges::stable_sort(measured, [&](const auto& a, const auto& b) { return value(a) < value(b); });
    const double low = toCanvas ? 0 : std::ranges::min(measured, {}, &Measure::low).low;
    const double high = toCanvas ? (axis ? document().size.height() : document().size.width())
                                 : std::ranges::max(measured, {}, &Measure::high).high;
    change(distribute ? "Distribute layers" : "Align layers", [&](EditorState& state) {
        for (size_t i = 0; i < measured.size(); ++i) {
            const auto& item = measured[i];
            const double target = distribute ? std::lerp(value(measured.front()), value(measured.back()),
                double(i) / (measured.size() - 1)) : std::lerp(low, high, edge / 2.);
            auto* object = state.document.scene.find(item.id);
            const auto inverse = (object->transform.base * state.document.scene.parentMatrix(*object)).inverted();
            const double delta = target - value(item);
            object->transform.position += inverse.map(axis ? QPointF(0, delta) : QPointF(delta, 0)) - inverse.map(QPointF());
        }
    });
}

QByteArray Editor::copySelection() const {
    const auto ids = roots(state_);
    if (ids.empty()) return {};
    Document copy = document();
    copy.scene.objects.clear();
    const auto& scene = document().scene;
    QSet<ObjectId> include;
    for (const auto& object : scene.objects) {
        if (std::ranges::any_of(ids, [&](ObjectId id) { return id == object.id || scene.descendsFrom(object, id); }))
            include.insert(object.id);
    }
    for (const auto& object : scene.objects)
        if (include.contains(object.id) && !object.mask.isNull()) include.insert(object.mask);
    for (auto object : scene.objects) {
        if (!include.contains(object.id)) continue;
        if (!include.contains(object.parent)) {
            object.transform.base *= scene.parentMatrix(object);
            object.parent = ObjectId{};
        }
        if (!include.contains(object.mask)) object.mask = ObjectId{};
        copy.scene.objects.push_back(std::move(object));
    }
    return encodeProject(copy);
}

bool Editor::pasteObjects(const QByteArray& data) {
    QString error;
    auto content = decodeProject(data, error);
    if (!content || content->scene.objects.empty()) return false;
    change("Paste layers", [&](EditorState& state) {
        QHash<ObjectId, ObjectId> ids;
        QSet<ObjectId> masks;
        for (const auto& object : content->scene.objects) {
            ids.insert(object.id, ObjectId::createUuid());
            if (!object.mask.isNull()) masks.insert(object.mask);
        }
        state.selection.clear();
        for (auto& object : content->scene.objects) {
            const bool select = object.parent.isNull() && !masks.contains(object.id);
            object.id = ids.value(object.id);
            object.parent = ids.value(object.parent);
            object.mask = ids.value(object.mask);
            if (object.parent.isNull()) object.transform.base *= QTransform::fromTranslate(16, 16);
            if (select) state.selection.insert(object.id);
            state.document.scene.objects.push_back(std::move(object));
        }
    });
    return true;
}

void Editor::copyStyle() {
    if (selection().isEmpty()) return;
    if (const auto* object = document().scene.find(*selection().begin())) copiedStyle_ = *object;
}

void Editor::pasteStyle() {
    const auto ids = roots(state_);
    if (!copiedStyle_ || ids.empty()) return;
    change("Paste appearance", [&](EditorState& state) {
        for (auto id : ids) {
            auto& object = *state.document.scene.find(id);
            object.fill = copiedStyle_->fill;
            object.stroke = copiedStyle_->stroke;
            object.strokeWidth = copiedStyle_->strokeWidth;
            object.strokeStyle = copiedStyle_->strokeStyle;
            object.gradient = copiedStyle_->gradient;
            object.opacity = copiedStyle_->opacity;
        }
    });
}

void Editor::copyModifiers() {
    if (selection().isEmpty()) return;
    if (const auto* object = document().scene.find(*selection().begin())) copiedModifiers_ = object->modifiers;
}

void Editor::pasteModifiers() {
    const auto ids = roots(state_);
    if (!copiedModifiers_ || ids.empty()) return;
    change("Paste modifiers", [&](EditorState& state) {
        for (auto id : ids) state.document.scene.find(id)->modifiers = *copiedModifiers_;
    });
}
}
