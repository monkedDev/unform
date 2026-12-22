#include "MainWindow.hpp"
#include "Theme.hpp"
#include "Serialization/Project.hpp"
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace unform {
namespace {
QLabel* label(const QString& text, const char* role, QWidget* parent) {
    auto* widget = new QLabel(text, parent);
    widget->setObjectName(role);
    return widget;
}

QToolButton* button(const QString& glyph, const QString& title, QWidget* parent, bool caption = false) {
    auto* b = new QToolButton(parent);
    b->setIcon(icon(glyph, glyph == "export" ? QColor("#231a37") : QColor("#c6c3ce")));
    b->setIconSize(QSize(18, 18));
    b->setText(title);
    b->setToolTip(title);
    b->setToolButtonStyle(caption ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
    b->setAutoRaise(true);
    return b;
}

QFrame* line(QWidget* parent, int height = 20) {
    auto* separator = new QFrame(parent);
    separator->setObjectName("line");
    separator->setFixedSize(1, height);
    return separator;
}

QAction* shortcut(QWidget* parent, const QString& title, const QKeySequence& keys, const std::function<void()>& run,
                  Qt::ShortcutContext context = Qt::WindowShortcut) {
    auto* action = new QAction(title, parent);
    action->setShortcut(keys);
    action->setShortcutContext(context);
    parent->addAction(action);
    QObject::connect(action, &QAction::triggered, parent, run);
    return action;
}

QString shapeIcon(Shape shape) {
    static const QStringList names{"rect", "ellipse", "poly", "star", "spiral", "text", "image", "pen", "group", "boolean", "emoji"};
    return names[int(shape)];
}

QSpinBox* dimension(QDialog& dialog, int value, int max = Document::maxDimension) {
    auto* spin = new QSpinBox(&dialog);
    spin->setRange(1, max);
    spin->setValue(value);
    spin->setSuffix(" px");
    return spin;
}

void dialogButtons(QDialog& dialog, QFormLayout* form, const QString& submit) {
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(submit);
    buttons->button(QDialogButtonBox::Ok)->setObjectName("primary");
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
}
}

MainWindow::MainWindow(bool showSample, QWidget* parent) : QMainWindow(parent) {
    setWindowIcon(icon("mark"));
    resize(1450, 920);
    setMinimumSize(870, 580);
    if (showSample) {
        editor_.reset(sampleDocument());
        const auto& objects = editor_.document().scene.objects;
        const auto field = std::ranges::find(objects, QString("Phase field"), &Object::name);
        if (field != objects.end()) editor_.select({field->id});
    }
    makeLayout();
    connect(&editor_, &Editor::changed, this, &MainWindow::updateUi);
    connect(&editor_.history(), &QUndoStack::cleanChanged, this, &MainWindow::updateUi);
    connect(canvas_, &Canvas::viewChanged, this, &MainWindow::updateStatus);
    connect(canvas_, &Canvas::toolChanged, this, &MainWindow::updateTool);
    connect(canvas_, &Canvas::imagesDropped, this, &MainWindow::dropImages);
    updateUi();
    if (showSample && !layers_->selectedItems().isEmpty())
        layers_->scrollToItem(layers_->selectedItems().front(), QAbstractItemView::PositionAtCenter);
    canvas_->setFocus();
}

void MainWindow::makeLayout() {
    auto* root = new QWidget(this);
    auto* layout = new QVBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    setCentralWidget(root);
    buildHeader(layout);
    buildWorkspace(layout);
    buildFooter(layout);
    shortcut(this, "Open", QKeySequence::Open, [this] {
        if (!confirmClose()) return;
        const auto path = QFileDialog::getOpenFileName(this, "Open project", {}, "unform project (*.unform)");
        if (!path.isEmpty()) openProject(path);
    });
    shortcut(this, "Save", QKeySequence::Save, [this] { save(); });
    shortcut(this, "Save as", QKeySequence::SaveAs, [this] { save(true); });
    shortcut(this, "New", QKeySequence::New, [this] { newProject(); });
    shortcut(this, "Export PNG", QKeySequence("Ctrl+Shift+E"), [this] { exportPng(); });
    shortcut(this, "Import image", QKeySequence("Ctrl+I"), [this] { importImage(); });
    shortcut(this, "Insert Apple Emoji", QKeySequence("Ctrl+Shift+M"), [this] { showTextEmoji(); });
    const auto duplicate = [this] { editor_.duplicateSelected(); };
    const auto remove = [this] { editor_.removeSelected(); };
    shortcut(canvas_, "Duplicate", QKeySequence("Ctrl+D"), duplicate, Qt::WidgetShortcut);
    shortcut(layers_, "Duplicate", QKeySequence("Ctrl+D"), duplicate, Qt::WidgetShortcut);
    shortcut(canvas_, "Delete", QKeySequence::Delete, [this] { canvas_->deleteSelection(); }, Qt::WidgetShortcut);
    shortcut(layers_, "Delete", QKeySequence::Delete, remove, Qt::WidgetShortcut);
    shortcut(canvas_, "Fit canvas", QKeySequence("0"), [this] { canvas_->fit(); }, Qt::WidgetShortcut);
    shortcut(this, "Group", QKeySequence("Ctrl+G"), [this] { editor_.groupSelection(); });
    shortcut(this, "Ungroup", QKeySequence("Ctrl+Shift+G"), [this] { editor_.ungroupSelection(); });
    shortcut(this, "Convert to path", QKeySequence("Ctrl+Shift+C"), [this] { editor_.convertToPath(); });
    for (auto* view : {static_cast<QWidget*>(canvas_), static_cast<QWidget*>(layers_)}) {
        shortcut(view, "Copy objects", QKeySequence::Copy, [this] { copyObjects(); }, Qt::WidgetShortcut);
        shortcut(view, "Paste objects", QKeySequence::Paste, [this] { pasteObjects(); }, Qt::WidgetShortcut);
    }
    shortcut(canvas_, "Select all", QKeySequence::SelectAll, [this] {
        QSet<ObjectId> selection;
        for (const auto& object : editor_.document().scene.objects)
            if (object.visible && !object.locked) selection.insert(object.id);
        editor_.select(std::move(selection));
    }, Qt::WidgetShortcut);
}

void MainWindow::buildHeader(QBoxLayout* root) {
    auto* header = new QFrame(this);
    header->setObjectName("header");
    header->setFixedHeight(55);
    auto* layout = new QHBoxLayout(header);
    layout->setSpacing(6);
    layout->setContentsMargins(15, 5, 13, 5);
    auto* logo = new QLabel(header);
    logo->setPixmap(icon("mark").pixmap(QSize(22, 22), devicePixelRatioF()));
    layout->addWidget(logo);
    layout->addWidget(label("unform", "brand", header));
    layout->addSpacing(12);
    layout->addWidget(line(header, 23));
    layout->addSpacing(8);
    filename_ = label({}, "fileName", header);
    layout->addWidget(filename_, 1);
    const auto make = [&](const QString& glyph, const QString& title, const std::function<void()>& run) {
        auto* b = button(glyph, title, header);
        b->setFixedSize(34, 32);
        connect(b, &QToolButton::clicked, this, run);
        layout->addWidget(b);
        return b;
    };
    make("new", "New project (Ctrl+N)", [this] { newProject(); });
    make("open", "Open project (Ctrl+O)", [this] {
        if (!confirmClose()) return;
        const auto path = QFileDialog::getOpenFileName(this, "Open project", {}, "unform project (*.unform)");
        if (!path.isEmpty()) openProject(path);
    });
    auto* saveButton = make("save", "Save project (Ctrl+S)", [this] { save(); });
    saveButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(saveButton, &QWidget::customContextMenuRequested, this, [this, saveButton](QPoint p) {
        QMenu menu;
        auto* saveAs = menu.addAction("Save as…");
        if (menu.exec(saveButton->mapToGlobal(p)) == saveAs) save(true);
    });
    layout->addWidget(line(header));
    undoAction_ = editor_.history().createUndoAction(this);
    undoAction_->setShortcuts(QKeySequence::Undo);
    redoAction_ = editor_.history().createRedoAction(this);
    redoAction_->setShortcuts({QKeySequence("Ctrl+Shift+Z"), QKeySequence("Ctrl+Y")});
    for (const auto& action : {undoAction_, redoAction_}) {
        addAction(action);
        const auto glyph = action == undoAction_ ? "undo" : "redo";
        action->setIcon(icon(glyph));
        auto* b = new QToolButton(header);
        b->setDefaultAction(action);
        b->setIconSize({18, 18});
        b->setFixedSize(32, 32);
        layout->addWidget(b);
    }
    layout->addWidget(line(header));
    make("settings", "Document settings", [this] { documentSettings(false); });
    layout->addSpacing(4);
    export_ = button("export", "Export PNG", header, true);
    export_->setObjectName("primary");
    export_->setFixedHeight(31);
    connect(export_, &QToolButton::clicked, this, &MainWindow::exportPng);
    layout->addWidget(export_);
    root->addWidget(header);
}

void MainWindow::buildWorkspace(QBoxLayout* root) {
    auto* work = new QWidget(this);
    auto* row = new QHBoxLayout(work);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto* rail = new QFrame(work);
    rail->setFixedWidth(54);
    rail->setObjectName("rail");
    auto* railLayout = new QVBoxLayout(rail);
    railLayout->setContentsMargins(8, 8, 8, 8);
    railLayout->setSpacing(4);
    row->addWidget(rail);

    auto* split = new QSplitter(Qt::Horizontal, work);
    split->setChildrenCollapsible(false);
    split->setHandleWidth(3);
    row->addWidget(split, 1);
    auto* center = new QWidget(split);
    auto* centerLayout = new QVBoxLayout(center);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(0);
    auto* viewBar = new QFrame(center);
    viewBar->setObjectName("viewBar");
    viewBar->setFixedHeight(38);
    auto* view = new QHBoxLayout(viewBar);
    view->setContentsMargins(14, 3, 10, 3);
    view->setSpacing(6);
    view->addWidget(label("Canvas", "sectionName", viewBar));
    view->addStretch();
    canvas_ = new Canvas(editor_, center);
    const auto viewButton = [&](const QString& title, bool checkable, const std::function<void(bool)>& run) {
        auto* b = new QToolButton(viewBar);
        b->setText(title);
        b->setCheckable(checkable);
        connect(b, &QToolButton::clicked, this, run);
        view->addWidget(b);
        return b;
    };
    auto* grid = viewButton("Grid", true, [this](bool on) { canvas_->setGrid(on); });
    grid->setToolTip("Show document grid");
    auto* snap = viewButton("Snap", true, [this](bool on) { canvas_->setSnap(on); });
    snap->setToolTip("Snap to document grid");
    viewButton("Smart", true, [this](bool on) { canvas_->setSmartSnap(on); })->setToolTip("Snap to guides, canvas and nearby layers");
    auto* arrange = new QToolButton(viewBar);
    arrange->setText("Arrange");
    arrange->setPopupMode(QToolButton::InstantPopup);
    auto* arrangement = new QMenu(arrange);
    arrange->setMenu(arrangement);
    connect(arrangement, &QMenu::aboutToShow, this, [=, this] { arrangement->clear(); arrangeMenu(arrangement); });
    view->addWidget(arrange);
    canvas_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(canvas_, &QWidget::customContextMenuRequested, this, &MainWindow::canvasMenu);
    view->addWidget(line(viewBar, 17));
    viewButton("−", false, [this](bool) { canvas_->zoomBy(1 / 1.2); })->setToolTip("Zoom out");
    viewButton("+", false, [this](bool) { canvas_->zoomBy(1.2); })->setToolTip("Zoom in");
    viewButton("Fit", false, [this](bool) { canvas_->fit(); })->setToolTip("Fit canvas (0)");
    centerLayout->addWidget(viewBar);
    centerLayout->addWidget(canvas_, 1);
    split->addWidget(center);

    const QStringList captions{"Select", "Pan", "Rectangle", "Ellipse", "Polygon", "Star", "Spiral", "Text"};
    const QStringList icons{"select", "pan", "rect", "ellipse", "poly", "star", "spiral", "text"};
    const QStringList keys{"V", "H", "R", "E", "P", "S", "L", "T"};
    for (int i = 0; i < captions.size(); ++i) {
        if (i == 2 || i == 7) railLayout->addSpacing(7);
        auto* tool = button(icons[i], captions[i] + " (" + keys[i] + ")", rail);
        tool->setObjectName("tool" + QString::number(i));
        tool->setCheckable(true);
        tool->setAutoExclusive(true);
        tool->setFixedSize(37, 35);
        const auto selectTool = [this, i] { canvas_->setTool(Tool(i)); };
        connect(tool, &QToolButton::clicked, this, selectTool);
        shortcut(canvas_, captions[i], QKeySequence(keys[i]), selectTool, Qt::WidgetShortcut);
        railLayout->addWidget(tool);
        tools_.append(tool);
    }
    tools_.front()->setChecked(true);
    auto* import = button("image", "Import image (Ctrl+I)", rail);
    import->setFixedSize(37, 35);
    connect(import, &QToolButton::clicked, this, [this] { importImage(); });
    railLayout->addWidget(import);
    railLayout->addSpacing(8);
    detailButton_ = button("pen", "Path and deformation tools", rail);
    detailButton_->setObjectName("detailTools");
    detailButton_->setCheckable(true);
    detailButton_->setFixedSize(37, 35);
    detailButton_->setPopupMode(QToolButton::InstantPopup);
    auto* details = new QMenu(detailButton_);
    advancedToolMenu(details);
    detailButton_->setMenu(details);
    railLayout->addWidget(detailButton_);
    railLayout->addStretch(1);

    auto* sidebar = new QSplitter(Qt::Vertical, split);
    sidebar->setChildrenCollapsible(false);
    sidebar->setHandleWidth(3);
    sidebar->setMinimumWidth(275);
    inspector_ = new QScrollArea(sidebar);
    inspector_->setWidgetResizable(true);
    inspector_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    inspector_->setMinimumHeight(155);
    auto* inspectorContent = new QWidget;
    inspectorLayout_ = new QVBoxLayout(inspectorContent);
    inspectorLayout_->setContentsMargins(0, 0, 0, 0);
    inspector_->setWidget(inspectorContent);
    sidebar->addWidget(inspector_);
    auto* layerPanel = new QFrame(sidebar);
    layerPanel->setObjectName("panel");
    layerPanel->setMinimumHeight(132);
    auto* layerColumn = new QVBoxLayout(layerPanel);
    layerColumn->setSpacing(0);
    layerColumn->setContentsMargins(0, 0, 0, 0);
    auto* layerHeader = new QFrame(layerPanel);
    layerHeader->setObjectName("section");
    auto* layerBar = new QHBoxLayout(layerHeader);
    layerBar->setContentsMargins(12, 3, 8, 3);
    layerBar->setSpacing(3);
    layerBar->addWidget(label("Layers", "sectionName", layerHeader));
    layersCount_ = label({}, "counter", layerHeader);
    layerBar->addWidget(layersCount_);
    layerBar->addStretch();
    const auto layerButton = [&](const QString& glyph, const QString& title, const std::function<void()>& run) {
        auto* b = button(glyph, title, layerHeader);
        b->setFixedSize(27, 26);
        b->setIconSize({15, 15});
        connect(b, &QToolButton::clicked, this, run);
        layerBar->addWidget(b);
        return b;
    };
    up_ = layerButton("up", "Bring forward", [this] { editor_.moveLayers(1); });
    down_ = layerButton("down", "Send backward", [this] { editor_.moveLayers(-1); });
    duplicate_ = layerButton("copy", "Duplicate selected layers", [this] { editor_.duplicateSelected(); });
    delete_ = layerButton("delete", "Delete selected layers", [this] { editor_.removeSelected(); });
    layerColumn->addWidget(layerHeader);
    layers_ = new QTreeWidget(layerPanel);
    layers_->setObjectName("layers");
    layers_->setRootIsDecorated(true);
    layers_->setIndentation(13);
    layers_->setUniformRowHeights(true);
    layers_->setHeaderHidden(true);
    layers_->setColumnCount(3);
    layers_->setIconSize({16, 16});
    layers_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layers_->header()->setStretchLastSection(false);
    layers_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layers_->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    layers_->header()->setSectionResizeMode(2, QHeaderView::Fixed);
    layers_->setColumnWidth(1, 25);
    layers_->setColumnWidth(2, 25);
    connect(layers_, &QTreeWidget::itemSelectionChanged, this, [this] {
        QSet<ObjectId> selection;
        for (auto* item : layers_->selectedItems()) selection.insert(item->data(0, Qt::UserRole).toUuid());
        editor_.select(std::move(selection));
    });
    connect(layers_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int column) {
        const auto id = item->data(0, Qt::UserRole).toUuid();
        if (column == 1) editor_.changeObject(id, "Toggle layer visibility", [](Object& o) { o.visible = !o.visible; });
        if (column == 2) editor_.changeObject(id, "Toggle layer lock", [](Object& o) { o.locked = !o.locked; });
    });
    layers_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(layers_, &QWidget::customContextMenuRequested, this, [this](QPoint p) {
        QMenu menu(layers_);
        arrangeMenu(&menu);
        menu.exec(layers_->viewport()->mapToGlobal(p));
    });
    layerColumn->addWidget(layers_, 1);
    sidebar->addWidget(layerPanel);
    sidebar->setSizes({535, 260});
    split->addWidget(sidebar);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 0);
    split->setSizes({1040, 334});
    root->addWidget(work, 1);
}

void MainWindow::buildFooter(QBoxLayout* root) {
    auto* footer = new QFrame(this);
    footer->setObjectName("footer");
    footer->setFixedHeight(31);
    auto* bar = new QHBoxLayout(footer);
    bar->setContentsMargins(14, 2, 13, 2);
    bar->setSpacing(10);
    resolution_ = label({}, "statusValue", footer);
    zoom_ = label({}, "statusValue", footer);
    cursor_ = label({}, "statusValue", footer);
    count_ = label({}, "statusValue", footer);
    bar->addWidget(resolution_);
    bar->addWidget(line(footer, 13));
    bar->addWidget(zoom_);
    bar->addWidget(line(footer, 13));
    bar->addWidget(cursor_);
    bar->addStretch();
    toolHint_ = label("Scroll to zoom  ·  Space + drag to pan", "hint", footer);
    bar->addWidget(toolHint_);
    bar->addWidget(line(footer, 13));
    bar->addWidget(count_);
    root->addWidget(footer);
}

void MainWindow::updateStatus() {
    const auto& doc = editor_.document();
    const auto zoom = canvas_->camera().zoom * 100;
    zoom_->setText(QString::number(zoom, 'f', zoom < 10 ? 1 : 0) + "%");
    const auto cursor = canvas_->cursorWorld();
    cursor_->setText(QString("X %1    Y %2").arg(qRound(cursor.x())).arg(qRound(cursor.y())));
    resolution_->setText(QString("%1 × %2 px").arg(doc.size.width()).arg(doc.size.height()));
    count_->setText(QString("%1 objects").arg(doc.scene.objects.size()));
    resolution_->setToolTip(canvas_->device());
}

void MainWindow::updateUi() {
    const auto& doc = editor_.document();
    filename_->setText(doc.name + (editor_.history().isClean() ? "" : "  •"));
    filename_->setToolTip(path_);
    setWindowTitle(doc.name + (editor_.history().isClean() ? "" : "*") + " — unform");
    if (lastDocumentSize_ != doc.size) {
        lastDocumentSize_ = doc.size;
        canvas_->fit();
    }
    updateStatus();
    updateLayers();
    updateInspector();
}

void MainWindow::updateLayers() {
    const auto& scene = editor_.document().scene;
    const auto& objects = scene.objects;
    const QSignalBlocker block(layers_);
    QStringList order;
    for (const auto& object : objects) order.append(object.id.toString() + object.parent.toString());
    if (layerOrder_ != order) {
        QSet<ObjectId> collapsed;
        for (auto it = layerRows_.begin(); it != layerRows_.end(); ++it)
            if (it.value()->childCount() && !it.value()->isExpanded()) collapsed.insert(it.key());
        layerOrder_ = order;
        layers_->clear();
        layerRows_.clear();
        QHash<ObjectId, std::vector<const Object*>> levels;
        for (auto it = objects.rbegin(); it != objects.rend(); ++it) levels[it->parent].push_back(&*it);
        const auto append = [&](auto&& recurse, ObjectId parent, QTreeWidgetItem* row) -> void {
            for (const auto* object : levels.value(parent)) {
                auto* item = row ? new QTreeWidgetItem(row) : new QTreeWidgetItem(layers_);
                item->setData(0, Qt::UserRole, object->id);
                layerRows_.insert(object->id, item);
                recurse(recurse, object->id, item);
                item->setExpanded(!collapsed.contains(object->id));
            }
        };
        append(append, {}, nullptr);
    }
    bool editable = false;
    bool canRaise = false;
    bool canLower = false;
    const auto& selection = editor_.selection();
    for (const auto& object : objects) {
        auto* item = layerRows_.value(object.id);
        if (!item) continue;
        const bool selected = selection.contains(object.id);
        item->setSelected(selected);
        if (selected && !scene.isLocked(object)) {
            editable = true;
            const auto* parent = item->parent();
            const int index = parent ? parent->indexOfChild(item) : layers_->indexOfTopLevelItem(item);
            const int last = parent ? parent->childCount() : layers_->topLevelItemCount();
            const auto at = [&](int row) { return parent ? parent->child(row) : layers_->topLevelItem(row); };
            canRaise |= index > 0 && !selection.contains(at(index - 1)->data(0, Qt::UserRole).toUuid());
            canLower |= index + 1 < last && !selection.contains(at(index + 1)->data(0, Qt::UserRole).toUuid());
        }
        const int flags = int(object.source.shape) * 4 + (object.visible ? 2 : 0) + (object.locked ? 1 : 0);
        if (!item->data(1, Qt::UserRole).isValid() || item->data(1, Qt::UserRole).toInt() != flags) {
            item->setData(1, Qt::UserRole, flags);
            item->setIcon(0, icon(shapeIcon(object.source.shape), object.visible ? QColor("#b3a9c5") : QColor("#726b7a")));
            item->setIcon(1, icon(object.visible ? "show" : "hide", object.visible ? QColor("#aeabb9") : QColor("#726b7a")));
            item->setIcon(2, icon(object.locked ? "lock" : "unlock", object.locked ? QColor("#c3aff1") : QColor("#817a90")));
            item->setToolTip(1, object.visible ? "Hide layer" : "Show layer");
            item->setToolTip(2, object.locked ? "Unlock layer" : "Lock layer");
            item->setForeground(0, QColor(object.visible ? "#ded9e7" : "#8e879b"));
        }
        const QString name = object.mask.isNull() ? object.name : object.name + (object.invertMask ? "  ◐" : "  ◒");
        if (item->text(0) != name) item->setText(0, name);
    }
    layersCount_->setText(QString::number(order.size()));
    duplicate_->setEnabled(editable);
    delete_->setEnabled(editable);
    up_->setEnabled(canRaise);
    down_->setEnabled(canLower);
}

bool MainWindow::confirmClose() {
    if (editor_.history().isClean()) return true;
    const auto choice = QMessageBox::question(this, "Unsaved changes", "Save changes to " + editor_.document().name + "?",
                                               QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (choice == QMessageBox::Save) return save();
    return choice == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (confirmClose()) event->accept();
    else event->ignore();
}

void MainWindow::newProject() {
    if (confirmClose()) documentSettings(true);
}

bool MainWindow::openProject(const QString& path) {
    QString error;
    auto loaded = loadProject(path, error);
    if (!loaded) {
        QMessageBox::critical(this, "Open project", error);
        return false;
    }
    path_ = path;
    editor_.reset(std::move(*loaded));
    canvas_->fit();
    return true;
}

bool MainWindow::save(bool saveAs) {
    auto destination = path_;
    if (saveAs || destination.isEmpty())
        destination = QFileDialog::getSaveFileName(this, "Save project", destination.isEmpty() ? editor_.document().name + ".unform" : destination,
                                                   "unform project (*.unform)");
    if (destination.isEmpty()) return false;
    if (!destination.endsWith(".unform", Qt::CaseInsensitive)) destination += ".unform";
    QString error;
    if (!saveProject(destination, editor_.document(), error)) {
        QMessageBox::critical(this, "Save project", error);
        return false;
    }
    path_ = destination;
    editor_.history().setClean();
    updateUi();
    return true;
}

void MainWindow::documentSettings(bool create) {
    Document values = create ? Document{} : editor_.document();
    QDialog dialog(this);
    dialog.setWindowTitle(create ? "New project" : "Document settings");
    dialog.setMinimumWidth(335);
    auto* form = new QFormLayout(&dialog);
    form->setSpacing(9);
    auto* name = new QLineEdit(values.name, &dialog);
    auto* width = dimension(dialog, values.size.width());
    auto* height = dimension(dialog, values.size.height());
    auto* grid = dimension(dialog, values.grid, 2048);
    auto* transparent = new QCheckBox("Transparent canvas", &dialog);
    transparent->setChecked(values.transparent);
    auto* background = new QPushButton(values.background.name().toUpper(), &dialog);
    background->setObjectName("fieldButton");
    connect(background, &QPushButton::clicked, &dialog, [&] {
        const auto chosen = QColorDialog::getColor(values.background, &dialog, "Canvas color");
        if (!chosen.isValid()) return;
        values.background = chosen;
        background->setText(chosen.name().toUpper());
    });
    form->addRow("Name", name);
    form->addRow("Width", width);
    form->addRow("Height", height);
    form->addRow("Grid spacing", grid);
    form->addRow("Background", background);
    form->addRow(transparent);
    dialogButtons(dialog, form, create ? "Create" : "Apply");
    if (dialog.exec() != QDialog::Accepted) return;
    values.name = name->text().trimmed();
    if (values.name.isEmpty()) values.name = "Untitled";
    values.size = {width->value(), height->value()};
    values.grid = grid->value();
    values.transparent = transparent->isChecked();
    if (create) {
        path_.clear();
        editor_.reset(std::move(values));
        canvas_->fit();
    } else editor_.change("Document settings", [&](EditorState& state) { state.document = std::move(values); });
}

void MainWindow::exportPng() {
    const auto& doc = editor_.document();
    QDialog dialog(this);
    dialog.setWindowTitle("Export PNG");
    dialog.setMinimumWidth(300);
    auto* form = new QFormLayout(&dialog);
    auto* width = dimension(dialog, doc.size.width());
    auto* height = dimension(dialog, doc.size.height());
    auto* transparent = new QCheckBox("Transparent background", &dialog);
    transparent->setChecked(doc.transparent);
    form->addRow("Width", width);
    form->addRow("Height", height);
    form->addRow(transparent);
    dialogButtons(dialog, form, "Export");
    if (dialog.exec() != QDialog::Accepted) return;
    auto path = QFileDialog::getSaveFileName(this, "Export PNG", doc.name + ".png", "PNG image (*.png)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".png", Qt::CaseInsensitive)) path += ".png";
    QString error;
    const auto image = canvas_->exportImage({width->value(), height->value()}, transparent->isChecked(), error);
    if (!image.isNull()) {
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && image.save(&file, "PNG") && file.commit()) return;
        error = file.errorString();
    }
    QMessageBox::critical(this, "Export PNG", error);
}

void MainWindow::importImage() {
    const auto path = QFileDialog::getOpenFileName(this, "Import image", {},
        "Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tif *.tiff);;All files (*)");
    if (!path.isEmpty()) importImage(path);
}

bool MainWindow::importImage(const QString& path) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    auto image = reader.read();
    if (image.isNull()) {
        QMessageBox::critical(this, "Import image", reader.errorString());
        return false;
    }
    const auto size = editor_.document().size;
    auto object = makeObject(Shape::Image, QPointF(size.width() / 2., size.height() / 2.));
    object.name = QFileInfo(path).completeBaseName();
    object.source.image = std::move(image);
    object.source.size = object.source.image.size();
    const double scale = std::min({1., .75 * size.width() / object.source.size.width(), .75 * size.height() / object.source.size.height()});
    object.transform.scale = {scale, scale};
    editor_.insert(std::move(object));
    canvas_->setTool(Tool::Select);
    return true;
}
}
