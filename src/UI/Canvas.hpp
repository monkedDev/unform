#pragma once

#include "Renderer/Renderer.hpp"
#include "Tools/DetailTools.hpp"
#include <QLabel>
#include <QOpenGLWidget>
#include <QTimer>

namespace unform {
class Canvas : public QOpenGLWidget {
    Q_OBJECT
public:
    explicit Canvas(Editor& editor, QWidget* parent = nullptr);
    ~Canvas() override;
    void fit();
    void zoomBy(double factor);
    void setTool(Tool tool);
    void setGrid(bool visible);
    void setSnap(bool enabled);
    void setSmartSnap(bool enabled) { interaction_.smartSnap = enabled; }
    DetailTools& details() { return details_; }
    Tool tool() const { return interaction_.tool; }
    void isolate(ObjectId id);
    ObjectId isolated() const { return interaction_.isolation; }
    void deleteSelection();
    void pickColor(std::function<void(QColor)> done);
    void setDraft(QSet<ObjectId> objects) { geometry_.setDraft(std::move(objects)); update(); }
    Camera camera() const { return interaction_.camera; }
    QPointF cursorWorld() const { return cursorWorld_; }
    QString device() const { return renderer_.device(); }
    QImage exportImage(QSize size, bool transparent, QString& error);

signals:
    void viewChanged();
    void toolChanged(Tool tool);
    void imagesDropped(const QStringList& paths, QPointF position);

protected:
    void initializeGL() override;
    void resizeGL(int width, int height) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    void cleanup();
    void overlay();
    void refreshPointer(QPointF p);

    Editor& editor_;
    GeometryCache geometry_;
    Renderer renderer_{geometry_};
    Interaction interaction_{editor_, geometry_};
    DetailTools details_{editor_, geometry_, interaction_};
    std::function<void(QColor)> colorPick_;
    bool sampling_ = false;
    QTimer pendingGeometry_;
    QLabel* error_;
    QPointF cursorWorld_;
    QPointF lastPointer_;
    QSize lastViewport_;
    bool grid_ = false;
    bool space_ = false;
    bool fitPending_ = true;
    bool fitted_ = true;
};
}
