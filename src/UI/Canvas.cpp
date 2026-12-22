#include "Canvas.hpp"
#include <QKeyEvent>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QUrl>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>

namespace unform {
Canvas::Canvas(Editor& editor, QWidget* parent)
    : QOpenGLWidget(parent), editor_(editor), error_(new QLabel(this)) {
    setObjectName("canvas");
    setMouseTracking(true);
    setAcceptDrops(true);
    geometry_.setBackground(true);
    pendingGeometry_.setSingleShot(true);
    pendingGeometry_.setInterval(25);
    connect(&pendingGeometry_, &QTimer::timeout, this, QOverload<>::of(&Canvas::update));
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(250, 200);
    error_->setAlignment(Qt::AlignCenter);
    error_->setWordWrap(true);
    error_->hide();
    connect(&editor_, &Editor::changed, this, [this] {
        if (!interaction_.isolation.isNull() && !editor_.document().scene.find(interaction_.isolation))
            interaction_.isolation = ObjectId{};
        update();
    });
}

Canvas::~Canvas() { cleanup(); }

void Canvas::initializeGL() {
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Canvas::cleanup, Qt::DirectConnection);
    QString error;
    if (!renderer_.initialize(error)) {
        error_->setText(error);
        error_->setGeometry(rect().adjusted(20, 20, -20, -20));
        error_->show();
        return;
    }
    error_->hide();
    emit viewChanged();
}

void Canvas::cleanup() {
    if (!context()) return;
    disconnect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Canvas::cleanup);
    if (!renderer_.ready()) return;
    makeCurrent();
    renderer_.release();
    doneCurrent();
}

void Canvas::resizeGL(int width, int height) {
    const QSize next(width, height);
    if (fitted_ || fitPending_) fit();
    else interaction_.camera.offset += QPointF(width - lastViewport_.width(), height - lastViewport_.height()) / 2;
    lastViewport_ = next;
    error_->setGeometry(rect().adjusted(20, 20, -20, -20));
}

void Canvas::paintGL() {
    if (!renderer_.ready()) return;
    if (fitPending_) fit();
    const double dpr = devicePixelRatioF();
    renderer_.preview(editor_.document(), interaction_.camera,
                      QSize(qRound(width() * dpr), qRound(height() * dpr)), dpr, grid_ && !sampling_, interaction_.isolation);
    if (!sampling_) overlay();
    if (geometry_.hasPending() && !pendingGeometry_.isActive()) pendingGeometry_.start();
}

void Canvas::overlay() {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor("#47444e"), 1));
    painter.drawRect(interaction_.camera.matrix().mapRect(QRectF(QPointF(), editor_.document().size)));
    const auto frame = details_.active() ? SelectionFrame{} : interaction_.frame();
    const QColor accent("#a897ff");
    if (frame.valid) {
        const auto points = frame.corners(interaction_.camera);
        const QPolygonF polygon{points[0], points[1], points[2], points[3]};
        painter.setPen(QPen(frame.editable ? accent : QColor("#a09aa8"), 1, frame.editable ? Qt::SolidLine : Qt::DashLine));
        painter.drawPolygon(polygon);
        if (frame.editable) {
            painter.setBrush(QColor("#211b32"));
            const auto handle = frame.rotationHandle(interaction_.camera);
            painter.drawLine((points[0] + points[1]) / 2, handle);
            painter.drawEllipse(handle, 4, 4);
            for (const auto& point : points) painter.drawRect(QRectF(point - QPointF(3.5, 3.5), QSizeF(7, 7)));
            const auto pivot = interaction_.camera.screen(frame.pivot);
            painter.drawLine(pivot + QPointF(-4, 0), pivot + QPointF(4, 0));
            painter.drawLine(pivot + QPointF(0, -4), pivot + QPointF(0, 4));
        }
    }
    if (const auto box = interaction_.marquee(); !box.isEmpty()) {
        painter.setPen(QPen(accent, 1, Qt::DashLine));
        painter.setBrush(QColor(160, 137, 255, 34));
        painter.drawRect(box);
    }
    const auto camera = interaction_.camera;
    const auto paper = camera.matrix().mapRect(QRectF(QPointF(), editor_.document().size));
    painter.setPen(QPen(QColor("#9876d9"), 1, Qt::DashLine));
    for (double value : editor_.document().guidesX) {
        const auto x = camera.screen({value, 0}).x();
        painter.drawLine(QPointF(x, paper.top()), QPointF(x, paper.bottom()));
    }
    for (double value : editor_.document().guidesY) {
        const auto y = camera.screen({0, value}).y();
        painter.drawLine(QPointF(paper.left(), y), QPointF(paper.right(), y));
    }
    painter.setPen(QPen(QColor("#d08afa"), 1));
    for (const auto& line : interaction_.snapLines)
        painter.drawLine(camera.screen(line.p1()), camera.screen(line.p2()));
    if (details_.active()) details_.draw(painter);
}

void Canvas::fit() {
    if (size().isEmpty()) return;
    interaction_.camera.fit(editor_.document().size, size(), 44);
    fitPending_ = false;
    fitted_ = true;
    refreshPointer(lastPointer_);
    update();
}

void Canvas::zoomBy(double factor) {
    interaction_.camera.zoomAt(QPointF(width() / 2., height() / 2.), factor);
    fitted_ = false;
    refreshPointer(lastPointer_);
    update();
}

void Canvas::setTool(Tool tool) {
    interaction_.cancel();
    details_.cancel();
    colorPick_ = {};
    interaction_.tool = tool;
    setCursor(interaction_.cursor(lastPointer_, space_));
    setFocus(Qt::ShortcutFocusReason);
    emit toolChanged(tool);
}

void Canvas::isolate(ObjectId id) {
    interaction_.isolation = id;
    if (!id.isNull()) editor_.select({id});
    emit viewChanged();
    update();
}

void Canvas::deleteSelection() {
    if (tool() == Tool::Node || tool() == Tool::Warp || tool() == Tool::Letter) details_.deletePoints();
    else editor_.removeSelected();
    update();
}

void Canvas::pickColor(std::function<void(QColor)> done) {
    colorPick_ = std::move(done);
    setFocus(Qt::ShortcutFocusReason);
    setCursor(Qt::CrossCursor);
}

void Canvas::setGrid(bool visible) { grid_ = visible; update(); }
void Canvas::setSnap(bool enabled) { interaction_.snapToGrid = enabled; }

QImage Canvas::exportImage(QSize size, bool transparent, QString& error) {
    if (!renderer_.ready()) {
        error = "The canvas OpenGL context is unavailable.";
        return {};
    }
    makeCurrent();
    geometry_.setDraft({});
    geometry_.setBackground(false);
    auto image = renderer_.exportImage(editor_.document(), size, transparent, error);
    geometry_.setBackground(true);
    doneCurrent();
    update();
    return image;
}

void Canvas::refreshPointer(QPointF p) {
    lastPointer_ = p;
    cursorWorld_ = interaction_.camera.world(p);
    setCursor(interaction_.cursor(p, space_));
    emit viewChanged();
}

void Canvas::mousePressEvent(QMouseEvent* event) {
    setFocus(Qt::MouseFocusReason);
    if (colorPick_ && event->button() == Qt::LeftButton) {
        sampling_ = true;
        const auto snapshot = grabFramebuffer();
        sampling_ = false;
        const auto p = (event->position() * devicePixelRatioF()).toPoint();
        auto done = std::exchange(colorPick_, {});
        if (snapshot.rect().contains(p)) done(snapshot.pixelColor(p));
        refreshPointer(event->position());
        update();
        return;
    }
    if (details_.active() && event->button() == Qt::LeftButton && !space_) {
        details_.press(event->position(), event->modifiers());
        refreshPointer(event->position());
        update();
        return;
    }
    if (interaction_.press(event->position(), event->button(), event->modifiers(), space_)) {
        refreshPointer(event->position());
        update();
    }
}

void Canvas::mouseMoveEvent(QMouseEvent* event) {
    const auto offset = interaction_.camera.offset;
    interaction_.move(event->position(), event->modifiers());
    if (details_.active() && !interaction_.active()) details_.move(event->position(), event->modifiers());
    if (offset != interaction_.camera.offset) fitted_ = false;
    refreshPointer(event->position());
    if (interaction_.active() || details_.active()) update();
}

void Canvas::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton) return;
    if (details_.dragging() && !interaction_.active()) {
        details_.release(event->position(), event->modifiers());
        refreshPointer(event->position());
        update();
        return;
    }
    const auto before = interaction_.tool;
    if (interaction_.release(event->position(), event->modifiers())) {
        if (before != interaction_.tool) emit toolChanged(interaction_.tool);
        refreshPointer(event->position());
        update();
    }
}

void Canvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (details_.active() && event->button() == Qt::LeftButton && details_.doubleClick(event->position())) update();
    else mousePressEvent(event);
}

void Canvas::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void Canvas::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const auto& url : event->mimeData()->urls())
        if (url.isLocalFile()) paths.append(url.toLocalFile());
    if (paths.isEmpty()) return;
    emit imagesDropped(paths, interaction_.camera.world(event->position()));
    event->acceptProposedAction();
}

void Canvas::wheelEvent(QWheelEvent* event) {
    if (interaction_.active() || details_.dragging()) return;
    const double delta = event->angleDelta().y() ? event->angleDelta().y() : event->pixelDelta().y() * 4;
    interaction_.camera.zoomAt(event->position(), std::pow(1.16, delta / 120));
    fitted_ = false;
    refreshPointer(event->position());
    update();
    event->accept();
}

void Canvas::keyPressEvent(QKeyEvent* event) {
    if (details_.active() && details_.key(event->key(), event->modifiers())) {
        update();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space) {
        space_ = true;
        refreshPointer(lastPointer_);
        event->accept();
    } else if (event->key() == Qt::Key_Escape) {
        if (colorPick_) colorPick_ = {};
        else if (!interaction_.cancel()) {
            if (!interaction_.isolation.isNull()) isolate({});
            else editor_.select({});
        }
        update();
        event->accept();
    } else QOpenGLWidget::keyPressEvent(event);
}

void Canvas::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_ = false;
        refreshPointer(lastPointer_);
    } else QOpenGLWidget::keyReleaseEvent(event);
}

void Canvas::focusOutEvent(QFocusEvent* event) {
    space_ = false;
    interaction_.cancel();
    if (details_.dragging()) details_.cancel();
    update();
    QOpenGLWidget::focusOutEvent(event);
}
}
