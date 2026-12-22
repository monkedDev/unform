#include "MainWindow.hpp"
#include "Theme.hpp"
#include <QCheckBox>
#include <QColorDialog>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMenu>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

namespace unform {
namespace {
QLabel* textLabel(const QString& text, const char* role, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setObjectName(role);
    return label;
}

QToolButton* iconButton(const QString& glyph, const QString& tip, QWidget* parent) {
    auto* b = new QToolButton(parent);
    b->setIcon(icon(glyph));
    b->setIconSize({15, 15});
    b->setFixedSize(24, 23);
    b->setToolTip(tip);
    return b;
}

void addRow(QFormLayout* form, const QString& label, QWidget* field) {
    form->addRow(textLabel(label, "fieldLabel", form->parentWidget()), field);
}

QFormLayout* formLayout(QWidget* widget) {
    auto* form = new QFormLayout(widget);
    form->setContentsMargins(12, 9, 12, 10);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(5);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    return form;
}

QDoubleSpinBox* numberBox(QWidget* parent, double low, double high, int decimals, double step, const QString& suffix) {
    auto* input = new QDoubleSpinBox(parent);
    input->setDecimals(decimals);
    input->setRange(low, high);
    input->setSingleStep(step);
    input->setSuffix(suffix);
    input->setKeyboardTracking(false);
    input->setMinimumWidth(55);
    return input;
}

QFrame* section(QWidget* parent, const QString& title, QBoxLayout* column, QToolButton* action = nullptr) {
    auto* header = new QFrame(parent);
    header->setObjectName("section");
    auto* row = new QHBoxLayout(header);
    row->setContentsMargins(12, 4, 9, 4);
    auto* name = textLabel(title, "sectionName", header);
    row->addWidget(name, 1);
    if (action) row->addWidget(action);
    header->setMinimumHeight(33);
    column->addWidget(header);
    return header;
}

QToolButton* fold(QWidget* parent, const QString& title, QBoxLayout* layout, QWidget* body, bool opened) {
    auto* header = new QFrame(parent);
    header->setObjectName("section");
    auto* row = new QHBoxLayout(header);
    row->setContentsMargins(8, 2, 8, 2);
    auto* toggle = new QToolButton(header);
    toggle->setText(title);
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggle->setArrowType(opened ? Qt::DownArrow : Qt::RightArrow);
    toggle->setCheckable(true);
    toggle->setChecked(opened);
    row->addWidget(toggle);
    row->addStretch();
    layout->addWidget(header);
    layout->addWidget(body);
    body->setVisible(opened);
    QObject::connect(toggle, &QToolButton::toggled, body, [=](bool visible) {
        body->setVisible(visible);
        toggle->setArrowType(visible ? Qt::DownArrow : Qt::RightArrow);
    });
    return toggle;
}

QWidget* pairWidget(QWidget* owner, QWidget* x, QWidget* y) {
    auto* pair = new QWidget(owner);
    auto* layout = new QHBoxLayout(pair);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);
    layout->addWidget(x);
    layout->addWidget(y);
    return pair;
}
}

void MainWindow::updateInspector() {
    const auto& selection = editor_.selection();
    const Object* object = selection.size() == 1 ? editor_.document().scene.find(*selection.begin()) : nullptr;
    QString key = QString::number(selection.size());
    if (object) {
        key += object->id.toString() + QString::number(int(object->source.shape))
            + QString::number(int(object->gradient.kind)) + ":" + QString::number(object->gradient.stops.size());
        for (const auto& modifier : object->modifiers) key += QChar(u'A' + int(modifier.kind));
    }
    if (key != inspectorKey_) {
        inspectorKey_ = key;
        if (object) populateInspector(*object);
        else {
            refresh_.clear();
            auto* panel = new QFrame;
            panel->setObjectName("panel");
            auto* column = new QVBoxLayout(panel);
            column->setContentsMargins(0, 0, 0, 0);
            column->setSpacing(0);
            section(panel, "Properties", column);
            auto* hint = textLabel(selection.isEmpty() ? "Select an object to edit its properties."
                : QString("%1 objects selected").arg(selection.size()), "hint", panel);
            hint->setContentsMargins(12, 13, 12, 13);
            hint->setWordWrap(true);
            column->addWidget(hint);
            column->addStretch();
            setInspectorPanel(panel);
        }
    }
    if (object) for (const auto& update : refresh_) update(*object);
}

void MainWindow::setInspectorPanel(QWidget* panel) {
    // Keep the scroll area's widget in place while Qt moves focus off the old controls.
    if (auto* previous = inspectorPanel_) {
        // A retiring editor can emit an edit signal on focus loss.
        for (auto* control : previous->findChildren<QWidget*>()) control->blockSignals(true);
        inspectorLayout_->removeWidget(previous);
        previous->setParent(nullptr);
        previous->deleteLater();
    }
    inspectorPanel_ = panel;
    inspectorLayout_->addWidget(panel);
    panel->show();
    inspectorLayout_->activate();
}

void MainWindow::colorField(QFormLayout* form, const QString& label, QColor Object::* member, ObjectId id) {
    auto* b = new QToolButton(form->parentWidget());
    b->setObjectName("fieldButton");
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setIconSize({15, 15});
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    addRow(form, label, b);
    refresh_.push_back([=](const Object& o) {
        const auto color = o.*member;
        const auto code = color.name(color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb).toUpper();
        if (b->text() == code) return;
        QPixmap swatch(15, 15);
        swatch.fill(QColor("#46424f"));
        QPainter paint(&swatch);
        paint.fillRect(0, 0, 7, 7, QColor("#72707b"));
        paint.fillRect(7, 7, 8, 8, QColor("#72707b"));
        paint.fillRect(0, 0, 15, 15, color);
        paint.end();
        b->setText(code);
        b->setIcon(QIcon(swatch));
    });
    connect(b, &QToolButton::clicked, this, [=, this] {
        const auto* object = editor_.document().scene.find(id);
        if (!object) return;
        const auto initial = object->*member;
        const auto value = chooseColor(initial, label);
        if (value.isValid() && value != initial)
            editor_.changeObject(id, "Change " + label.toLower(), [=](Object& o) { o.*member = value; });
    });
    b->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(b, &QWidget::customContextMenuRequested, this, [=, this](QPoint p) {
        QMenu menu(b);
        menu.addAction("Sample from Canvas", this, [=, this] {
            canvas_->pickColor([=, this](QColor sampled) {
                editor_.changeObject(id, "Sample color", [=](Object& o) { o.*member = sampled; });
                recentColors_.removeAll(sampled);
                recentColors_.prepend(sampled);
                if (recentColors_.size() > 16) recentColors_.removeLast();
            });
        });
        if (!recentColors_.empty()) {
            auto* colors = menu.addMenu("Recent Colors");
            for (const auto& value : recentColors_) {
                QPixmap swatch(14, 14);
                swatch.fill(value);
                colors->addAction(QIcon(swatch), value.name(QColor::HexArgb).toUpper(), this, [=, this] {
                    editor_.changeObject(id, "Apply recent color", [=](Object& o) { o.*member = value; });
                });
            }
        }
        menu.exec(b->mapToGlobal(p));
    });
}

void MainWindow::editModifier(ObjectId id, size_t index, const QString& field, const std::function<void(Modifier&)>& edit) {
    const auto* object = editor_.document().scene.find(id);
    if (!object || object->locked || index >= object->modifiers.size()) return;
    editor_.changeObject(id, "Edit " + modifierName(object->modifiers[index].kind),
        [&](Object& o) { edit(o.modifiers[index]); }, QString("modifier%1-%2").arg(index).arg(field));
}

void MainWindow::reorderModifier(ObjectId id, size_t index, int direction) {
    const auto other = qsizetype(index) + direction;
    const auto* object = editor_.document().scene.find(id);
    if (!object || other < 0 || other >= qsizetype(object->modifiers.size())) return;
    editor_.changeObject(id, "Reorder modifiers", [=](Object& o) { std::swap(o.modifiers[index], o.modifiers[size_t(other)]); });
}

void MainWindow::populateInspector(const Object& object) {
    refresh_.clear();
    const auto id = object.id;
    const bool isText = object.source.shape == Shape::Text;
    const bool resetScroll = isText && inspectorPanel_ && inspectorPanel_->property("layerId").toUuid() != id;
    const int scroll = resetScroll ? 0 : inspector_->verticalScrollBar()->value();
    auto* panel = new QFrame;
    panel->setObjectName("panel");
    panel->setProperty("layerId", id);
    auto* column = new QVBoxLayout(panel);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto* header = section(panel, "Properties", column);
    header->layout()->addWidget(textLabel(shapeName(object.source.shape), "crumb", header));
    auto* content = new QWidget(panel);
    column->addWidget(content);
    auto* form = formLayout(content);
    refresh_.push_back([this, content](const Object& o) { content->setEnabled(!editor_.document().scene.isLocked(o)); });

    auto* name = new QLineEdit(content);
    name->setObjectName("objectName");
    addRow(form, "Name", name);
    refresh_.push_back([name](const Object& o) { if (name->text() != o.name) name->setText(o.name); });
    connect(name, &QLineEdit::editingFinished, this, [=, this] {
        if (const auto* o = editor_.document().scene.find(id); o && name->text() != o->name) {
            const auto value = name->text().isEmpty() ? shapeName(o->source.shape) : name->text();
            editor_.changeObject(id, "Rename object", [=](Object& next) { next.name = value; });
        }
    });

    using Read = std::function<double(const Object&)>;
    using Write = std::function<void(Object&, double)>;
    const auto property = [&](const QString& name, Read read, Write write, double low, double high, int decimals,
                              double step, const QString& suffix = QString()) {
        auto* spin = numberBox(content, low, high, decimals, step, suffix);
        spin->setObjectName(name);
        refresh_.push_back([spin, read](const Object& o) {
            const QSignalBlocker block(spin);
            spin->setValue(read(o));
        });
        connect(spin, &QDoubleSpinBox::valueChanged, this, [=, this](double value) {
            editor_.changeObject(id, "Edit " + name, [=](Object& o) { write(o, value); }, name);
        });
        return spin;
    };
    const auto vector = [&](const QString& label, QPointF Transform::* member, double range, double step, int decimals) {
        const auto component = [&](bool x) {
            return property(label + (x ? " X" : " Y"),
                [=](const Object& o) { const auto p = o.transform.*member; return x ? p.x() : p.y(); },
                [=](Object& o, double v) {
                    if (member == &Transform::scale && std::abs(v) < .001) v = std::copysign(.001, v);
                    auto& p = o.transform.*member;
                    (x ? p.rx() : p.ry()) = v;
                }, -range, range, decimals, step);
        };
        auto* x = component(true);
        auto* y = component(false);
        x->setToolTip(label + " X");
        y->setToolTip(label + " Y");
        addRow(form, label, pairWidget(content, x, y));
    };
    const auto transforms = [&] {
        vector("Position", &Transform::position, 1e8, 1, 1);
        vector("Scale", &Transform::scale, 1e4, .05, 3);
        addRow(form, "Rotation", property("rotation", [](const Object& o) { return o.transform.rotation; },
            [](Object& o, double v) { o.transform.rotation = v; }, -3600, 3600, 1, 1, "°"));
        vector("Pivot", &Transform::pivot, 1e8, 1, 1);
    };
    const auto opacity = [&] {
        addRow(form, "Opacity", property("opacity", [](const Object& o) { return o.opacity * 100; },
            [](Object& o, double v) { o.opacity = v / 100; }, 0, 100, 1, 1, "%"));
    };
    if (!isText) transforms();

    if (!isText && object.source.shape != Shape::Path) {
        auto* w = property("width", [](const Object& o) { return o.source.size.width(); },
            [](Object& o, double v) { o.source.size.setWidth(v); }, .1, 1e7, 1, 1);
        auto* h = property("height", [](const Object& o) { return o.source.size.height(); },
            [](Object& o, double v) { o.source.size.setHeight(v); }, .1, 1e7, 1, 1);
        addRow(form, "Size", pairWidget(content, w, h));
    }
    if (object.source.shape == Shape::Star || object.source.shape == Shape::Polygon)
        addRow(form, object.source.shape == Shape::Star ? "Points" : "Sides",
            property("vertices", [](const Object& o) { return o.source.sides; },
                [](Object& o, double v) { o.source.sides = int(v); }, 3, 128, 0, 1));
    if (object.source.shape == Shape::Star)
        addRow(form, "Inner radius", property("inner radius", [](const Object& o) { return o.source.inner * 100; },
            [](Object& o, double v) { o.source.inner = v / 100; }, 2, 100, 1, 1, "%"));
    if (object.source.shape == Shape::Spiral)
        addRow(form, "Turns", property("turns", [](const Object& o) { return o.source.turns; },
            [](Object& o, double v) { o.source.turns = v; }, .1, 60, 2, .25));
    const auto combo = [&](QFormLayout* form, const QString& caption, const QStringList& entries,
                           std::function<int(const Object&)> read, std::function<void(Object&, int)> write) {
        auto* field = new QComboBox(form->parentWidget());
        field->addItems(entries);
        addRow(form, caption, field);
        refresh_.push_back([=](const Object& o) { const QSignalBlocker block(field); field->setCurrentIndex(read(o)); });
        connect(field, &QComboBox::activated, this, [=, this](int index) {
            editor_.changeObject(id, "Change " + caption.toLower(), [&](Object& o) { write(o, index); });
        });
        return field;
    };
    const auto action = [&](QFormLayout* form, const QString& text, const std::function<void()>& run) {
        auto* button = new QToolButton(form->parentWidget());
        button->setText(text);
        button->setObjectName("fieldButton");
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(button, &QToolButton::clicked, this, run);
        return button;
    };
    if (object.source.shape == Shape::Boolean) {
        combo(form, "Operation", {"Union", "Difference", "Intersection", "XOR", "Divide"},
              [](const Object& o) { return int(o.booleanOp); }, [](Object& o, int type) { o.booleanOp = BooleanOp(type); });
    }
    auto* textOptions = isText ? new QWidget(panel) : nullptr;
    auto* type = isText ? formLayout(textOptions) : nullptr;
    if (isText) {
        auto* text = new QPlainTextEdit(content);
        text->setObjectName("textContent");
        text->setAccessibleName("Text");
        text->setPlaceholderText("Type text…");
        text->setFixedHeight(3 * text->fontMetrics().lineSpacing() + 13);
        text->setTabChangesFocus(true);
        auto* fonts = new QFontComboBox(content);
        fonts->setObjectName("fontFamily");
        fonts->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        fonts->setMinimumContentsLength(10);
        auto* style = new QComboBox(textOptions);
        style->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        style->setMinimumContentsLength(10);
        auto* size = property("font size", [](const Object& o) { return o.source.font.pixelSize(); },
            [](Object& o, double v) { o.source.font.setPixelSize(int(v)); updateGlyphs(o.source); }, 1, 4096, 0, 1, " px");
        auto* weight = property("font weight", [](const Object& o) { return o.source.font.weight(); },
            [](Object& o, double v) { o.source.font.setStyleName({}); o.source.font.setWeight(QFont::Weight(int(v))); updateGlyphs(o.source); }, 100, 900, 0, 100);
        auto* insert = iconButton("emoji", "Insert Apple emoji (Ctrl+Shift+M)", content);
        insert->setObjectName("insertTextEmoji");
        insert->setAccessibleName("Insert Apple emoji");
        connect(insert, &QToolButton::clicked, this, &MainWindow::showTextEmoji);
        auto* entry = new QWidget(content);
        auto* entryRow = new QHBoxLayout(entry);
        entryRow->setContentsMargins(0, 0, 0, 0);
        entryRow->setSpacing(5);
        entryRow->addWidget(text, 1);
        entryRow->addWidget(insert, 0, Qt::AlignTop);
        form->addRow(entry);
        addRow(form, "Font", fonts);
        auto* metrics = new QWidget(content);
        auto* sizing = new QHBoxLayout(metrics);
        sizing->setContentsMargins(0, 0, 0, 0);
        sizing->setSpacing(6);
        sizing->addWidget(size, 1);
        sizing->addWidget(textLabel("Weight", "fieldLabel", metrics));
        sizing->addWidget(weight, 1);
        addRow(form, "Size", metrics);
        addRow(type, "Face", style);
        addRow(type, "Tracking", property("tracking", [](const Object& o) { return o.source.typography.tracking; },
            [](Object& o, double v) { o.source.typography.tracking = v; updateGlyphs(o.source); }, -4096, 4096, 1, 1, " px"));
        addRow(type, "Line spacing", property("leading", [](const Object& o) { return o.source.typography.leading; },
            [](Object& o, double v) { o.source.typography.leading = v; updateGlyphs(o.source); }, -20, 20, 2, .1, "×"));
        combo(type, "Alignment", {"Start", "Center", "End"},
            [](const Object& o) { return o.source.typography.alignment; },
            [](Object& o, int v) { o.source.typography.alignment = v; updateGlyphs(o.source); });
        combo(type, "Direction", {"Horizontal", "Vertical"},
            [](const Object& o) { return int(o.source.typography.vertical); },
            [](Object& o, int v) { o.source.typography.vertical = v; updateGlyphs(o.source); });
        type->addRow(action(type, "Edit Characters", [this] { canvas_->setTool(Tool::Letter); }));
        auto* detach = action(type, "Clear Text Baseline", [=, this] {
            editor_.changeObject(id, "Clear text baseline", [](Object& o) { o.source.typography.baseline = {}; updateGlyphs(o.source); });
        });
        type->addRow(detach);
        size->setToolTip("Font size");
        weight->setToolTip("Font weight");
        refresh_.push_back([=](const Object& o) {
            const QSignalBlocker blockText(text);
            const QSignalBlocker blockFont(fonts);
            const QSignalBlocker blockStyle(style);
            if (text->toPlainText() != o.source.text) text->setPlainText(o.source.text);
            if (fonts->currentFont().family() != o.source.font.family()) fonts->setCurrentFont(o.source.font);
            if (style->property("family").toString() != o.source.font.family()) {
                style->setProperty("family", o.source.font.family());
                style->clear();
                style->addItems(QFontDatabase::styles(o.source.font.family()));
            }
            const auto face = o.source.font.styleName().isEmpty() ? QFontDatabase::styleString(o.source.font) : o.source.font.styleName();
            style->setCurrentText(face);
            detach->setVisible(!o.source.typography.baseline.contours.empty());
        });
        connect(text, &QPlainTextEdit::textChanged, this, [=, this] {
            editor_.changeObject(id, "Edit text", [=](Object& o) {
                const auto next = text->toPlainText();
                const auto& old = o.source.text;
                qsizetype prefix = 0, suffix = 0;
                while (prefix < old.size() && prefix < next.size() && old[prefix] == next[prefix]) ++prefix;
                while (suffix < old.size() - prefix && suffix < next.size() - prefix
                    && old[old.size() - 1 - suffix] == next[next.size() - 1 - suffix]) ++suffix;
                QMap<int, LetterEdit> moved;
                for (auto it = o.source.typography.letters.begin(); it != o.source.typography.letters.end(); ++it) {
                    if (it.key() < prefix) moved.insert(it.key(), it.value());
                    else if (it.key() >= old.size() - suffix) moved.insert(it.key() + int(next.size() - old.size()), it.value());
                }
                o.source.typography.letters = std::move(moved);
                o.source.text = next;
                updateGlyphs(o.source);
            }, "text");
        });
        connect(fonts, &QFontComboBox::currentFontChanged, this, [=, this](const QFont& font) {
            editor_.changeObject(id, "Change font", [=](Object& o) {
                o.source.font.setFamily(font.family());
                o.source.font.setStyleName({});
                updateGlyphs(o.source);
            });
        });
        connect(style, &QComboBox::textActivated, this, [=, this](const QString& name) {
            editor_.changeObject(id, "Change font face", [=](Object& o) {
                auto face = QFontDatabase::font(o.source.font.family(), name, 12);
                face.setPixelSize(o.source.font.pixelSize());
                o.source.font = face;
                updateGlyphs(o.source);
            });
        });
    }
    if (!isText) opacity();
    if (object.source.shape == Shape::Path) {
        combo(form, "Fill rule", {"Nonzero", "Even–odd"},
            [](const Object& o) { return int(o.source.outline.fillRule == Qt::OddEvenFill); },
            [](Object& o, int v) { o.source.outline.fillRule = v ? Qt::OddEvenFill : Qt::WindingFill; });
        form->addRow(action(form, "Edit Nodes", [this] { canvas_->setTool(Tool::Node); }));
    }
    if (object.source.shape == Shape::Image) {
        auto* image = new QWidget(panel);
        auto* fields = formLayout(image);
        fold(panel, "Image", column, image, true);
        refresh_.push_back([this, image](const Object& o) { image->setEnabled(!editor_.document().scene.isLocked(o)); });
        combo(fields, "Filtering", {"Linear", "Nearest"}, [](const Object& o) { return int(o.source.nearest); },
            [](Object& o, int v) { o.source.nearest = v; });
        const auto crop = [&](int component, const QString& label) {
            addRow(fields, label, property(label, [=](const Object& o) {
                const auto r = o.source.crop;
                return (component == 0 ? r.x() : component == 1 ? r.y() : component == 2 ? r.width() : r.height()) * 100;
            }, [=](Object& o, double value) {
                auto& r = o.source.crop;
                const auto old = r;
                const auto v = value / 100;
                if (component == 0) r.moveLeft(std::min(v, 1 - r.width()));
                if (component == 1) r.moveTop(std::min(v, 1 - r.height()));
                if (component == 2) r.setWidth(std::clamp(v, .001, 1 - r.left()));
                if (component == 3) r.setHeight(std::clamp(v, .001, 1 - r.top()));
                const auto center = r.center() - old.center();
                const auto size = o.source.size;
                o.source.size = {std::max(.1, size.width() * r.width() / old.width()),
                                 std::max(.1, size.height() * r.height() / old.height())};
                const auto shift = QPointF(center.x() * size.width() / old.width() * o.transform.scale.x(),
                    center.y() * size.height() / old.height() * o.transform.scale.y());
                o.transform.position += rotate(shift, radians(o.transform.rotation));
            }, component < 2 ? 0 : .1, 100, 1, 1, "%"));
        };
        crop(2, "Crop width"); crop(3, "Crop height"); crop(0, "Crop left"); crop(1, "Crop top");
        fields->addRow(pairWidget(image, action(fields, "Flip H", [=, this] {
            editor_.changeObject(id, "Flip image horizontally", [](Object& o) { o.transform.scale.rx() *= -1; });
        }), action(fields, "Flip V", [=, this] {
            editor_.changeObject(id, "Flip image vertically", [](Object& o) { o.transform.scale.ry() *= -1; });
        })));
        fields->addRow(action(fields, "Replace Image…", [=, this] { replaceImage(id); }));
    }
    if (object.source.shape == Shape::Emoji) {
        auto* emoji = new QWidget(panel);
        auto* fields = formLayout(emoji);
        fold(panel, "Emoji", column, emoji, true);
        auto* pack = textLabel({}, "hint", emoji);
        auto* sequence = textLabel({}, "hint", emoji);
        sequence->setTextInteractionFlags(Qt::TextSelectableByMouse);
        sequence->setWordWrap(true);
        const auto edit = action(fields, "Convert to Text", [=, this] { convertEmojiToText(id); });
        edit->setObjectName("convertLegacyEmoji");
        addRow(fields, "Collection", pack);
        addRow(fields, "Unicode", sequence);
        fields->addRow(edit);
        auto* local = textLabel({}, "hint", emoji);
        local->setWordWrap(true);
        fields->addRow(local);
        refresh_.push_back([=, this](const Object& o) {
            const auto& graphic = o.source.emoji;
            pack->setText(emojiStyleName(graphic.style));
            sequence->setText(graphic.sequence.toUpper());
            edit->setEnabled(!editor_.document().scene.isLocked(o));
            const auto path = emojiBlobPath(emojiUserRoot(), graphic.style, graphic.digest);
            local->setVisible(!graphic.embedded);
            if (!graphic.embedded) local->setText(QFileInfo::exists(path)
                ? "This project references a local resource." : "The original artwork for this layer is missing.");
        });
    }
    if (object.source.shape != Shape::Group) {
        auto* appearance = isText ? content : new QWidget(panel);
        auto* paint = isText ? form : formLayout(appearance);
        auto* fillOptions = isText ? type : paint;
        if (!isText) {
            fold(panel, "Appearance", column, appearance, true);
            refresh_.push_back([this, appearance](const Object& o) { appearance->setEnabled(!editor_.document().scene.isLocked(o)); });
        }
        if (isTextured(object.source.shape)) colorField(paint, "Tint", &Object::fill, id);
        else if (object.source.shape != Shape::Spiral) {
            combo(fillOptions, isText ? "Fill type" : "Fill", {"Solid", "Linear gradient", "Radial gradient"},
                [](const Object& o) { return int(o.gradient.kind); }, [](Object& o, int v) {
                    if (o.gradient.kind == FillKind::Solid && v != 0) o.gradient.stops.front().color = o.fill;
                    o.gradient.kind = FillKind(v);
                });
            if (object.gradient.kind == FillKind::Solid) colorField(paint, isText ? "Fill" : "Color", &Object::fill, id);
            else {
                auto* editGradient = action(paint, "Edit Gradient on Canvas", [this] { canvas_->setTool(Tool::Gradient); });
                if (isText) addRow(paint, "Fill", editGradient);
                else paint->addRow(editGradient);
                for (size_t i = 0; i < object.gradient.stops.size(); ++i) {
                    auto* percentage = property(QString("Stop %1").arg(i + 1), [=](const Object& o) { return o.gradient.stops[i].offset * 100; },
                        [=](Object& o, double v) { auto& stops = o.gradient.stops;
                            stops[i].offset = std::clamp(v / 100, i == 0 ? 0. : stops[i-1].offset,
                                i + 1 < stops.size() ? stops[i+1].offset : 1.); }, 0, 100, 1, 1, "%");
                    auto* swatch = action(fillOptions, "Color", [=, this] {
                        const auto* o = editor_.document().scene.find(id);
                        if (!o || i >= o->gradient.stops.size()) return;
                        const auto chosen = chooseColor(o->gradient.stops[i].color, "Gradient Stop");
                        if (chosen.isValid()) editor_.changeObject(id, "Change gradient color",
                            [=](Object& next) { next.gradient.stops[i].color = chosen; });
                    });
                    refresh_.push_back([=](const Object& o) {
                        QPixmap pixmap(15, 15);
                        pixmap.fill(o.gradient.stops[i].color);
                        swatch->setIcon(QIcon(pixmap));
                    });
                    auto* row = pairWidget(fillOptions->parentWidget(), percentage, swatch);
                    if (object.gradient.stops.size() > 2) {
                        auto* remove = iconButton("delete", "Remove gradient stop", row);
                        row->layout()->addWidget(remove);
                        connect(remove, &QToolButton::clicked, this, [=, this] {
                            editor_.changeObject(id, "Remove gradient stop", [=](Object& o) { o.gradient.stops.erase(o.gradient.stops.begin() + i); });
                        });
                    }
                    addRow(fillOptions, QString("Stop %1").arg(i + 1), row);
                }
                if (object.gradient.stops.size() < 32)
                    fillOptions->addRow(action(fillOptions, "Add Color Stop", [=, this] {
                        editor_.changeObject(id, "Add gradient stop", [](Object& o) {
                            auto& stops = o.gradient.stops;
                            size_t index = 0;
                            for (size_t i = 1; i + 1 < stops.size(); ++i)
                                if (stops[i+1].offset - stops[i].offset > stops[index+1].offset - stops[index].offset) index = i;
                            stops.insert(stops.begin() + index + 1, {(stops[index].offset + stops[index+1].offset) / 2, stops[index].color});
                        });
                    }));
            }
        }
        colorField(paint, "Stroke", &Object::stroke, id);
        addRow(paint, "Stroke width", property("stroke width", [](const Object& o) { return o.strokeWidth; },
            [](Object& o, double v) { o.strokeWidth = v; }, 0, 2000, 1, 1, " px"));
        auto* fields = type;
        if (!isText) {
            auto* stroke = new QWidget(panel);
            fields = formLayout(stroke);
            fold(panel, "Stroke Options", column, stroke, false);
            refresh_.push_back([this, stroke](const Object& o) { stroke->setEnabled(!editor_.document().scene.isLocked(o)); });
        }
        combo(fields, isText ? "Stroke pattern" : "Pattern", {"Solid", "Dash", "Dot", "Dash-dot", "Dash-dot-dot"},
            [](const Object& o) { return int(o.strokeStyle.dash) - 1; }, [](Object& o, int v) { o.strokeStyle.dash = Qt::PenStyle(v + 1); });
        combo(fields, "Cap", {"Flat", "Square", "Round"},
            [](const Object& o) { return int(o.strokeStyle.cap) / 16; }, [](Object& o, int v) { o.strokeStyle.cap = Qt::PenCapStyle(v * 16); });
        combo(fields, "Join", {"Miter", "Bevel", "Round"},
            [](const Object& o) { return int(o.strokeStyle.join) / 64; }, [](Object& o, int v) { o.strokeStyle.join = Qt::PenJoinStyle(v * 64); });
        combo(fields, "Placement", {"Centered", "Inside", "Outside"},
            [](const Object& o) { return int(o.strokeStyle.placement); }, [](Object& o, int v) { o.strokeStyle.placement = StrokePlacement(v); });
    }

    if (isText) {
        opacity();
        transforms();
        auto* toggle = fold(panel, "Text Options", column, textOptions, textOptionsExpanded_);
        toggle->setObjectName("textOptionsToggle");
        connect(toggle, &QToolButton::toggled, this, [this](bool expanded) { textOptionsExpanded_ = expanded; });
        refresh_.push_back([this, textOptions](const Object& o) {
            textOptions->setEnabled(!editor_.document().scene.isLocked(o));
        });
    }

    auto* add = iconButton("plus", "Add modifier", panel);
    add->setObjectName("addModifier");
    add->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(add);
    for (int type = 0; type <= int(ModifierKind::Zigzag); ++type) {
        const auto kind = ModifierKind(type);
        menu->addAction(modifierName(kind), this, [=, this] {
            editor_.changeObject(id, "Add " + modifierName(kind), [=](Object& o) { o.modifiers.push_back(defaultModifier(kind)); });
        });
    }
    add->setMenu(menu);
    section(panel, "Modifiers", column, add);
    refresh_.push_back([this, add](const Object& o) { add->setEnabled(!editor_.document().scene.isLocked(o)); });
    if (object.modifiers.empty()) {
        auto* empty = textLabel("No modifiers", "hint", panel);
        empty->setContentsMargins(12, 9, 12, 9);
        column->addWidget(empty);
    }

    auto* stack = new QWidget(panel);
    auto* cards = new QVBoxLayout(stack);
    cards->setContentsMargins(9, 8, 9, 8);
    cards->setSpacing(7);
    refresh_.push_back([this, stack](const Object& o) { stack->setEnabled(!editor_.document().scene.isLocked(o)); });
    for (size_t i = 0; i < object.modifiers.size(); ++i) {
        const auto kind = object.modifiers[i].kind;
        auto* card = new QFrame(stack);
        card->setObjectName("modifier");
        auto* cardColumn = new QVBoxLayout(card);
        cardColumn->setContentsMargins(0, 0, 0, 0);
        cardColumn->setSpacing(0);
        auto* title = new QFrame(card);
        title->setObjectName("modifierHeader");
        auto* row = new QHBoxLayout(title);
        row->setContentsMargins(6, 2, 4, 2);
        row->setSpacing(1);
        auto* enabled = new QCheckBox(modifierName(kind), title);
        enabled->setToolTip("Enable modifier");
        row->addWidget(enabled, 1);
        auto* up = iconButton("up", "Move modifier up", title);
        auto* down = iconButton("down", "Move modifier down", title);
        auto* more = new QToolButton(title);
        more->setText("⋯");
        more->setToolTip("Modifier commands");
        more->setFixedSize(25, 23);
        more->setPopupMode(QToolButton::InstantPopup);
        auto* options = new QMenu(more);
        more->setMenu(options);
        up->setEnabled(i > 0);
        down->setEnabled(i + 1 < object.modifiers.size());
        row->addWidget(up);
        row->addWidget(down);
        row->addWidget(more);
        connect(up, &QToolButton::clicked, this, [=, this] { reorderModifier(id, i, -1); });
        connect(down, &QToolButton::clicked, this, [=, this] { reorderModifier(id, i, 1); });
        options->addAction("Duplicate", this, [=, this] {
            editor_.changeObject(id, "Duplicate modifier", [=](Object& o) {
                const auto m = o.modifiers[i];
                o.modifiers.insert(o.modifiers.begin() + i + 1, m);
            });
        });
        options->addAction("Reset", this, [=, this] {
            editor_.changeObject(id, "Reset modifier", [=](Object& o) {
                const bool enabled = o.modifiers[i].enabled;
                o.modifiers[i] = defaultModifier(kind);
                o.modifiers[i].enabled = enabled;
            });
        });
        options->addAction("Remove", this, [=, this] {
            editor_.changeObject(id, "Remove modifier", [=](Object& o) { o.modifiers.erase(o.modifiers.begin() + i); });
        });
        connect(enabled, &QCheckBox::toggled, this, [=, this](bool on) {
            editModifier(id, i, "enabled", [=](Modifier& m) { m.enabled = on; });
        });
        cardColumn->addWidget(title);
        auto* params = new QWidget(card);
        cardColumn->addWidget(params);
        auto* collapse = new QToolButton(title);
        collapse->setCheckable(true);
        collapse->setChecked(true);
        collapse->setArrowType(Qt::DownArrow);
        collapse->setFixedSize(21, 23);
        collapse->setToolTip("Show or hide parameters");
        row->insertWidget(0, collapse);
        connect(collapse, &QToolButton::toggled, params, [=](bool visible) {
            params->setVisible(visible);
            collapse->setArrowType(visible ? Qt::DownArrow : Qt::RightArrow);
        });
        auto* fields = formLayout(params);
        fields->setContentsMargins(8, 6, 8, 7);
        refresh_.push_back([=](const Object& o) {
            const QSignalBlocker block(enabled);
            enabled->setChecked(o.modifiers[i].enabled);
            params->setEnabled(o.modifiers[i].enabled);
        });
        const auto parameter = [&](const QString& name, std::function<double(const Modifier&)> read,
                                   std::function<void(Modifier&, double)> write, double low, double high,
                                   int decimals = 1, const QString& suffix = QString(), bool slider = false) {
            auto* spin = numberBox(params, low, high, decimals, decimals == 2 ? .1 : 1, suffix);
            spin->setObjectName(modifierName(kind) + " " + name);
            QSlider* track = nullptr;
            auto snapshot = std::make_shared<std::optional<EditorState>>();
            if (slider) {
                track = new QSlider(Qt::Horizontal, params);
                track->setRange(kind == ModifierKind::Noise ? 0 : -360, 360);
                track->setToolTip("Adjust " + name.toLower());
                addRow(fields, name, pairWidget(params, track, spin));
                connect(track, &QSlider::sliderPressed, this, [=, this] {
                    *snapshot = editor_.state();
                    canvas_->setDraft({id});
                });
                connect(track, &QSlider::sliderReleased, this, [=, this] {
                    canvas_->setDraft({});
                    if (!*snapshot) return;
                    const auto* old = (**snapshot).document.scene.find(id);
                    const auto* now = editor_.document().scene.find(id);
                    if (old && now && old->modifiers != now->modifiers)
                        editor_.finishPreview("Edit " + modifierName(kind), std::move(**snapshot));
                    snapshot->reset();
                });
                connect(track, &QSlider::valueChanged, spin, [spin](int v) { spin->setValue(v); });
            } else addRow(fields, name, spin);
            refresh_.push_back([=](const Object& o) {
                const QSignalBlocker block(spin);
                spin->setValue(read(o.modifiers[i]));
                if (track) {
                    const QSignalBlocker guard(track);
                    track->setValue(qRound(read(o.modifiers[i])));
                }
            });
            connect(spin, &QDoubleSpinBox::valueChanged, this, [=, this](double value) {
                if (*snapshot) {
                    auto next = editor_.state();
                    if (auto* object = next.document.scene.find(id); object && i < object->modifiers.size()) {
                        write(object->modifiers[i], value);
                        editor_.preview(std::move(next));
                    }
                } else editModifier(id, i, name, [=](Modifier& m) { write(m, value); });
            });
        };
        const auto scalar = [&](const QString& name, double Modifier::* member, double min, double max,
                                int decimals = 1, const QString& suffix = QString(), bool slider = false) {
            parameter(name, [=](const Modifier& m) { return m.*member; },
                [=](Modifier& m, double value) { m.*member = value; }, min, max, decimals, suffix, slider);
        };
        const bool angle = kind == ModifierKind::Twist || kind == ModifierKind::Bend || kind == ModifierKind::Skew;
        const bool ratio = kind == ModifierKind::Taper || kind == ModifierKind::Bulge || kind == ModifierKind::Pinch || kind == ModifierKind::Polar;
        if (kind != ModifierKind::Perspective && kind != ModifierKind::Mirror)
            scalar(kind == ModifierKind::Skew ? "Horizontal" : angle ? "Angle" :
                   (kind == ModifierKind::Wave || kind == ModifierKind::Zigzag) ? "Amplitude" : "Strength", &Modifier::amount,
                kind == ModifierKind::Noise ? 0 : -10000, 10000, 1, angle ? "°" : ratio ? "%" : " px", true);
        if (kind == ModifierKind::Skew) scalar("Vertical", &Modifier::secondary, -85, 85, 1, "°");
        if (kind == ModifierKind::Twist || kind == ModifierKind::Taper || kind == ModifierKind::Bulge
            || kind == ModifierKind::Pinch || kind == ModifierKind::Polar || kind == ModifierKind::Mirror || kind == ModifierKind::Zigzag) {
            parameter("Center X", [](const Modifier& m) { return m.center.x(); },
                [](Modifier& m, double v) { m.center.setX(v); }, -1e5, 1e5);
            parameter("Center Y", [](const Modifier& m) { return m.center.y(); },
                [](Modifier& m, double v) { m.center.setY(v); }, -1e5, 1e5);
        }
        if (kind == ModifierKind::Wave || kind == ModifierKind::Noise || kind == ModifierKind::Zigzag)
            scalar("Frequency", &Modifier::frequency, 0, 64, 2);
        if (kind == ModifierKind::Wave || kind == ModifierKind::Bend || kind == ModifierKind::Taper
            || kind == ModifierKind::Polar || kind == ModifierKind::Mirror || kind == ModifierKind::Zigzag)
            scalar("Direction", &Modifier::direction, -3600, 3600, 1, "°");
        if (kind == ModifierKind::Wave || kind == ModifierKind::Zigzag) scalar("Phase", &Modifier::phase, -3600, 3600, 1, "°");
        if (kind == ModifierKind::Noise)
            parameter("Seed", [](const Modifier& m) { return m.seed; },
                [](Modifier& m, double v) { m.seed = int(v); }, -1e9, 1e9, 0);
        if (kind == ModifierKind::Bulge || kind == ModifierKind::Pinch)
            scalar("Radius", &Modifier::radius, .01, 100, 2, "×");
        if (kind == ModifierKind::Perspective) {
            for (int corner = 0; corner < 4; ++corner) {
                const QStringList names{"Top left", "Top right", "Bottom right", "Bottom left"};
                for (const bool x : {true, false})
                    parameter(names[corner] + (x ? " X" : " Y"),
                        [=](const Modifier& m) { return x ? m.corners[corner].x() : m.corners[corner].y(); },
                        [=](Modifier& m, double v) { (x ? m.corners[corner].rx() : m.corners[corner].ry()) = v; }, -8, 8, 2);
            }
            fields->addRow(action(fields, "Edit Perspective Corners", [this] { canvas_->setTool(Tool::Warp); }));
        }
        if (kind == ModifierKind::Polar || kind == ModifierKind::Mirror || kind == ModifierKind::Zigzag) {
            const auto label = kind == ModifierKind::Polar ? "Polar to Cartesian" : kind == ModifierKind::Mirror ? "Keep original" : "Smooth wave";
            auto* option = new QCheckBox(label, params);
            fields->addRow(option);
            refresh_.push_back([=](const Object& o) { const QSignalBlocker block(option); option->setChecked(o.modifiers[i].option); });
            connect(option, &QCheckBox::toggled, this, [=, this](bool on) { editModifier(id, i, label, [=](Modifier& m) { m.option = on; }); });
        }
        cards->addWidget(card);
    }
    column->addWidget(stack);
    column->addStretch();
    setInspectorPanel(panel);
    inspector_->verticalScrollBar()->setValue(scroll);
}
}
