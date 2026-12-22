#include "UI/MainWindow.hpp"
#include "UI/EmojiPalette.hpp"
#include "UI/Theme.hpp"
#include "Serialization/Project.hpp"
#include <QAbstractItemView>
#include <QSurfaceFormat>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QLineEdit>
#include <QListView>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest>

using namespace unform;

class EditorTests : public QObject {
    Q_OBJECT
private slots:
    void textInspectorShowsCommonControlsFirst() {
        MainWindow window(false);
        window.resize(980, 710);
        auto& editor = window.editor();
        editor.insert(makeObject(Shape::Text, {540, 540}));
        const auto id = *editor.selection().begin();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        auto* scroll = window.findChild<QScrollArea*>();
        QVERIFY(scroll && scroll->widget());
        auto* panel = scroll->widget();
        auto* text = panel->findChild<QPlainTextEdit*>("textContent");
        auto* font = panel->findChild<QFontComboBox*>("fontFamily");
        auto* size = panel->findChild<QDoubleSpinBox*>("font size");
        auto* stroke = panel->findChild<QDoubleSpinBox*>("stroke width");
        auto* options = panel->findChild<QToolButton*>("textOptionsToggle");
        auto* tracking = panel->findChild<QDoubleSpinBox*>("tracking");
        QVERIFY(text && font && size && stroke && options && tracking);
        const auto rectInViewport = [&](const QWidget* field) {
            return QRect(field->mapTo(scroll->viewport(), QPoint()), field->size());
        };
        QVERIFY(scroll->viewport()->rect().contains(rectInViewport(text)));
        QVERIFY(scroll->viewport()->rect().contains(rectInViewport(font)));
        QVERIFY(scroll->viewport()->rect().contains(rectInViewport(size)));
        QVERIFY(rectInViewport(font).top() > rectInViewport(text).bottom());
        QVERIFY(rectInViewport(stroke).bottom() < rectInViewport(options).top());
        QVERIFY(!options->isChecked());
        QVERIFY(!tracking->isVisible());

        QTest::keyClick(text, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClicks(text, "Phase");
        QCOMPARE(editor.document().scene.find(id)->source.text, QString("Phase"));
        size->setValue(76);
        QCOMPARE(editor.document().scene.find(id)->source.font.pixelSize(), 76);
        options->click();
        QVERIFY(tracking->isVisible());
        tracking->setValue(8.5);
        QCOMPARE(editor.document().scene.find(id)->source.typography.tracking, 8.5);
        editor.history().undo();
        QCOMPARE(tracking->value(), 0.0);
        QCOMPARE(text->toPlainText(), QString("Phase"));
        QVERIFY(options->isChecked());

        scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
        editor.insert(makeObject(Shape::Text, {640, 640}));
        QCOMPARE(scroll->verticalScrollBar()->value(), 0);
        editor.history().setClean();
    }

    void gradientInspectorWorkflow() {
        MainWindow window(false);
        window.resize(1170, 760);
        auto& editor = window.editor();
        editor.insert(makeObject(Shape::Rectangle, {540, 540}));
        const auto id = *editor.selection().begin();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));

        auto* scroll = window.findChild<QScrollArea*>();
        QVERIFY(scroll && scroll->widget());
        const auto fillType = [&] {
            for (auto* field : scroll->widget()->findChildren<QComboBox*>())
                if (field->findText("Linear gradient") >= 0) return field;
            return static_cast<QComboBox*>(nullptr);
        };
        const auto gradient = [&]() -> const Gradient& { return editor.document().scene.find(id)->gradient; };
        for (const auto kind : {FillKind::Linear, FillKind::Radial, FillKind::Solid, FillKind::Linear}) {
            auto* fill = fillType();
            QVERIFY(fill);
            scroll->ensureWidgetVisible(fill);
            fill->setFocus();
            QCOMPARE(QApplication::focusWidget(), fill);
            QTest::keyClick(fill, kind == FillKind::Solid ? Qt::Key_Home : Qt::Key_Down);
            QCOMPARE(gradient().kind, kind);
        }

        auto* fill = fillType();
        QVERIFY(fill);
        scroll->ensureWidgetVisible(fill);
        QTest::mouseClick(fill, Qt::LeftButton);
        auto* choices = fill->view();
        QTRY_VERIFY(choices->isVisible());
        QTest::keyClick(choices, Qt::Key_End);
        QTest::keyClick(choices, Qt::Key_Return);
        QCOMPARE(gradient().kind, FillKind::Radial);

        const auto button = [&](const QString& label) -> QToolButton* {
            for (auto* field : scroll->widget()->findChildren<QToolButton*>())
                if (field->text() == label || field->toolTip() == label) return field;
            return nullptr;
        };
        auto* add = button("Add Color Stop");
        QVERIFY(add);
        scroll->ensureWidgetVisible(add);
        QTest::mouseClick(add, Qt::LeftButton);
        QCOMPARE(gradient().stops.size(), size_t(3));

        auto* remove = button("Remove gradient stop");
        QVERIFY(remove);
        scroll->ensureWidgetVisible(remove);
        QTest::mouseClick(remove, Qt::LeftButton);
        QCOMPARE(gradient().stops.size(), size_t(2));
        editor.history().undo();
        QCOMPARE(gradient().stops.size(), size_t(3));
        editor.history().redo();
        QCOMPARE(gradient().stops.size(), size_t(2));
    }

    void nativeWorkflow() {
        MainWindow window(false);
        window.resize(1170, 760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto& canvas = window.canvas();
        auto& editor = window.editor();
        QTRY_VERIFY_WITH_TIMEOUT(!canvas.device().isEmpty(), 7000);
        qInfo().noquote() << canvas.device() << "· DPR" << canvas.devicePixelRatioF();
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto imagePoint = [&canvas](QPointF p) { return canvas.camera().screen(p).toPoint(); };
        for (int i = 0; i < 6; ++i) {
            auto* tool = window.findChild<QToolButton*>("tool" + QString::number(i + 2));
            QVERIFY(tool);
            QTest::mouseClick(tool, Qt::LeftButton);
            const QPoint position = imagePoint({180. + (i % 3) * 295, 270. + (i / 3) * 400});
            QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, position);
            QCOMPARE(editor.document().scene.objects.size(), size_t(i + 1));
            QCOMPARE(int(editor.document().scene.objects.back().source.shape), i);
        }
        QImage imported(23, 29, QImage::Format_ARGB32);
        imported.fill(QColor("#dd573f"));
        const auto rasterPath = directory.filePath("import.png");
        QVERIFY(imported.save(rasterPath));
        QVERIFY(window.importImage(rasterPath));
        const auto raster = *editor.selection().begin();
        editor.changeObject(raster, "Position image", [](Object& object) { object.transform.position = {800, 900}; });
        QCOMPARE(editor.document().scene.objects.size(), 7u);

        const auto rectId = editor.document().scene.objects[0].id;
        editor.select({});
        const auto initial = editor.document().scene.find(rectId)->transform;
        const auto start = imagePoint(initial.position);
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(&canvas, start + QPoint(33, 17));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, start + QPoint(33, 17));
        QVERIFY(editor.selection().contains(rectId));
        QVERIFY(editor.document().scene.find(rectId)->transform.position.x() > initial.position.x() + 10);
        editor.history().undo();
        QVERIFY(editor.document().scene.find(rectId)->transform == initial);
        editor.history().redo();
        QVERIFY(editor.document().scene.find(rectId)->transform.position != initial.position);

        const auto newTransform = editor.document().scene.find(rectId)->transform;
        const auto handle = imagePoint(newTransform.matrix().map(QPointF(120, 80)));
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, handle);
        QTest::mouseMove(&canvas, handle + QPoint(19, 13));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, handle + QPoint(19, 13));
        QVERIFY(editor.document().scene.find(rectId)->transform.scale.x() > 1.1);
        const auto changed = editor.document().scene.find(rectId)->transform;
        const auto top = imagePoint(changed.matrix().map(QPointF(0, -80)));
        const QPoint knob = top - QPoint(0, 24);
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, knob);
        QTest::mouseMove(&canvas, knob + QPoint(33, 7));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, knob + QPoint(33, 7));
        QVERIFY(std::abs(editor.document().scene.find(rectId)->transform.rotation) > 10);
        editor.select({});
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, imagePoint({20, 45}));
        QTest::mouseMove(&canvas, imagePoint({1030, 490}));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, imagePoint({1030, 490}));
        QCOMPARE(editor.selection().size(), 3);

        editor.changeObject(rectId, "Stack deformation", [](Object& o) {
            for (const auto kind : {ModifierKind::Twist, ModifierKind::Wave, ModifierKind::Bend, ModifierKind::Noise})
                o.modifiers.push_back(defaultModifier(kind));
            o.strokeWidth = 2;
        });
        editor.changeObject(raster, "Deform image", [](Object& o) {
            o.modifiers.push_back(defaultModifier(ModifierKind::Bend));
        });
        const auto project = directory.filePath("scene.unform");
        QString error;
        const auto image = canvas.exportImage({4096, 4096}, true, error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        QCOMPARE(image.size(), QSize(4096, 4096));
        QCOMPARE(image.pixelColor(0, 0).alpha(), 0);
        const auto rasterColor = image.pixelColor(qRound(800. * 4096 / 1080), qRound(900. * 4096 / 1080));
        QVERIFY(rasterColor.red() > rasterColor.blue() + 80);
        const auto png = directory.filePath("scene.png");
        QVERIFY(image.save(png, "PNG"));
        QCOMPARE(QImage(png).size(), image.size());
        QVERIFY2(saveProject(project, editor.document(), error), qPrintable(error));
        QVERIFY(window.openProject(project));
        QCOMPARE(editor.document().scene.objects.size(), 7u);
        QCOMPARE(editor.document().scene.find(rectId)->modifiers.size(), 4u);
        const auto preview = canvas.grabFramebuffer();
        QVERIFY(!preview.isNull());

        for (int i = 0; i < 100; ++i) {
            editor.insert(makeObject(Shape::Star, {250, 250}));
            if (i % 10 == 0) QCoreApplication::processEvents();
            editor.removeSelected();
        }
        QCoreApplication::processEvents();
        QCOMPARE(editor.document().scene.objects.size(), 7u);
        editor.history().setClean();
    }

    void premultipliedCompositing() {
        MainWindow window(false);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto& canvas = window.canvas();
        QTRY_VERIFY(!canvas.device().isEmpty());
        auto& editor = window.editor();
        auto red = makeObject(Shape::Rectangle, {540, 540});
        red.source.size = {700, 700};
        red.fill = QColor(255, 0, 0, 128);
        auto blue = makeObject(Shape::Rectangle, {550, 540});
        blue.source.size = {220, 220};
        blue.fill = QColor(0, 0, 255);
        blue.opacity = .5;
        editor.insert(red);
        editor.insert(blue);
        QString error;
        const auto rgba = canvas.exportImage({360, 360}, true, error);
        QVERIFY2(!rgba.isNull(), qPrintable(error));
        const auto overlap = rgba.pixelColor(180, 180);
        QVERIFY(qAbs(overlap.alpha() - 192) <= 1);
        QVERIFY(qAbs(overlap.red() - 85) <= 2);
        QVERIFY(qAbs(overlap.blue() - 170) <= 2);
        QCOMPARE(rgba.pixelColor(0, 0).alpha(), 0);
        const auto opaque = canvas.exportImage({360, 360}, false, error);
        QVERIFY2(!opaque.isNull(), qPrintable(error));
        QCOMPARE(opaque.pixelColor(0, 0), editor.document().background);
        QCOMPARE(opaque.pixelColor(180, 180).alpha(), 255);
        editor.select({blue.id});
        editor.changeObject(blue.id, "Add stroke", [](Object& o) {
            o.stroke = Qt::green;
            o.strokeWidth = 36;
        });
        const auto stroke = canvas.exportImage({360, 360}, true, error);
        QVERIFY2(!stroke.isNull(), qPrintable(error));
        const auto onInnerStroke = stroke.pixelColor(147, 180);
        QVERIFY(qAbs(onInnerStroke.alpha() - 192) <= 1);
        QVERIFY(qAbs(onInnerStroke.red() - 85) <= 2);
        QVERIFY(qAbs(onInnerStroke.green() - 170) <= 2);
        QCOMPARE(onInnerStroke.blue(), 0);
        editor.history().setClean();
    }

    void nodesWarpAndCharacterGestures() {
        MainWindow window(false);
        window.resize(1170, 760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto& canvas = window.canvas();
        auto& editor = window.editor();
        QTRY_VERIFY(!canvas.device().isEmpty());
        const auto screen = [&canvas](QPointF p) { return canvas.camera().screen(p).toPoint(); };
        canvas.setTool(Tool::Pen);
        const auto a = screen({210,190}), b = screen({540,190}), c = screen({530,550});
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, a);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, b);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, c);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, a);
        QCOMPARE(editor.document().scene.objects.size(), 1u);
        const auto id = *editor.selection().begin();
        QVERIFY(editor.document().scene.find(id)->source.outline.contours.front().closed);
        canvas.setTool(Tool::Node);
        QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, (a + b) / 2);
        QCOMPARE(editor.document().scene.find(id)->source.outline.contours.front().nodes.size(), 4u);
        const auto before = editor.document().scene.find(id)->source.outline.contours.front().nodes[1].point;
        const int undoIndex = editor.history().index();
        const auto mid = (a + b) / 2;
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, mid);
        QTest::mouseMove(&canvas, mid + QPoint(8,10));
        QTest::mouseMove(&canvas, mid + QPoint(16,26));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, mid + QPoint(16,26));
        QCOMPARE(editor.history().index(), undoIndex + 1);
        QVERIFY(length(editor.document().scene.find(id)->source.outline.contours.front().nodes[1].point - before) > 10);
        editor.history().undo();
        QCOMPARE(editor.document().scene.find(id)->source.outline.contours.front().nodes[1].point, before);
        editor.history().redo();

        canvas.setTool(Tool::Warp);
        canvas.details().createWarp(3);
        const auto* path = editor.document().scene.find(id);
        QVERIFY(path->warp.active());
        const auto center = screen(editor.document().scene.worldMatrix(*path).map(path->warp.point(4)));
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, center);
        QTest::mouseMove(&canvas, center + QPoint(30, 12));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, center + QPoint(30,12));
        QVERIFY(length(editor.document().scene.find(id)->warp.offsets[4]) > 15);
        editor.history().undo();
        QCOMPARE(editor.document().scene.find(id)->warp.offsets[4], QPointF());
        editor.history().redo();

        auto word = makeObject(Shape::Text, {780,380});
        word.source.text = QStringLiteral("Ж A");
        updateGlyphs(word.source);
        editor.insert(word);
        canvas.setTool(Tool::Letter);
        const auto& glyph = word.source.typography.glyphs.front();
        const auto glyphPoint = screen((glyph.placement.matrix() * word.transform.matrix()).map(QPointF()));
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, glyphPoint);
        QTest::mouseMove(&canvas, glyphPoint + QPoint(28, -12));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::ControlModifier, glyphPoint + QPoint(28, -12));
        const auto& letter = editor.document().scene.find(word.id)->source;
        QCOMPARE(letter.text, word.source.text);
        QVERIFY(letter.typography.letters.value(glyph.index).transform.scale.x() > 1.1);
        QVERIFY(letter.glyphs != word.source.glyphs);
        editor.history().setClean();
    }

    void exportNestedMasksAndGradients() {
        MainWindow window(false);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto& canvas = window.canvas();
        QTRY_VERIFY(!canvas.device().isEmpty());
        Document doc;
        doc.size = {360,360};
        auto outer = makeObject(Shape::Group, {20,20});
        auto inner = makeObject(Shape::Group, {0,0});
        inner.parent = outer.id;
        auto gradient = makeObject(Shape::Rectangle, {160,160});
        gradient.source.size = {240,240};
        gradient.parent = inner.id;
        gradient.opacity = .8;
        gradient.strokeWidth = 5;
        gradient.gradient.kind = FillKind::Linear;
        gradient.gradient.stops = {{0, QColor(240,10,10)}, {.5, QColor(90,40,120,190)}, {1, QColor(10,55,245)}};
        auto mask = makeObject(Shape::Ellipse, {160,160});
        mask.source.size = {195,195};
        mask.parent = outer.id;
        inner.mask = mask.id;
        auto cut = makeObject(Shape::Ellipse, {155,155});
        cut.source.size = {42,42};
        cut.parent = outer.id;
        outer.mask = cut.id;
        outer.invertMask = true;
        doc.scene.objects = {gradient, mask, inner, cut, outer};
        auto& editor = window.editor();
        editor.reset(doc);
        QString error;
        const auto image = canvas.exportImage({360,360}, true, error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        QCOMPARE(image.pixelColor(70, 180).alpha(), 0);
        QCOMPARE(image.pixelColor(175, 175).alpha(), 0);
        const auto left = image.pixelColor(110, 180);
        const auto right = image.pixelColor(251, 180);
        QVERIFY(left.alpha() > 140);
        QVERIFY(right.alpha() > 140);
        QVERIFY(left.red() > left.blue());
        QVERIFY(right.blue() > right.red());
        const auto scratch = QTemporaryDir();
        QVERIFY(scratch.isValid());
        const auto path = scratch.filePath("stage2.unform");
        QVERIFY2(saveProject(path, doc, error), qPrintable(error));
        QVERIFY(window.openProject(path));
        const auto reloaded = canvas.exportImage({360,360}, true, error);
        QCOMPARE(reloaded, image);

        editor.changeObject(outer.id, "Warp group", [&](Object& o) {
            o.warp = WarpGrid::make(QRectF(40,40,240,240), 3, 3);
            o.warp.offsets[4] = {35,45};
            o.modifiers.push_back(defaultModifier(ModifierKind::Skew));
        });
        const auto warped = canvas.exportImage({360,360}, true, error);
        QVERIFY2(!warped.isNull(), qPrintable(error));
        QVERIFY(warped != image);
        editor.history().undo();
        QCOMPARE(canvas.exportImage({360,360}, true, error), image);
        editor.history().setClean();
    }

    void emojiEditingAndExport() {
        QSettings().remove("emoji");
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage fixture(48, 48, QImage::Format_ARGB32);
        fixture.fill(QColor(48, 211, 110, 233));
        QVERIFY(fixture.save(directory.filePath("1f600.png")));
        const auto imported = EmojiCatalog::importPng(EmojiStyle::Apple, directory.path(), emojiUserRoot(), true);
        QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
        MainWindow window(false);
        window.resize(1170, 760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto& canvas = window.canvas();
        auto& editor = window.editor();
        QTRY_VERIFY(!canvas.device().isEmpty());
        auto layer = makeObject(Shape::Text, {540,540});
        layer.source.text = "AB";
        updateGlyphs(layer.source);
        editor.insert(layer);
        const auto id = layer.id;
        auto* button = window.findChild<QToolButton*>("insertTextEmoji");
        auto* text = window.findChild<QPlainTextEdit*>("textContent");
        QVERIFY(button && text);
        QVERIFY(!window.findChild<QToolButton*>("toolEmoji"));
        auto caret = text->textCursor();
        caret.setPosition(1);
        text->setTextCursor(caret);
        button->click();
        auto* palette = window.findChild<EmojiPalette*>();
        QVERIFY(palette && palette->isVisible());
        auto* search = palette->findChild<QLineEdit*>("emojiSearch");
        auto* grid = palette->findChild<QListView*>("emojiGrid");
        QVERIFY(search && grid);
        search->setText("1f600");
        QCOMPARE(grid->model()->rowCount(), 1);
        QTRY_VERIFY(grid->visualRect(grid->model()->index(0,0)).isValid());
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier, grid->visualRect(grid->model()->index(0,0)).center());
        QTRY_COMPARE(editor.document().scene.objects.size(), 1u);
        QCOMPARE(editor.document().scene.find(id)->source.shape, Shape::Text);
        const auto inserted = QStringLiteral("A%1B").arg(emojiUnicode(u"1f600"));
        QCOMPARE(editor.document().scene.find(id)->source.text, inserted);
        QCOMPARE(editor.document().scene.find(id)->source.typography.appleArtwork.first().style, EmojiStyle::Apple);
        auto* favorite = palette->findChild<QToolButton*>("emojiFavorite");
        QVERIFY(favorite);
        favorite->click();
        QVERIFY(QSettings().value("emoji/favorites").toStringList().contains("1f600"));
        QVERIFY(QSettings().value("emoji/recent").toStringList().contains("1f600"));
        palette->close();
        editor.history().undo();
        QCOMPARE(editor.document().scene.find(id)->source.text, QString("AB"));
        editor.history().redo();
        QCOMPARE(editor.document().scene.find(id)->source.text, inserted);
        editor.changeObject(id, "Deform text", [](Object& next) {
            next.transform.position = {540,540};
            next.transform.scale = {6.1, .34};
            next.transform.rotation = -13;
            next.opacity = .8;
            next.warp = WarpGrid::make(QRectF(-88,-88,176,176), 3, 3);
            next.warp.offsets[4] = {23, -29};
            next.modifiers.push_back(defaultModifier(ModifierKind::Perspective));
            next.modifiers.push_back(defaultModifier(ModifierKind::Wave));
        });
        editor.duplicateSelected();
        const auto copy = *editor.selection().begin();
        QVERIFY(copy != id);
        editor.changeObject(copy, "Position duplicate", [](Object& next) { next.transform.position.ry() += 240; });
        editor.select({id, copy});
        editor.groupSelection();
        const auto group = *editor.selection().begin();
        auto mask = makeObject(Shape::Ellipse, {540, 640});
        mask.source.size = {540, 530};
        editor.insert(mask);
        editor.select({mask.id, group});
        editor.makeMask(false);

        QString error;
        const auto png = canvas.exportImage({1440,1440}, true, error);
        QVERIFY2(!png.isNull(), qPrintable(error));
        QCOMPARE(png.size(), QSize(1440,1440));
        QCOMPARE(png.pixelColor(10,10).alpha(), 0);
        bool content = false;
        for (int x = 420; x < 1060 && !content; x += 3) {
            for (int y = 540; y < 1310 && !content; y += 3) {
                const auto color = png.pixelColor(x,y);
                content |= color.alpha() > 80 && color.green() > color.red() + 70;
            }
        }
        QVERIFY(content);
        QVERIFY(png.text("Attribution").contains("Apple"));
        const auto output = directory.filePath("emoji.png");
        QVERIFY(png.save(output, "PNG"));
        QVERIFY(QImage(output).text("Attribution").contains("Apple"));
        const auto project = directory.filePath("emoji.unform");
        const auto snapshot = encodeProject(editor.document());
        QVERIFY2(saveProject(project, editor.document(), error), qPrintable(error));
        QVERIFY(window.openProject(project));
        QCOMPARE(encodeProject(editor.document()), snapshot);
        QCOMPARE(editor.document().scene.find(id)->source.text, inserted);
        QCOMPARE(editor.document().scene.find(id)->source.typography.appleArtwork.first().style, EmojiStyle::Apple);
        const auto reopened = canvas.exportImage({1440,1440}, true, error);
        QVERIFY2(!reopened.isNull(), qPrintable(error));
        QCOMPARE(reopened.size(), png.size());
        QCOMPARE(reopened.text("Attribution"), png.text("Attribution"));
        if (reopened != png) {
            const auto before = png.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
            const auto after = reopened.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
            int changedPixels = 0;
            int largestChannelChange = 0;
            for (int y = 0; y < before.height(); ++y) {
                const auto* a = before.constScanLine(y);
                const auto* b = after.constScanLine(y);
                for (int x = 0; x < before.width(); ++x) {
                    int pixelChange = 0;
                    for (int c = 0; c < 4; ++c) pixelChange = std::max(pixelChange, qAbs(int(a[x * 4 + c]) - int(b[x * 4 + c])));
                    changedPixels += pixelChange != 0;
                    largestChannelChange = std::max(largestChannelChange, pixelChange);
                }
            }
            // Separate multisample framebuffers can round coverage at texture edges differently.
            QVERIFY2(changedPixels <= png.width() * png.height() / 1000 && largestChannelChange <= 2,
                qPrintable(QString("Reopened PNG has %1 changed pixels, maximum premultiplied channel change %2")
                    .arg(changedPixels).arg(largestChannelChange)));
            qInfo() << "Reopened PNG changed pixels" << changedPixels << "max premultiplied channel change" << largestChannelChange;
        }
        editor.history().setClean();
    }

    void missingPrivateEmojiIsExplicit() {
        MainWindow window(false);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto& canvas = window.canvas();
        QTRY_VERIFY(!canvas.device().isEmpty());
        auto art = makeObject(Shape::Text, {540,540});
        art.name = "Private emoji fixture";
        art.source.text = emojiUnicode(u"1fae8");
        updateGlyphs(art.source);
        QVERIFY(art.source.glyphs.isEmpty());
        QCOMPARE(art.source.typography.emojiQuads.size(), 1u);
        auto& editor = window.editor();
        editor.insert(art);
        QString error;
        QVERIFY(canvas.exportImage({360,360}, true, error).isNull());
        QVERIFY(error.contains(art.name));
        QVERIFY(!canvas.grabFramebuffer().isNull());
        editor.history().setClean();
    }
};

int main(int argc, char** argv) {
    QCoreApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(4, 5);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setSamples(4);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    app.setOrganizationName("unform-tests");
    app.setApplicationName("unform-editor-tests");
    QStandardPaths::setTestModeEnabled(true);
    applyTheme(app);
    EditorTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "EditorTests.moc"
