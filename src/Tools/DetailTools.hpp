#pragma once

#include "Tools/Interaction.hpp"
#include <QPainter>

namespace unform {
class DetailTools {
public:
    DetailTools(Editor& editor, GeometryCache& geometry, Interaction& view)
        : editor_(editor), geometry_(geometry), view_(view) {}
    bool active() const { return view_.tool >= Tool::Pen; }
    bool dragging() const { return gesture_ != Gesture::None; }
    bool press(QPointF p, Qt::KeyboardModifiers keys);
    void move(QPointF p, Qt::KeyboardModifiers keys);
    void release(QPointF p, Qt::KeyboardModifiers keys);
    bool doubleClick(QPointF p);
    bool key(int key, Qt::KeyboardModifiers mods);
    void cancel();
    void draw(QPainter& painter);
    void nodeMode(NodeMode mode);
    void segment(Segment type);
    void toggleClosed();
    void createWarp(int density);
    void resetWarp(bool all);
    void deletePoints();
    void setFreehand(double smooth, double simplify);
    ObjectId selectedId() const;

private:
    enum class Gesture { None, PenHandle, Draw, Move, Handle, Scale, Rotate, Box, Letter, Gradient, Perspective };
    const Object* selectedObject() const;
    QTransform world(const Object& object) const;
    QPointF at(QPointF p) const;
    QPointF toScreen(const Object& object, QPointF p) const;
    void sync();
    void commit(Outline outline, const QString& name, bool append = false);
    void finishPen(bool closed, bool append);
    void pickPoints(const Object& object);
    QRectF pointBounds(const Object& object) const;
    std::vector<QPointF> points(const Object& object) const;
    int perspective(const Object& object) const;
    std::vector<QPointF> gradientPoints(const Object& object) const;
    bool splitAt(QPointF p);

    Editor& editor_;
    GeometryCache& geometry_;
    Interaction& view_;
    Gesture gesture_ = Gesture::None;
    EditorState before_;
    ObjectId lastObject_;
    Tool lastTool_ = Tool::Select;
    QPointF start_, cursor_;
    QSet<int> selected_;
    Contour pen_;
    QPolygonF freehand_;
    int detail_ = -1;
    bool incoming_ = false;
    bool additive_ = false;
    bool moved_ = false;
    double smoothing_ = .7;
    double simplify_ = 1.5;
    double arcBend_ = .65;
};
}
