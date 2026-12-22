#pragma once

#include "Commands/Editor.hpp"
#include "Geometry/Geometry.hpp"
#include <array>

namespace unform {
enum class Tool { Select, Pan, Rectangle, Ellipse, Polygon, Star, Spiral, Text,
                  Pen, Node, Freehand, Line, Arc, Warp, Letter, Gradient };

struct SelectionFrame {
    QRectF bounds;
    QTransform localToWorld;
    QPointF pivot;
    bool editable = false;
    bool valid = false;
    std::array<QPointF, 4> corners(const Camera& camera) const;
    QPointF rotationHandle(const Camera& camera) const;
};

class Interaction {
public:
    Interaction(Editor& editor, GeometryCache& geometry) : editor_(editor), geometry_(geometry) {}
    Camera camera;
    Tool tool = Tool::Select;
    bool snapToGrid = false;
    bool smartSnap = false;
    ObjectId isolation;
    std::vector<QLineF> snapLines;
    SelectionFrame frame();
    QRectF marquee() const;
    Qt::CursorShape cursor(QPointF p, bool space);
    bool press(QPointF p, Qt::MouseButton button, Qt::KeyboardModifiers keys, bool space);
    void move(QPointF p, Qt::KeyboardModifiers keys);
    bool release(QPointF p, Qt::KeyboardModifiers keys);
    bool cancel();
    bool active() const { return drag_ != Drag::None; }

private:
    enum class Drag { None, Pan, Marquee, Move, Scale, Rotate, Create };
    ObjectId hit(QPointF worldPoint, bool drill = false);
    ObjectId layerAt(const Scene& scene, const Object& object, bool drill) const;
    QPointF snapped(QPointF worldPoint) const;
    void moveObjects(EditorState& current, QPointF end, Qt::KeyboardModifiers keys);

    Editor& editor_;
    GeometryCache& geometry_;
    Drag drag_ = Drag::None;
    QPointF start_;
    QPointF end_;
    QPointF cameraStart_;
    EditorState before_;
    SelectionFrame frame_;
    int scaleCorner_ = 0;
    ObjectId created_;
    bool additive_ = false;
    bool moved_ = false;
    bool isRootSelection(const Scene& scene, const Object& object, const QSet<ObjectId>& selected) const;
};
}
