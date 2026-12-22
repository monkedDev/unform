#include "MainWindow.hpp"
#include "Theme.hpp"
#include <QClipboard>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QImageReader>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QToolButton>

namespace unform {
namespace {
constexpr char objectMime[] = "application/x-unform-objects";
struct ToolInfo { Tool tool; const char* text; const char* iconName; const char* key; const char* hint; };
constexpr ToolInfo advancedTools[]{
    {Tool::Pen, "Pen", "pen", "N", "Click to place nodes · Drag for curves · Enter to finish · Shift adds to selected path"},
    {Tool::Node, "Node Edit", "node", "A", "Double-click an edge to split · Shift to add nodes to selection · Right-click for node commands"},
    {Tool::Freehand, "Freehand", "freehand", "F", "Drag to draw a path · Right-click for smoothing and simplification"},
    {Tool::Line, "Line", "lineTool", "I", "Drag between endpoints"},
    {Tool::Arc, "Arc", "arc", "U", "Drag between endpoints · Alt reverses the arc"},
    {Tool::Warp, "Warp", "warp", "W", "Right-click to create a mesh · Shift to select several points · Delete resets points"},
    {Tool::Letter, "Character Edit", "text", "K", "Drag a glyph · Ctrl stretches · Alt rotates · Shift bends"},
    {Tool::Gradient, "Gradient Edit", "gradient", "G", "Drag endpoints or stops · Double-click the axis to add a stop"},
};
}

void MainWindow::updateTool(Tool tool) {
    if (tool < Tool::Pen) {
        tools_[int(tool)]->setChecked(true);
        detailButton_->setChecked(false);
        toolHint_->setText("Scroll to zoom  ·  Space + drag to pan");
        return;
    }
    for (auto* b : tools_) {
        b->setAutoExclusive(false);
        b->setChecked(false);
        b->setAutoExclusive(true);
    }
    const auto found = std::ranges::find(advancedTools, tool, &ToolInfo::tool);
    if (found != std::end(advancedTools)) {
        detailButton_->setIcon(icon(found->iconName));
        detailButton_->setChecked(true);
        detailButton_->setToolTip(QString(found->text) + " · Click for more tools");
        toolHint_->setText(found->hint);
    }
}

void MainWindow::advancedToolMenu(QMenu* menu) {
    for (const auto& info : advancedTools) {
        if (info.tool == Tool::Warp) menu->addSeparator();
        const auto run = [this, tool = info.tool] { canvas_->setTool(tool); };
        auto* button = menu->addAction(icon(info.iconName), QString(info.text) + "\t" + info.key);
        connect(button, &QAction::triggered, this, run);
        auto* key = new QAction(info.text, canvas_);
        key->setShortcut(QKeySequence(info.key));
        key->setShortcutContext(Qt::WidgetShortcut);
        canvas_->addAction(key);
        connect(key, &QAction::triggered, this, run);
    }
}

void MainWindow::arrangeMenu(QMenu* menu) {
    const auto& scene = editor_.document().scene;
    const auto count = editor_.selection().size();
    const auto* single = count == 1 ? scene.find(*editor_.selection().begin()) : nullptr;
    const auto command = [&](const QString& name, const std::function<void()>& callback, bool enabled = true) {
        auto* action = menu->addAction(name, this, callback);
        action->setEnabled(enabled);
    };
    command("Group\tCtrl+G", [this] { editor_.groupSelection(); }, count >= 2);
    command("Ungroup\tCtrl+Shift+G", [this] { editor_.ungroupSelection(); },
            count > 1 || (single && (single->source.shape == Shape::Group || single->source.shape == Shape::Boolean)));
    command("Convert to Path\tCtrl+Shift+C", [this] { editor_.convertToPath(); },
            count > 1 || (single && single->source.shape != Shape::Path && !isTextured(single->source.shape)
            && single->source.shape != Shape::Group && single->source.typography.emojiQuads.empty()));
    auto* booleans = menu->addMenu("Live Boolean");
    const QStringList names{"Union", "Difference", "Intersection", "XOR", "Divide"};
    for (int i = 0; i < names.size(); ++i)
        booleans->addAction(names[i], this, [this, i] { editor_.groupSelection(true, BooleanOp(i)); });
    booleans->setEnabled(count >= 2);
    if (single && single->source.shape == Shape::Boolean && single->booleanOp == BooleanOp::Divide)
        command("Extract Divide Regions", [this] { editor_.separateDivide(); });
    auto* clip = menu->addMenu("Clipping Mask");
    clip->addAction("Use front contour", this, [this] { editor_.makeMask(false); })->setEnabled(count >= 2);
    clip->addAction("Use front contour (inverted)", this, [this] { editor_.makeMask(true); })->setEnabled(count >= 2);
    clip->addAction("Release mask", this, [this] { editor_.clearMasks(); })->setEnabled(count > 0);
    command("Set text baseline from selected path", [this] { attachBaseline(); }, count == 2);
    menu->addSeparator();
    for (const bool toCanvas : {false, true}) {
        auto* align = menu->addMenu(toCanvas ? "Align to Canvas" : "Align Selection");
        const QStringList labels{"Left", "Horizontal center", "Right", "Top", "Vertical center", "Bottom"};
        for (int i = 0; i < labels.size(); ++i)
            align->addAction(labels[i], this, [=, this] { editor_.align(i / 3, i % 3, toCanvas); });
        align->setEnabled(count >= (toCanvas ? 1 : 2));
    }
    auto* distribute = menu->addMenu("Distribute Centers");
    distribute->addAction("Horizontally", this, [this] { editor_.align(0, 1, false, true); });
    distribute->addAction("Vertically", this, [this] { editor_.align(1, 1, false, true); });
    distribute->setEnabled(count >= 3);
    command(canvas_->isolated().isNull() ? "Isolate Layer" : "Exit Isolation", [this] {
        if (!canvas_->isolated().isNull()) canvas_->isolate({});
        else if (editor_.selection().size() == 1) canvas_->isolate(*editor_.selection().begin());
    }, single || !canvas_->isolated().isNull());
}

void MainWindow::canvasMenu(QPoint p) {
    QMenu menu(canvas_);
    const auto tool = canvas_->tool();
    auto& details = canvas_->details();
    if (tool == Tool::Node) {
        auto* nodes = menu.addMenu("Node Type");
        nodes->addAction("Corner", this, [&] { details.nodeMode(NodeMode::Corner); canvas_->update(); });
        nodes->addAction("Smooth", this, [&] { details.nodeMode(NodeMode::Smooth); canvas_->update(); });
        nodes->addAction("Symmetric", this, [&] { details.nodeMode(NodeMode::Symmetric); canvas_->update(); });
        auto* segments = menu.addMenu("Outgoing Segment");
        segments->addAction("Straight", this, [&] { details.segment(Segment::Line); });
        segments->addAction("Quadratic Bézier", this, [&] { details.segment(Segment::Quadratic); });
        segments->addAction("Cubic Bézier", this, [&] { details.segment(Segment::Cubic); });
        menu.addAction("Toggle Closed Contour", this, [&] { details.toggleClosed(); });
        menu.addAction("Delete Selected Nodes", this, [this] { canvas_->deleteSelection(); });
        menu.addSeparator();
    } else if (tool == Tool::Warp) {
        auto* grid = menu.addMenu("Warp Mesh Density");
        for (const int density : {2,3,4,5,6,8,10,12,16})
            grid->addAction(QString("%1 × %1").arg(density), this, [&, density] { details.createWarp(density); canvas_->update(); });
        menu.addAction("Reset Selected Points", this, [&] { details.resetWarp(false); });
        menu.addAction("Reset Entire Mesh", this, [&] { details.resetWarp(true); });
        menu.addAction("Remove Mesh", this, [&, this] {
            editor_.changeObject(details.selectedId(), "Remove warp mesh", [](Object& next) { next.warp = {}; });
        });
        menu.addSeparator();
    } else if (tool == Tool::Freehand) {
        menu.addAction("Freehand Options…", this, &MainWindow::freehandSettings);
        menu.addSeparator();
    } else if (tool == Tool::Letter) {
        menu.addAction("Reset Selected Character", this, [this] { canvas_->deleteSelection(); });
        menu.addSeparator();
    }
    menu.addAction("Copy Layers\tCtrl+C", this, &MainWindow::copyObjects)->setEnabled(!editor_.selection().isEmpty());
    menu.addAction("Paste Layers\tCtrl+V", this, &MainWindow::pasteObjects)
        ->setEnabled(QApplication::clipboard()->mimeData()->hasFormat(objectMime));
    auto* properties = menu.addMenu("Transfer Properties");
    properties->addAction("Copy Appearance", this, [this] { editor_.copyStyle(); });
    properties->addAction("Paste Appearance", this, [this] { editor_.pasteStyle(); });
    properties->addAction("Copy Modifier Stack", this, [this] { editor_.copyModifiers(); });
    properties->addAction("Paste Modifier Stack", this, [this] { editor_.pasteModifiers(); });
    auto* guides = menu.addMenu("Guides");
    const auto at = canvas_->camera().world(p);
    guides->addAction("Add Vertical Guide", this, [this, at] {
        editor_.change("Add vertical guide", [=](EditorState& s) { s.document.guidesX.push_back(at.x()); });
    });
    guides->addAction("Add Horizontal Guide", this, [this, at] {
        editor_.change("Add horizontal guide", [=](EditorState& s) { s.document.guidesY.push_back(at.y()); });
    });
    guides->addAction("Remove Nearest Guide", this, [this, at] {
        const auto& d = editor_.document();
        double distance = 10 / canvas_->camera().zoom;
        int index = -1;
        bool vertical = true;
        for (const bool axis : {true,false}) {
            const auto& list = axis ? d.guidesX : d.guidesY;
            const double value = axis ? at.x() : at.y();
            for (size_t i = 0; i < list.size(); ++i) {
                if (std::abs(list[i] - value) < distance) {
                    distance = std::abs(list[i] - value);
                    index = int(i);
                    vertical = axis;
                }
            }
        }
        if (index >= 0) editor_.change("Remove guide", [=](EditorState& s) {
            auto& list = vertical ? s.document.guidesX : s.document.guidesY;
            list.erase(list.begin() + index);
        });
    });
    menu.addSeparator();
    arrangeMenu(&menu);
    menu.exec(canvas_->mapToGlobal(p));
}

void MainWindow::attachBaseline() {
    const auto& scene = editor_.document().scene;
    if (editor_.selection().size() != 2) return;
    const Object* text = nullptr;
    const Object* path = nullptr;
    for (auto id : editor_.selection()) {
        const auto* object = scene.find(id);
        if (!object) return;
        if (object->source.shape == Shape::Text) text = object;
        else path = object;
    }
    if (!text || !path || isTextured(path->source.shape) || path->source.shape == Shape::Group) return;
    GeometryCache cache;
    auto guide = path->source.shape == Shape::Boolean ? cache.get(scene, *path)->fillPath : sourcePath(path->source);
    if (guide.isEmpty()) return;
    const auto map = scene.worldMatrix(*path) * scene.worldMatrix(*text).inverted();
    const auto outline = Outline::fromPath(map.map(guide));
    const auto oldId = text->id;
    editor_.changeObject(oldId, "Set text baseline", [&](Object& o) {
        o.source.typography.baseline = outline;
        updateGlyphs(o.source);
    });
    editor_.select({oldId});
}

void MainWindow::freehandSettings() {
    QDialog dialog(this);
    dialog.setWindowTitle("Freehand Options");
    QFormLayout form(&dialog);
    QDoubleSpinBox smooth, simplify;
    smooth.setRange(0, 100);
    smooth.setSuffix("%");
    smooth.setValue(freehandSmooth_ * 100);
    simplify.setRange(.1, 15);
    simplify.setSuffix(" px");
    simplify.setValue(freehandSimplify_);
    form.addRow("Smoothing", &smooth);
    form.addRow("Screen tolerance", &simplify);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form.addRow(&buttons);
    if (dialog.exec() == QDialog::Accepted) {
        freehandSmooth_ = smooth.value() / 100;
        freehandSimplify_ = simplify.value();
        canvas_->details().setFreehand(freehandSmooth_, freehandSimplify_);
    }
}

void MainWindow::copyObjects() {
    auto bytes = editor_.copySelection();
    if (bytes.isEmpty()) return;
    auto* data = new QMimeData;
    data->setData(objectMime, bytes);
    QApplication::clipboard()->setMimeData(data);
}

void MainWindow::pasteObjects() { editor_.pasteObjects(QApplication::clipboard()->mimeData()->data(objectMime)); }

QColor MainWindow::chooseColor(QColor initial, const QString& title) {
    for (int i = 0; i < recentColors_.size(); ++i) QColorDialog::setCustomColor(i, recentColors_[i]);
    const auto color = QColorDialog::getColor(initial, this, title, QColorDialog::ShowAlphaChannel | QColorDialog::DontUseNativeDialog);
    if (color.isValid()) {
        recentColors_.removeAll(color);
        recentColors_.prepend(color);
        if (recentColors_.size() > 16) recentColors_.removeLast();
    }
    return color;
}

void MainWindow::dropImages(const QStringList& paths, QPointF position) {
    std::vector<Object> imported;
    const auto documentSize = editor_.document().size;
    for (const auto& path : paths) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        auto image = reader.read();
        if (image.isNull()) continue;
        auto object = makeObject(Shape::Image, position + QPointF(16, 16) * imported.size());
        object.name = QFileInfo(path).completeBaseName();
        object.source.size = image.size();
        object.source.image = std::move(image);
        const auto scale = std::min({1., .75 * documentSize.width() / object.source.size.width(),
            .75 * documentSize.height() / object.source.size.height()});
        object.transform.scale = {scale, scale};
        imported.push_back(std::move(object));
    }
    if (imported.empty()) return;
    editor_.change("Drop images", [&](EditorState& state) {
        state.selection.clear();
        for (auto& object : imported) {
            state.selection.insert(object.id);
            state.document.scene.objects.push_back(std::move(object));
        }
    });
    canvas_->setTool(Tool::Select);
}

void MainWindow::replaceImage(ObjectId id) {
    const auto path = QFileDialog::getOpenFileName(this, "Replace Image", {}, "Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tif *.tiff)");
    if (path.isEmpty()) return;
    QImageReader reader(path);
    reader.setAutoTransform(true);
    auto image = reader.read();
    if (image.isNull()) {
        QMessageBox::critical(this, "Replace Image", reader.errorString());
        return;
    }
    editor_.changeObject(id, "Replace image", [&](Object& o) { o.source.image = std::move(image); });
}
}
