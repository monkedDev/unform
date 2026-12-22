#include "Scene.hpp"

namespace unform {
bool Source::sameGeometry(const Source& other) const {
    return shape == other.shape && size == other.size && sides == other.sides && inner == other.inner
        && turns == other.turns && glyphs == other.glyphs && outline == other.outline && crop == other.crop
        && typography.emojiQuads == other.typography.emojiQuads;
}

QString shapeName(Shape shape) {
    switch (shape) {
    case Shape::Rectangle: return "Rectangle";
    case Shape::Ellipse: return "Ellipse";
    case Shape::Polygon: return "Polygon";
    case Shape::Star: return "Star";
    case Shape::Spiral: return "Spiral";
    case Shape::Text: return "Text";
    case Shape::Image: return "Image";
    case Shape::Path: return "Path";
    case Shape::Group: return "Group";
    case Shape::Boolean: return "Boolean";
    case Shape::Emoji: return "Emoji";
    }
    return {};
}

Object makeObject(Shape shape, QPointF position) {
    Object result;
    result.source.shape = shape;
    result.name = shapeName(shape);
    result.transform.position = position;
    if (isTextured(shape)) result.fill = Qt::white;
    if (shape == Shape::Star) result.source.sides = 5;
    if (shape == Shape::Spiral) {
        result.stroke = result.fill;
        result.strokeWidth = 4;
    }
    if (shape == Shape::Text) {
        result.source.font = QFont("Segoe UI");
        result.source.font.setPixelSize(112);
        updateGlyphs(result.source);
    }
    return result;
}

Object* Scene::find(ObjectId id) {
    const auto found = std::ranges::find(objects, id, &Object::id);
    return found == objects.end() ? nullptr : &*found;
}

const Object* Scene::find(ObjectId id) const {
    const auto found = std::ranges::find(objects, id, &Object::id);
    return found == objects.end() ? nullptr : &*found;
}

QTransform Scene::parentMatrix(const Object& object) const {
    QTransform matrix;
    auto next = object.parent;
    for (size_t n = 0; !next.isNull() && n < objects.size(); ++n) {
        const auto* parent = find(next);
        if (!parent) break;
        matrix = boundedAffine(matrix * parent->transform.matrix());
        next = parent->parent;
    }
    return matrix;
}

QTransform Scene::worldMatrix(const Object& object) const { return boundedAffine(object.transform.matrix() * parentMatrix(object)); }

bool Scene::descendsFrom(const Object& object, ObjectId ancestor) const {
    auto next = object.parent;
    for (size_t n = 0; !next.isNull() && n < objects.size(); ++n) {
        if (next == ancestor) return true;
        const auto* parent = find(next);
        if (!parent) break;
        next = parent->parent;
    }
    return false;
}

bool Scene::isVisible(const Object& object) const {
    const Object* current = &object;
    for (size_t n = 0; current && n <= objects.size(); ++n, current = find(current->parent))
        if (!current->visible || current->opacity <= 0) return false;
    return true;
}

bool Scene::isLocked(const Object& object) const {
    const Object* current = &object;
    for (size_t n = 0; current && n <= objects.size(); ++n, current = find(current->parent))
        if (current->locked) return true;
    return false;
}
}
