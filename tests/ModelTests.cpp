#include "Commands/Editor.hpp"
#include "Emoji/Catalog.hpp"
#include "Geometry/Geometry.hpp"
#include "Serialization/Project.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace unform;

class ModelTests : public QObject {
    Q_OBJECT
private slots:
    void cameraMath() {
        Camera camera;
        camera.fit(QSizeF(4096, 3072), QSizeF(1000, 800), 40);
        const QPointF location(181.25, 327.75);
        const QPointF before = camera.world(location);
        camera.zoomAt(location, 2.7);
        QVERIFY(length(camera.world(location) - before) < 1e-8);
        QVERIFY(length(camera.matrix().map(before) - location) < 1e-8);
        QCOMPARE(snap(QPointF(27, -17), 16), QPointF(32, -16));
        QCOMPARE(rotate(QPointF(2, 0), pi / 2).y(), 2.);
    }

    void transformPivot() {
        const Transform t{{100, 200}, {2, .5}, 90, {13, 19}};
        QVERIFY(length(t.matrix().map(t.pivot) - t.position) < 1e-8);
        const QPointF p(-7, 42);
        QVERIFY(length(t.matrix().inverted().map(t.matrix().map(p)) - p) < 1e-8);
    }

    void modifierStack() {
        const QPointF point(100, 0);
        const QSizeF size(200, 190);
        auto twist = defaultModifier(ModifierKind::Twist);
        twist.amount = 90;
        QVERIFY(length(deform(point, twist, size) - QPointF(0, 100)) < 1e-8);
        twist.center = {30, 20};
        QCOMPARE(deform(twist.center, twist, size), twist.center);
        auto wave = defaultModifier(ModifierKind::Wave);
        wave.phase = 90;
        wave.direction = 90;
        QVERIFY(length(deform({}, wave, size) - QPointF(-wave.amount, 0)) < 1e-8);
        const auto bend = defaultModifier(ModifierKind::Bend);
        QCOMPARE(deform({}, bend, size), QPointF());
        auto noise = defaultModifier(ModifierKind::Noise);
        const auto first = deform(point, noise, size);
        QCOMPARE(deform(point, noise, size), first);
        ++noise.seed;
        QVERIFY(length(deform(point, noise, size) - first) > 1e-3);
        QVERIFY(length(evaluateModifiers(point, {twist, wave, bend, noise}, size)
                     - evaluateModifiers(point, {noise, bend, wave, twist}, size)) > 1);
        noise.enabled = false;
        QCOMPARE(evaluateModifiers(point, {noise}, size), point);
    }

    void geometryAndCache() {
        auto object = makeObject(Shape::Rectangle, {});
        GeometryCache cache;
        const auto original = cache.get(object);
        QCOMPARE(original->fill.size(), 6u);
        object.modifiers.push_back(defaultModifier(ModifierKind::Wave));
        const auto wave = cache.get(object);
        QVERIFY(wave->fill.size() > 100u);
        QVERIFY(wave->bounds.height() > original->bounds.height());
        QCOMPARE(object.source.size, QSizeF(240, 160));
        object.transform.position = {30, 50};
        object.opacity = .4;
        QCOMPARE(cache.get(object), wave);
        object.modifiers[0].enabled = false;
        QCOMPARE(cache.get(object)->fill.size(), 6u);

        auto glyph = makeObject(Shape::Text, {});
        glyph.source.text = "O";
        updateGlyphs(glyph.source);
        const auto text = buildGeometry(glyph);
        QVERIFY(text.fill.size() > 20);
        QVERIFY(!text.fillPath.contains(QPointF()));
        for (size_t i = 0; i < text.fill.size(); i += 3) {
            const auto& a = text.fill[i];
            const auto& b = text.fill[i + 1];
            const auto& c = text.fill[i + 2];
            QVERIFY(text.fillPath.contains({(a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3}));
        }

        auto image = makeObject(Shape::Image, {});
        image.modifiers.push_back(defaultModifier(ModifierKind::Noise));
        const auto raster = buildGeometry(image);
        QVERIFY(raster.image.size() > 600);
        QCOMPARE(raster.image.front().u, 0.f);
        QCOMPARE(raster.image.front().v, 0.f);
    }

    void projectRoundTrip() {
        Document doc;
        doc.name = QStringLiteral("Контуры");
        doc.size = {6144, 4096};
        doc.transparent = true;
        doc.grid = 32;
        for (int i = 0; i <= int(Shape::Image); ++i) {
            auto object = makeObject(Shape(i), {50.25 + i, -100 + i * 2.});
            object.transform.scale = {.9, -1.5};
            object.transform.rotation = -26;
            object.transform.pivot = {14, 19};
            object.opacity = .23;
            object.visible = i % 2;
            object.locked = !object.visible;
            object.fill.setAlpha(133);
            object.strokeWidth = 2.25;
            for (const auto kind : {ModifierKind::Twist, ModifierKind::Wave, ModifierKind::Bend, ModifierKind::Noise})
                object.modifiers.push_back(defaultModifier(kind));
            object.modifiers[1].enabled = false;
            object.modifiers[3].seed = -29;
            if (i == int(Shape::Image)) {
                object.source.image = QImage(5, 6, QImage::Format_ARGB32);
                object.source.image.fill(QColor(21, 54, 118, 128));
            }
            if (i == int(Shape::Text)) {
                object.source.text = QStringLiteral("Outline\nФорма");
                updateGlyphs(object.source);
            }
            doc.scene.objects.push_back(std::move(object));
        }
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("roundtrip.unform");
        QString error;
        QVERIFY2(saveProject(path, doc, error), qPrintable(error));
        const auto loaded = loadProject(path, error);
        QVERIFY2(loaded, qPrintable(error));
        QCOMPARE(loaded->name, doc.name);
        QCOMPARE(loaded->size, doc.size);
        QCOMPARE(loaded->transparent, doc.transparent);
        QCOMPARE(loaded->grid, doc.grid);
        QCOMPARE(loaded->scene.objects.size(), doc.scene.objects.size());
        for (size_t i = 0; i < doc.scene.objects.size(); ++i) {
            const auto& a = doc.scene.objects[i];
            const auto& b = loaded->scene.objects[i];
            QCOMPARE(b.id, a.id);
            QCOMPARE(b.name, a.name);
            QVERIFY(b.source.sameGeometry(a.source));
            QVERIFY(b.transform == a.transform);
            QCOMPARE(b.stroke, a.stroke);
            QCOMPARE(b.fill, a.fill);
            QCOMPARE(b.opacity, a.opacity);
            QCOMPARE(b.strokeWidth, a.strokeWidth);
            QCOMPARE(b.visible, a.visible);
            QCOMPARE(b.locked, a.locked);
            QVERIFY(b.modifiers == a.modifiers);
            if (!a.source.image.isNull()) QCOMPARE(b.source.image.pixelColor(1, 1), a.source.image.pixelColor(1, 1));
        }
    }

    void malformedProjects() {
        Document doc;
        doc.scene.objects.push_back(makeObject(Shape::Rectangle, {}));
        auto root = QJsonDocument::fromJson(encodeProject(doc)).object();
        auto objects = root["objects"].toArray();
        objects.append(objects.at(0));
        root["objects"] = objects;
        QString error;
        QVERIFY(!decodeProject(QJsonDocument(root).toJson(), error));
        QVERIFY(error.contains("duplicate"));
        root["version"] = 20;
        QVERIFY(!decodeProject(QJsonDocument(root).toJson(), error));
        QVERIFY(error.contains("version"));
        QVERIFY(!decodeProject("broken", error));
    }

    void commands() {
        Editor editor;
        editor.insert(makeObject(Shape::Rectangle, {100, 100}));
        const auto id = *editor.selection().begin();
        editor.duplicateSelected();
        QCOMPARE(editor.document().scene.objects.size(), 2u);
        QVERIFY(!editor.selection().contains(id));
        editor.moveLayers(-1);
        QCOMPARE(editor.document().scene.objects.back().id, id);
        editor.removeSelected();
        QCOMPARE(editor.document().scene.objects.size(), 1u);
        editor.history().undo();
        QCOMPARE(editor.document().scene.objects.size(), 2u);
        editor.history().redo();
        QCOMPARE(editor.document().scene.objects.size(), 1u);
        editor.changeObject(id, "Lock", [](Object& o) { o.locked = true; });
        editor.select({id});
        editor.removeSelected();
        QCOMPARE(editor.document().scene.objects.size(), 1u);
    }

    void bezierEditing() {
        for (auto type : {Segment::Line, Segment::Quadratic, Segment::Cubic}) {
            const Node first{{1, 2}, {}, {60, -55}, type};
            const Node last{{80, 46}, {-3, 80}, {}};
            Contour contour{{first, last}, false};
            QVERIFY(splitSegment(contour, 0, .37));
            QCOMPARE(contour.nodes.size(), size_t(3));
            for (double t : {.11, .33, .53, .78}) {
                const auto point = t <= .37 ? segmentPoint(contour.nodes[0], contour.nodes[1], t / .37)
                    : segmentPoint(contour.nodes[1], contour.nodes[2], (t - .37) / .63);
                QVERIFY(length(point - segmentPoint(first, last, t)) < 1e-8);
            }
        }
        Node symmetric{{}, {}, {}, Segment::Cubic, NodeMode::Symmetric};
        setHandle(symmetric, false, {14, 7});
        QCOMPARE(symmetric.in, QPointF(-14, -7));
        symmetric.mode = NodeMode::Smooth;
        const auto magnitude = length(symmetric.in);
        setHandle(symmetric, false, {2, 0});
        QVERIFY(std::abs(symmetric.in.x() + magnitude) < 1e-8);
        QCOMPARE(symmetric.in.y(), 0.);
        const auto arc = makeArc({10,10},{110,10},.6);
        QVERIFY(arc.path().boundingRect().height() > 25);
        QVERIFY(length(arc.path().currentPosition() - QPointF(110, 10)) < 1e-2);
        const auto freehand = fitFreehand(QPolygonF{{0,0},{1,1},{5,5},{8,10},{15,15},{30,9},{45,5}}, .65, 1);
        QVERIFY(freehand.contours.front().nodes.size() < 7);
        QVERIFY(!freehand.contours.front().closed);
    }

    void booleanAreasAndHierarchy() {
        QPainterPath ring, box;
        ring.setFillRule(Qt::OddEvenFill);
        ring.addRect(0,0,100,100);
        ring.addRect(30,30,40,40);
        box.addRect(40,40,110,30);
        const auto area = [&](BooleanOp op, QPointF p) { return combinePaths(ring, box, op).contains(p); };
        QVERIFY(area(BooleanOp::Union, {50,50}));
        QVERIFY(!area(BooleanOp::Union, {35,35}));
        QVERIFY(area(BooleanOp::Difference, {20,50}));
        QVERIFY(!area(BooleanOp::Difference, {85,50}));
        QVERIFY(area(BooleanOp::Intersection, {85,50}));
        QVERIFY(!area(BooleanOp::Intersection, {50,50}));
        QVERIFY(!area(BooleanOp::Xor, {85,50}));
        QVERIFY(area(BooleanOp::Xor, {120,50}));
        const auto cut = combinePaths(ring, box, BooleanOp::Divide);
        QVERIFY(cut.contains({85,50}));
        QVERIFY(cut.toSubpathPolygons().size() > 3);
        QCOMPARE(divideRegions({ring, box}).size(), size_t(3));

        Editor editor;
        auto a = makeObject(Shape::Rectangle, {100,100});
        auto b = makeObject(Shape::Ellipse, {200,100});
        editor.insert(a); editor.insert(b);
        editor.select({a.id,b.id});
        editor.groupSelection(true, BooleanOp::Difference);
        const auto booleanId = *editor.selection().begin();
        GeometryCache cache;
        const auto& scene = editor.document().scene;
        auto* result = scene.find(booleanId);
        QVERIFY(result && result->source.shape == Shape::Boolean);
        QVERIFY(cache.worldArea(scene, *result).contains({10,100}));
        QVERIFY(!cache.worldArea(scene, *result).contains({205,100}));
        editor.changeObject(b.id, "Move operand", [](Object& next) { next.transform.position.rx() += 240; });
        QVERIFY(cache.worldArea(scene, *scene.find(booleanId)).contains({205,100}));
        editor.history().undo();
        QVERIFY(!cache.worldArea(scene, *scene.find(booleanId)).contains({205,100}));
        editor.ungroupSelection();
        QVERIFY(scene.find(a.id)->parent.isNull());
        QCOMPARE(scene.worldMatrix(*scene.find(a.id)).map(QPointF()), QPointF(100,100));

        editor.select({a.id,b.id});
        editor.groupSelection();
        const auto groupId = *editor.selection().begin();
        editor.changeObject(groupId, "Bend group", [](Object& o) { o.modifiers.push_back(defaultModifier(ModifierKind::Bend)); });
        const auto grouped = cache.worldArea(scene, *scene.find(a.id));
        editor.ungroupSelection();
        const auto separated = cache.worldArea(scene, *scene.find(a.id));
        QVERIFY(grouped == separated);
    }

    void warpAndExtremeModifiers() {
        auto o = makeObject(Shape::Image, {});
        o.source.size = {180,160};
        o.source.crop = QRectF(.2,.3,.5,.5);
        o.warp = WarpGrid::make(QRectF(-90,-80,180,160), 5, 5);
        o.warp.offsets[12] = {23, -11};
        QCOMPARE(o.warp.map({}), QPointF(23,-11));
        QCOMPARE(o.warp.map({-90,-80}), QPointF(-90,-80));
        const auto mesh = buildGeometry(o);
        QCOMPARE(mesh.image.front().u, .2f);
        QCOMPARE(mesh.image.front().v, .3f);
        QVERIFY(mesh.image.size() > 1000);
        for (int type = 0; type <= int(ModifierKind::Zigzag); ++type) {
            auto m = defaultModifier(ModifierKind(type));
            m.amount = type % 2 ? -10000 : 10000;
            m.frequency = 64;
            m.direction = 3600;
            m.center = {-100000,100000};
            m.corners = {QPointF(8,8), QPointF(-8,-8), QPointF(8,-8), QPointF(-8,8)};
            o.modifiers.push_back(m);
            const auto mapped = evaluateModifiers({1e7,-1e7}, o.modifiers, o.source.size);
            QVERIFY(std::isfinite(mapped.x()) && std::isfinite(mapped.y()));
            QVERIFY(length(mapped) < 7.1e7);
        }
    }

    void advancedFormatAndTypography() {
        Document doc;
        doc.guidesX = {24.5, 528.};
        doc.guidesY = {88, 125};
        auto group = makeObject(Shape::Group, {11,12});
        auto child = makeObject(Shape::Text, {10,20});
        child.parent = group.id;
        child.source.text = QStringLiteral("Жёлтый Field\nНовый слой");
        child.source.typography.tracking = -12;
        child.source.typography.leading = .7;
        child.source.typography.vertical = true;
        child.source.typography.alignment = 1;
        updateGlyphs(child.source);
        QVERIFY(child.source.typography.glyphs.size() > 8);
        const auto original = child.source.glyphs;
        const int index = child.source.typography.glyphs.front().index;
        child.source.typography.letters[index] = {{QPointF(20,40), QPointF(1.7,.45), 67, {}, {}}, 65};
        composeGlyphs(child.source);
        QVERIFY(original != child.source.glyphs);
        child.gradient.kind = FillKind::Radial;
        child.gradient.stops.insert(child.gradient.stops.begin() + 1, {.35, QColor(211,55,98,93)});
        child.strokeStyle = {Qt::DashLine, Qt::FlatCap, Qt::BevelJoin, StrokePlacement::Outside};
        auto mask = makeObject(Shape::Path, {});
        mask.source.outline = Outline::fromPath(sourcePath(makeObject(Shape::Ellipse, {}).source));
        mask.parent = group.id;
        child.mask = mask.id;
        child.invertMask = true;
        group.warp = WarpGrid::make(QRectF(-100,-100,200,200), 3, 3);
        group.warp.offsets[4] = {31, -24};
        group.modifiers.push_back(defaultModifier(ModifierKind::Perspective));
        child.retainedDeforms.push_back({{}, {240, 160}, {defaultModifier(ModifierKind::Pinch)}, {}});
        doc.scene.objects = {child, mask, group};
        QString error;
        const auto restored = decodeProject(encodeProject(doc), error);
        QVERIFY2(restored, qPrintable(error));
        QVERIFY(restored->guidesX == doc.guidesX);
        const auto* typed = restored->scene.find(child.id);
        QCOMPARE(typed->parent, group.id);
        QCOMPARE(typed->mask, mask.id);
        QVERIFY(typed->invertMask);
        QVERIFY(typed->gradient == child.gradient);
        QVERIFY(typed->strokeStyle == child.strokeStyle);
        QVERIFY(typed->retainedDeforms == child.retainedDeforms);
        QCOMPARE(typed->source.text, child.source.text);
        QVERIFY(typed->source.typography.letters == child.source.typography.letters);
        auto source = typed->source;
        composeGlyphs(source);
        QVERIFY(source.glyphs == child.source.glyphs);
        QVERIFY(restored->scene.find(mask.id)->source.outline == mask.source.outline);
        QVERIFY(restored->scene.find(group.id)->warp == group.warp);
    }

    void legacyFormat() {
        const QByteArray legacy = R"json({"format":"unform","version":1,"document":{"name":"Old composition","width":1080,
          "height":1080,"grid":16,"background":"#ffeeece6","transparent":false},"objects":[
          {"id":"1dcebc5e-2b12-4201-a32a-87997562cf19","name":"Rectangle",
          "source":{"shape":0,"size":[240,160],"sides":6,"inner":0.48,"turns":3.5},
          "transform":{"position":[540,540],"rotation":0,"scale":[1,1],"pivot":[0,0]},
          "fill":"#ffa592fa","stroke":"#ff282237","strokeWidth":0,"opacity":1,"visible":true,"locked":false,
          "modifiers":[{"type":1,"amount":24,"frequency":2,"direction":0,"phase":0,"center":[0,0],"seed":1,"enabled":true}]}]})json";
        QString error;
        const auto doc = decodeProject(legacy, error);
        QVERIFY2(doc, qPrintable(error));
        QCOMPARE(doc->scene.objects.size(), 1u);
        QCOMPARE(doc->scene.objects[0].modifiers.front().kind, ModifierKind::Wave);
        QVERIFY(doc->scene.objects[0].transform.base.isIdentity());
        const auto updated = decodeProject(encodeProject(*doc), error);
        QVERIFY2(updated, qPrintable(error));
        QCOMPARE(updated->scene.objects.front().name, QString("Rectangle"));
    }

    void textEmojiSharesTheTextLayout() {
        const auto zwj = QStringLiteral("1f469-1f3fd-200d-1f4bb");
        QCOMPARE(emojiId(emojiUnicode(zwj)), zwj);
        const auto keycap = QStringLiteral("23-fe0f-20e3");
        QCOMPARE(emojiLookup(keycap), QString("23-20e3"));
        auto text = makeObject(Shape::Text, {});
        text.source.text = QStringLiteral("A%1B%2C%3D").arg(emojiUnicode(zwj), emojiUnicode(keycap), emojiUnicode(u"1f1ef-1f1f5"));
        updateGlyphs(text.source);
        const auto& glyphs = text.source.typography.emojiQuads;
        QCOMPARE(glyphs.size(), 3u);
        QCOMPARE(glyphs.front().sequence, zwj);
        QVERIFY(glyphs[0].placement.dx() < glyphs[1].placement.dx());
        QVERIFY(glyphs[1].placement.dx() < glyphs[2].placement.dx());
        QVERIFY(!text.source.glyphs.isEmpty());
        const auto original = buildGeometry(text);
        QCOMPARE(original.emoji.size(), 3u);
        QCOMPARE(original.emoji.front().vertices.size(), 6u);
        text.modifiers.push_back(defaultModifier(ModifierKind::Wave));
        QVERIFY(buildGeometry(text).emoji.front().vertices.size() > 6u);
        text.source.text = emojiUnicode(zwj);
        updateGlyphs(text.source);
        QVERIFY(text.source.glyphs.isEmpty());
        QCOMPARE(text.source.typography.emojiQuads.size(), 1u);
        QVERIFY(!containsTextEmoji(u"© ‣ ♥"));
        static const QByteArray remote = R"(<svg xmlns="http://www.w3.org/2000/svg" width="30" height="30"><image href="https://example.invalid/art.png"/></svg>)";
        QVERIFY(!emojiNativeSize(remote, EmojiFormat::Svg).isValid());
    }

    void emojiProjectV3() {
        Document doc;
        auto emoji = makeObject(Shape::Emoji, {400, 180});
        const QByteArray legacyArt = R"(<svg xmlns="http://www.w3.org/2000/svg" width="36" height="36"><circle cx="18" cy="18" r="13" fill="#9876ff"/></svg>)";
        emoji.source.emoji = {"1f469-1f3fd-200d-1f4bb", EmojiStyle::OpenMoji, EmojiFormat::Svg, emojiDigest(legacyArt), {36,36}, true, legacyArt};
        emoji.transform.rotation = -40;
        emoji.transform.scale = {10, .15};
        emoji.opacity = .66;
        emoji.modifiers.push_back(defaultModifier(ModifierKind::Perspective));
        emoji.warp = WarpGrid::make(QRectF(-120,-80,240,160), 4, 4);
        emoji.warp.offsets[5] = {23, -12};
        auto duplicate = emoji;
        duplicate.id = ObjectId::createUuid();
        doc.scene.objects = {emoji, duplicate};
        auto file = QJsonDocument::fromJson(encodeProject(doc)).object();
        QCOMPARE(file["version"].toInt(), 4);
        file["version"] = 3;
        QCOMPARE(file["emojiResources"].toObject().size(), 1);
        QVERIFY(file["emojiCredits"].toArray()[0].toString().contains("CC BY-SA"));
        QString error;
        const auto read = decodeProject(QJsonDocument(file).toJson(), error);
        QVERIFY2(read, qPrintable(error));
        const auto restored = read->scene.objects.front();
        QCOMPARE(restored.source.shape, Shape::Emoji);
        QCOMPARE(restored.source.emoji.style, EmojiStyle::OpenMoji);
        QCOMPARE(restored.source.emoji.sequence, emoji.source.emoji.sequence);
        QCOMPARE(restored.source.emoji.bytes, emoji.source.emoji.bytes);
        QVERIFY(restored.transform == emoji.transform);
        QVERIFY(restored.modifiers == emoji.modifiers);
        QVERIFY(restored.warp == emoji.warp);
        QVERIFY(!renderEmoji(readEmojiBytes(restored.source.emoji), restored.source.emoji.format, {2048, 64}).isNull());

        auto resources = file["emojiResources"].toObject();
        resources[QString::fromLatin1(emoji.source.emoji.digest)] = "aW52YWxpZA==";
        file["emojiResources"] = resources;
        QVERIFY(!decodeProject(QJsonDocument(file).toJson(), error));

        Document old;
        old.scene.objects.push_back(makeObject(Shape::Star, {100, 100}));
        file = QJsonDocument::fromJson(encodeProject(old)).object();
        file["version"] = 2;
        file.remove("emojiResources");
        file.remove("emojiCredits");
        const auto v2 = decodeProject(QJsonDocument(file).toJson(), error);
        QVERIFY2(v2, qPrintable(error));
        QCOMPARE(v2->scene.objects.front().source.shape, Shape::Star);
    }

    void emojiPrivateImport() {
        QTemporaryDir directory;
        QTemporaryDir library;
        QVERIFY(directory.isValid() && library.isValid());
        QImage fixture(48, 36, QImage::Format_ARGB32);
        fixture.fill(QColor(48, 211, 110, 233));
        QVERIFY(fixture.save(directory.filePath("emoji_u1f469_200d_1f4bb.png")));
        QVERIFY(fixture.save(directory.filePath("U+1F1EF-U+1F1F5.png")));
        const auto local = EmojiCatalog::importPng(EmojiStyle::Apple, directory.path(), library.path(), false);
        QVERIFY2(local.error.isEmpty(), qPrintable(local.error));
        QCOMPARE(local.count, 2);
        EmojiCatalog catalog({}, library.path());
        auto art = catalog.graphic(EmojiStyle::Apple, u"1f469-200d-1f4bb");
        QVERIFY(art && !art->embedded);
        QVERIFY(art->bytes.isEmpty());
        QVERIFY(!catalog.thumbnail(EmojiStyle::Apple, u"1f469-200d-1f4bb").isNull());
        auto object = makeObject(Shape::Text, {});
        object.source.text = QStringLiteral("A%1B").arg(emojiUnicode(art->sequence));
        object.source.typography.appleArtwork.insert(emojiLookup(art->sequence), *art);
        updateGlyphs(object.source);
        Document doc;
        doc.scene.objects.push_back(object);
        auto root = QJsonDocument::fromJson(encodeProject(doc)).object();
        QVERIFY(root["emojiResources"].toObject().isEmpty());
        QString error;
        const auto restored = decodeProject(QJsonDocument(root).toJson(), error);
        QVERIFY2(restored, qPrintable(error));
        QCOMPARE(restored->scene.objects.front().source.typography.appleArtwork.first().digest, art->digest);
        const auto shared = EmojiCatalog::importPng(EmojiStyle::Apple, directory.path(), library.path(), true);
        QVERIFY2(shared.error.isEmpty(), qPrintable(shared.error));
        catalog.reload(EmojiStyle::Apple);
        art = catalog.graphic(EmojiStyle::Apple, u"1f1ef-1f1f5");
        QVERIFY(art && art->embedded);
        QVERIFY(!art->bytes.isEmpty());
        auto& source = doc.scene.objects.front().source;
        source.text = emojiUnicode(art->sequence);
        source.typography.appleArtwork.insert(emojiLookup(art->sequence), *art);
        updateGlyphs(source);
        root = QJsonDocument::fromJson(encodeProject(doc)).object();
        QCOMPARE(root["emojiResources"].toObject().size(), 1);
        const auto portable = decodeProject(QJsonDocument(root).toJson(), error);
        QVERIFY2(portable, qPrintable(error));
        QCOMPARE(portable->scene.objects.front().source.text, source.text);
        QCOMPARE(portable->scene.objects.front().source.typography.appleArtwork.first().bytes, art->bytes);
        QCOMPARE(portable->scene.objects.front().source.typography.emojiQuads.size(), 1u);
        QVERIFY(catalog.find(EmojiStyle::Apple, u"Japan", "Flags").contains("1f1ef-1f1f5"));
    }
};

QTEST_MAIN(ModelTests)
#include "ModelTests.moc"
