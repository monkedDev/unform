#include "Project.hpp"
#include <QBuffer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <stdexcept>

namespace unform {
namespace {
constexpr int formatVersion = 4;
constexpr qint64 maxProjectBytes = 512ll * 1024 * 1024;
using Record = QJsonObject;

struct Invalid {
    QString message;
};

void require(bool valid, const QString& field) {
    if (!valid) throw Invalid{"Invalid project field: " + field};
}

Record record(const QJsonValue& value, const QString& name) {
    require(value.isObject(), name);
    return value.toObject();
}

QString string(const Record& values, const QString& key) {
    require(values[key].isString(), key);
    return values[key].toString();
}

double number(const QJsonValue& value, const QString& key, double lo, double hi) {
    const double n = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    require(std::isfinite(n) && n >= lo && n <= hi, key);
    return n;
}

int integer(const QJsonValue& value, const QString& key, int lo, int hi) {
    const double n = number(value, key, lo, hi);
    require(n == std::trunc(n), key);
    return int(n);
}

bool flag(const Record& values, const QString& key) {
    require(values[key].isBool(), key);
    return values[key].toBool();
}

QJsonArray pair(QPointF p) { return {p.x(), p.y()}; }

QPointF point(const Record& values, const QString& key, double min = -1e8, double max = 1e8) {
    const auto xy = values[key].toArray();
    require(xy.size() == 2, key);
    return {number(xy[0], key, min, max), number(xy[1], key, min, max)};
}

QColor color(const Record& values, const QString& key) {
    const QColor result(string(values, key));
    require(result.isValid(), key);
    return result;
}

QJsonArray pathElements(const QPainterPath& path) {
    QJsonArray elements;
    for (int i = 0; i < path.elementCount(); ++i) {
        const auto e = path.elementAt(i);
        elements.append(QJsonArray{int(e.type), e.x, e.y});
    }
    return elements;
}

QPainterPath readPath(const QJsonValue& value) {
    require(value.isArray(), "glyphs");
    const auto elements = value.toArray();
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    for (qsizetype i = 0; i < elements.size(); ++i) {
        const auto read = [&elements](qsizetype index, int type) {
            require(index < elements.size(), "glyphs");
            const auto v = elements[index].toArray();
            require(v.size() == 3 && integer(v[0], "glyph", 0, 3) == type, "glyph");
            return QPointF(number(v[1], "glyph x", -1e8, 1e8), number(v[2], "glyph y", -1e8, 1e8));
        };
        const auto e = elements[i].toArray();
        require(e.size() == 3, "glyph");
        const int type = integer(e[0], "glyph type", 0, 2);
        const auto p = read(i, type);
        if (type == QPainterPath::MoveToElement) path.moveTo(p);
        else if (type == QPainterPath::LineToElement) path.lineTo(p);
        else {
            path.cubicTo(p, read(i + 1, QPainterPath::CurveToDataElement),
                         read(i + 2, QPainterPath::CurveToDataElement));
            i += 2;
        }
    }
    return path;
}

QJsonArray rectangle(QRectF r) { return {r.x(), r.y(), r.width(), r.height()}; }

QRectF readRect(const QJsonValue& value, const QString& field) {
    const auto a = value.toArray();
    require(a.size() == 4, field);
    return {number(a[0], field, -1e8, 1e8), number(a[1], field, -1e8, 1e8),
            number(a[2], field, 0, 1e8), number(a[3], field, 0, 1e8)};
}

QJsonArray list(const Record& values, const QString& key) {
    require(values[key].isArray(), key);
    return values[key].toArray();
}

Record encodeTransform(const Transform& t) {
    const auto& m = t.base;
    return {{"position", pair(t.position)}, {"rotation", t.rotation}, {"scale", pair(t.scale)}, {"pivot", pair(t.pivot)},
            {"base", QJsonArray{m.m11(), m.m12(), m.m21(), m.m22(), m.dx(), m.dy()}}};
}

Transform readTransform(const QJsonValue& value, int version) {
    const auto t = record(value, "transform");
    Transform result{point(t, "position"), point(t, "scale", -1e4, 1e4),
                     number(t["rotation"], "rotation", -1e7, 1e7), point(t, "pivot"), {}};
    if (version >= 2) {
        const auto base = list(t, "base");
        require(base.size() == 6, "base");
        const auto read = [&](int i) { return number(base[i], "base", -1e15, 1e15); };
        result.base = QTransform(read(0), read(1), read(2), read(3), read(4), read(5));
    }
    return result;
}

Record encodeOutline(const Outline& outline) {
    QJsonArray contours;
    for (const auto& contour : outline.contours) {
        QJsonArray nodes;
        for (const auto& n : contour.nodes)
            nodes.append(Record{{"p", pair(n.point)}, {"in", pair(n.in)}, {"out", pair(n.out)},
                {"segment", int(n.segment)}, {"mode", int(n.mode)}});
        contours.append(Record{{"closed", contour.closed}, {"nodes", nodes}});
    }
    return {{"winding", outline.fillRule == Qt::WindingFill}, {"contours", contours}};
}

Outline readOutline(const QJsonValue& value) {
    const auto outline = record(value, "outline");
    Outline result;
    result.fillRule = flag(outline, "winding") ? Qt::WindingFill : Qt::OddEvenFill;
    for (const auto& c : list(outline, "contours")) {
        const auto r = record(c, "contour");
        Contour contour;
        contour.closed = flag(r, "closed");
        for (const auto& node : list(r, "nodes")) {
            const auto n = record(node, "node");
            contour.nodes.push_back({point(n, "p"), point(n, "in"), point(n, "out"),
                Segment(integer(n["segment"], "segment", 0, 2)), NodeMode(integer(n["mode"], "mode", 0, 2))});
        }
        result.contours.push_back(std::move(contour));
    }
    return result;
}

Record encodeType(const Typography& type) {
    QJsonArray letters, glyphs;
    for (auto it = type.letters.begin(); it != type.letters.end(); ++it)
        letters.append(Record{{"index", it.key()}, {"transform", encodeTransform(it->transform)}, {"bend", it->bend}});
    for (const auto& glyph : type.glyphs)
        glyphs.append(Record{{"index", glyph.index}, {"path", pathElements(glyph.outline)},
                             {"placement", encodeTransform(glyph.placement)}, {"emoji", glyph.emoji}});
    return {{"tracking", type.tracking}, {"leading", type.leading}, {"align", type.alignment}, {"vertical", type.vertical},
            {"baseline", encodeOutline(type.baseline)}, {"letters", letters}, {"glyphs", glyphs}};
}

Typography readType(const QJsonValue& value) {
    const auto v = record(value, "typography");
    Typography type;
    type.tracking = number(v["tracking"], "tracking", -4096, 4096);
    type.leading = number(v["leading"], "leading", -20, 20);
    type.alignment = integer(v["align"], "align", 0, 2);
    type.vertical = flag(v, "vertical");
    type.baseline = readOutline(v["baseline"]);
    for (const auto& entry : list(v, "letters")) {
        const auto e = record(entry, "letter");
        const int index = integer(e["index"], "index", 0, INT_MAX);
        type.letters.insert(index, {readTransform(e["transform"], 2), number(e["bend"], "bend", -10000, 10000)});
    }
    for (const auto& entry : list(v, "glyphs")) {
        const auto e = record(entry, "glyph");
        const auto emoji = e["emoji"].toString();
        require(emoji.isEmpty() || !emojiUnicode(emoji).isEmpty(), "text emoji");
        type.glyphs.push_back({integer(e["index"], "index", 0, INT_MAX), readPath(e["path"]),
            readTransform(e["placement"], 2), emoji});
    }
    return type;
}

Record encodeStyle(const Object& object) {
    QJsonArray stops;
    for (const auto& stop : object.gradient.stops)
        stops.append(Record{{"offset", stop.offset}, {"color", stop.color.name(QColor::HexArgb)}});
    return {{"kind", int(object.gradient.kind)}, {"start", pair(object.gradient.start)}, {"end", pair(object.gradient.end)},
            {"stops", stops}, {"dash", int(object.strokeStyle.dash)}, {"cap", int(object.strokeStyle.cap)},
            {"join", int(object.strokeStyle.join)}, {"placement", int(object.strokeStyle.placement)}};
}

void readStyle(Object& o, const QJsonValue& value) {
    const auto v = record(value, "style");
    o.gradient.kind = FillKind(integer(v["kind"], "kind", 0, 2));
    o.gradient.start = point(v, "start");
    o.gradient.end = point(v, "end");
    const auto stops = list(v, "stops");
    require(stops.size() >= 2 && stops.size() <= 32, "stops");
    o.gradient.stops.clear();
    for (const auto& entry : stops) {
        const auto e = record(entry, "stop");
        o.gradient.stops.push_back({number(e["offset"], "offset", 0, 1), color(e, "color")});
    }
    std::ranges::stable_sort(o.gradient.stops, {}, &ColorStop::offset);
    o.strokeStyle.dash = Qt::PenStyle(integer(v["dash"], "dash", 1, 5));
    const int cap = integer(v["cap"], "cap", 0, 32);
    const int join = integer(v["join"], "join", 0, 128);
    require(cap == Qt::FlatCap || cap == Qt::SquareCap || cap == Qt::RoundCap, "cap");
    require(join == Qt::MiterJoin || join == Qt::BevelJoin || join == Qt::RoundJoin || join == Qt::SvgMiterJoin, "join");
    o.strokeStyle.cap = Qt::PenCapStyle(cap);
    o.strokeStyle.join = Qt::PenJoinStyle(join);
    o.strokeStyle.placement = StrokePlacement(integer(v["placement"], "placement", 0, 2));
}

QJsonArray encodeModifiers(const std::vector<Modifier>& source) {
    QJsonArray modifiers;
    for (const auto& m : source) {
        QJsonArray corners;
        for (const auto& corner : m.corners) corners.append(pair(corner));
        modifiers.append(Record{{"type", int(m.kind)}, {"enabled", m.enabled}, {"amount", m.amount},
                                {"frequency", m.frequency}, {"direction", m.direction}, {"phase", m.phase},
                                {"center", pair(m.center)}, {"seed", m.seed}, {"secondary", m.secondary},
                                {"radius", m.radius}, {"option", m.option}, {"corners", corners}});
    }
    return modifiers;
}

Record encodeWarp(const WarpGrid& grid) {
    QJsonArray offsets;
    for (const auto& offset : grid.offsets) offsets.append(pair(offset));
    return {{"columns", grid.columns}, {"rows", grid.rows},
            {"domain", rectangle(grid.active() ? grid.domain : QRectF())}, {"offsets", offsets}};
}

WarpGrid readWarp(const QJsonValue& value) {
    const auto w = record(value, "warp");
    WarpGrid warp;
    warp.columns = integer(w["columns"], "columns", 0, 16);
    warp.rows = integer(w["rows"], "rows", 0, 16);
    warp.domain = readRect(w["domain"], "domain");
    for (const auto& v : list(w, "offsets")) warp.offsets.push_back(point({{"offset", v}}, "offset"));
    require(warp.active() || (warp.columns == 0 && warp.rows == 0 && warp.offsets.empty()), "warp");
    return warp;
}

std::vector<Modifier> readModifiers(const QJsonArray& entries, int version) {
    std::vector<Modifier> result;
    for (const auto& entry : entries) {
        const auto m = record(entry, "modifier");
        Modifier modifier;
        modifier.kind = ModifierKind(integer(m["type"], "type", 0, int(version >= 2 ? ModifierKind::Zigzag : ModifierKind::Noise)));
        modifier.enabled = flag(m, "enabled");
        modifier.amount = number(m["amount"], "amount", -10000, 10000);
        modifier.frequency = number(m["frequency"], "frequency", 0, 64);
        modifier.direction = number(m["direction"], "direction", -3600, 3600);
        modifier.phase = number(m["phase"], "phase", -3600, 3600);
        modifier.center = point(m, "center", -1e5, 1e5);
        modifier.seed = integer(m["seed"], "seed", -1000000000, 1000000000);
        if (version >= 2) {
            modifier.secondary = number(m["secondary"], "secondary", -10000, 10000);
            modifier.radius = number(m["radius"], "radius", .01, 100);
            modifier.option = flag(m, "option");
            const auto corners = list(m, "corners");
            require(corners.size() == 4, "corners");
            for (int i = 0; i < 4; ++i) modifier.corners[i] = point({{"corner", corners[i]}}, "corner", -100, 100);
        }
        result.push_back(modifier);
    }
    return result;
}

Record encodeEmoji(const EmojiGraphic& graphic, Record& emojiAssets, QSet<EmojiStyle>& emojiStyles) {
    const auto digest = QString::fromLatin1(graphic.digest);
    require(validEmojiDigest(graphic.digest) && !emojiUnicode(graphic.sequence).isEmpty()
        && graphic.nativeSize.isValid(), "emoji");
    require(graphic.embedded || isPrivateEmojiStyle(graphic.style), "emoji embed");
    require(graphic.format == EmojiFormat::Png || !isPrivateEmojiStyle(graphic.style), "emoji format");
    if (graphic.embedded && !emojiAssets.contains(digest)) {
        require(!graphic.bytes.isEmpty() && graphic.bytes.size() <= maxEmojiBytes
            && emojiDigest(graphic.bytes) == graphic.digest, "emoji resource");
        emojiAssets.insert(digest, QString::fromLatin1(graphic.bytes.toBase64()));
    }
    emojiStyles.insert(graphic.style);
    return {{"sequence", graphic.sequence}, {"style", emojiStyleKey(graphic.style)},
        {"format", graphic.format == EmojiFormat::Svg ? "svg" : "png"}, {"digest", digest},
        {"embedded", graphic.embedded}, {"native", pair({double(graphic.nativeSize.width()), double(graphic.nativeSize.height())})}};
}

Record encodeObject(const Object& object, Record& emojiAssets, QSet<EmojiStyle>& emojiStyles) {
    const auto& source = object.source;
    Record geometry{{"shape", int(source.shape)}, {"size", pair({source.size.width(), source.size.height()})},
                    {"sides", source.sides}, {"inner", source.inner}, {"turns", source.turns}};
    if (source.shape == Shape::Text) {
        geometry["text"] = source.text;
        geometry["font"] = source.font.toString();
        geometry["glyphs"] = pathElements(source.glyphs);
        geometry["typography"] = encodeType(source.typography);
        QJsonArray appleArtwork;
        for (const auto& graphic : source.typography.appleArtwork) {
            require(graphic.style == EmojiStyle::Apple, "Apple text artwork");
            appleArtwork.append(encodeEmoji(graphic, emojiAssets, emojiStyles));
        }
        geometry["appleArtwork"] = appleArtwork;
    }
    if (source.shape == Shape::Path) geometry["outline"] = encodeOutline(source.outline);
    if (source.shape == Shape::Image) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        if (!source.image.save(&buffer, "PNG")) throw Invalid{"Unable to encode embedded image."};
        geometry["png"] = QString::fromLatin1(bytes.toBase64());
        geometry["crop"] = rectangle(source.crop);
        geometry["nearest"] = source.nearest;
    }
    if (source.shape == Shape::Emoji) geometry["emoji"] = encodeEmoji(source.emoji, emojiAssets, emojiStyles);
    QJsonArray retained;
    for (const auto& field : object.retainedDeforms) {
        Transform map;
        map.base = field.localToSpace;
        retained.append(Record{{"transform", encodeTransform(map)}, {"size", pair({field.size.width(), field.size.height()})},
            {"modifiers", encodeModifiers(field.modifiers)}, {"warp", encodeWarp(field.warp)}});
    }
    return {{"id", object.id.toString(QUuid::WithoutBraces)}, {"name", object.name}, {"source", geometry},
            {"transform", encodeTransform(object.transform)},
            {"fill", object.fill.name(QColor::HexArgb)}, {"stroke", object.stroke.name(QColor::HexArgb)},
            {"strokeWidth", object.strokeWidth}, {"opacity", object.opacity}, {"visible", object.visible},
            {"locked", object.locked}, {"modifiers", encodeModifiers(object.modifiers)}, {"style", encodeStyle(object)},
            {"parent", object.parent.toString(QUuid::WithoutBraces)}, {"mask", object.mask.toString(QUuid::WithoutBraces)},
            {"invertMask", object.invertMask}, {"boolean", int(object.booleanOp)},
            {"warp", encodeWarp(object.warp)}, {"retained", retained}};
}

struct EmojiAssets {
    Record encoded;
    struct Decoded { QByteArray bytes; QSize size; EmojiFormat format; };
    QHash<QByteArray, Decoded> decoded;
};

EmojiGraphic readEmoji(const QJsonValue& value, EmojiAssets& assets) {
    const auto v = record(value, "emoji");
    EmojiGraphic graphic;
    graphic.sequence = string(v, "sequence");
    require(!emojiUnicode(graphic.sequence).isEmpty(), "emoji sequence");
    const auto style = emojiStyleFromKey(string(v, "style"));
    require(style.has_value(), "emoji style");
    graphic.style = *style;
    const auto format = string(v, "format");
    require(format == "png" || (format == "svg" && !isPrivateEmojiStyle(graphic.style)), "emoji format");
    graphic.format = format == "svg" ? EmojiFormat::Svg : EmojiFormat::Png;
    graphic.digest = string(v, "digest").toLatin1();
    require(validEmojiDigest(graphic.digest), "emoji digest");
    graphic.embedded = flag(v, "embedded");
    require(graphic.embedded || isPrivateEmojiStyle(graphic.style), "emoji embed");
    const auto size = list(v, "native");
    require(size.size() == 2, "emoji dimensions");
    graphic.nativeSize = {integer(size[0], "emoji width", 1, 8192), integer(size[1], "emoji height", 1, 8192)};
    if (graphic.embedded) {
        auto it = assets.decoded.constFind(graphic.digest);
        if (it == assets.decoded.constEnd()) {
            const auto base64 = string(assets.encoded, QString::fromLatin1(graphic.digest));
            require(base64.size() <= (maxEmojiBytes + 2) / 3 * 4, "emoji resource size");
            auto bytes = QByteArray::fromBase64Encoding(base64.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            require(bytes && emojiDigest(bytes.decoded) == graphic.digest, "emoji resource");
            const auto native = emojiNativeSize(bytes.decoded, graphic.format);
            it = assets.decoded.insert(graphic.digest, {std::move(bytes.decoded), native, graphic.format});
        }
        require(it->format == graphic.format && it->size == graphic.nativeSize, "emoji resource dimensions");
        graphic.bytes = it->bytes;
    }
    return graphic;
}

Object readObject(const Record& values, int version, EmojiAssets& assets) {
    Object object;
    object.id = QUuid::fromString(string(values, "id"));
    require(!object.id.isNull(), "id");
    object.name = string(values, "name");
    object.fill = color(values, "fill");
    object.stroke = color(values, "stroke");
    object.strokeWidth = number(values["strokeWidth"], "strokeWidth", 0, 2000);
    object.opacity = number(values["opacity"], "opacity", 0, 1);
    object.visible = flag(values, "visible");
    object.locked = flag(values, "locked");
    object.transform = readTransform(values["transform"], version);
    const auto geometry = record(values["source"], "source");
    auto& source = object.source;
    const auto maxShape = version == 1 ? Shape::Image : version == 2 ? Shape::Boolean : Shape::Emoji;
    source.shape = Shape(integer(geometry["shape"], "shape", 0, int(maxShape)));
    const auto size = point(geometry, "size", 0.1, 1e7);
    source.size = QSizeF(size.x(), size.y());
    source.sides = integer(geometry["sides"], "sides", 3, 128);
    source.inner = number(geometry["inner"], "inner", .02, 1);
    source.turns = number(geometry["turns"], "turns", .1, 60);
    if (source.shape == Shape::Text) {
        source.text = string(geometry, "text");
        require(source.font.fromString(string(geometry, "font")), "font");
        source.glyphs = readPath(geometry["glyphs"]);
        if (version >= 2) source.typography = readType(geometry["typography"]);
        if (version >= 4) {
            for (const auto& value : list(geometry, "appleArtwork")) {
                auto graphic = readEmoji(value, assets);
                require(graphic.style == EmojiStyle::Apple, "Apple text artwork");
                const auto key = emojiLookup(graphic.sequence);
                source.typography.appleArtwork.insert(key, std::move(graphic));
            }
            if (std::ranges::any_of(source.typography.glyphs, [](const Glyph& glyph) { return !glyph.emoji.isEmpty(); })) {
                composeGlyphs(source);
                bindAppleArtwork(source);
            }
        } else if (containsTextEmoji(source.text)) updateGlyphs(source);
    }
    if (source.shape == Shape::Path) source.outline = readOutline(geometry["outline"]);
    if (source.shape == Shape::Image) {
        const auto png = QByteArray::fromBase64Encoding(string(geometry, "png").toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        require(png && source.image.loadFromData(png.decoded, "PNG"), "png");
        if (version >= 2) {
            source.crop = readRect(geometry["crop"], "crop");
            require(QRectF(0, 0, 1.000000001, 1.000000001).contains(source.crop) && !source.crop.isEmpty(), "crop");
            source.nearest = flag(geometry, "nearest");
        }
    }
    if (source.shape == Shape::Emoji) source.emoji = readEmoji(geometry["emoji"], assets);
    object.modifiers = readModifiers(list(values, "modifiers"), version);
    if (version >= 2) {
        readStyle(object, values["style"]);
        object.parent = QUuid::fromString(string(values, "parent"));
        object.mask = QUuid::fromString(string(values, "mask"));
        object.invertMask = flag(values, "invertMask");
        object.booleanOp = BooleanOp(integer(values["boolean"], "boolean", 0, 4));
        object.warp = readWarp(values["warp"]);
        for (const auto& entry : list(values, "retained")) {
            const auto field = record(entry, "retained deformation");
            const auto size = point(field, "size", .1, 1e7);
            object.retainedDeforms.push_back({readTransform(field["transform"], version).base, {size.x(), size.y()},
                readModifiers(list(field, "modifiers"), version), readWarp(field["warp"])});
        }
    }
    return object;
}

QByteArray encode(const Document& document) {
    QJsonArray objects;
    Record assets;
    QSet<EmojiStyle> styles;
    for (const auto& object : document.scene.objects) objects.append(encodeObject(object, assets, styles));
    QJsonArray notices;
    for (int i = 0; i <= int(EmojiStyle::Samsung); ++i)
        if (styles.contains(EmojiStyle(i))) notices.append(emojiAttribution(EmojiStyle(i)));
    QJsonArray guidesX, guidesY;
    for (const auto x : document.guidesX) guidesX.append(x);
    for (const auto y : document.guidesY) guidesY.append(y);
    return QJsonDocument(Record{{"format", "unform"}, {"version", formatVersion},
                                {"document", Record{{"name", document.name}, {"width", document.size.width()},
                                                    {"height", document.size.height()}, {"grid", document.grid},
                                                    {"background", document.background.name(QColor::HexArgb)},
                                                    {"transparent", document.transparent}, {"guidesX", guidesX}, {"guidesY", guidesY}}},
                                {"objects", objects}, {"emojiResources", assets}, {"emojiCredits", notices}}).toJson(QJsonDocument::Compact);
}
}

QByteArray encodeProject(const Document& document) {
    try { return encode(document); }
    catch (const Invalid&) { return {}; }
}

std::optional<Document> decodeProject(const QByteArray& bytes, QString& error) {
    error.clear();
    try {
        QJsonParseError parse;
        const auto json = QJsonDocument::fromJson(bytes, &parse);
        if (parse.error != QJsonParseError::NoError) throw Invalid{parse.errorString()};
        const auto root = json.object();
        require(root["format"] == "unform", "format");
        const int version = root["version"].toInt(-1);
        if (version < 1 || version > formatVersion) throw Invalid{"Unsupported .unform format version."};
        const auto doc = record(root["document"], "document");
        Document result;
        result.name = string(doc, "name");
        result.size = QSize(integer(doc["width"], "width", 1, Document::maxDimension),
                            integer(doc["height"], "height", 1, Document::maxDimension));
        result.grid = integer(doc["grid"], "grid", 1, 2048);
        result.background = color(doc, "background");
        result.transparent = flag(doc, "transparent");
        if (version >= 2) {
            for (const auto& value : list(doc, "guidesX")) result.guidesX.push_back(number(value, "guide x", -1e8, 1e8));
            for (const auto& value : list(doc, "guidesY")) result.guidesY.push_back(number(value, "guide y", -1e8, 1e8));
        }
        QSet<ObjectId> seen;
        EmojiAssets assets;
        if (version >= 3) assets.encoded = record(root["emojiResources"], "emojiResources");
        require(root["objects"].isArray(), "objects");
        for (const auto& entry : root["objects"].toArray()) {
            auto object = readObject(record(entry, "object"), version, assets);
            require(!seen.contains(object.id), "duplicate object id");
            seen.insert(object.id);
            result.scene.objects.push_back(std::move(object));
        }
        for (const auto& object : result.scene.objects) {
            if (!object.parent.isNull()) {
                const auto* parent = result.scene.find(object.parent);
                require(parent && (parent->source.shape == Shape::Group || parent->source.shape == Shape::Boolean)
                    && !result.scene.descendsFrom(object, object.id), "parent");
            }
            if (!object.mask.isNull())
                require(object.mask != object.id && result.scene.find(object.mask)
                    && !result.scene.descendsFrom(object, object.mask), "mask");
        }
        return result;
    } catch (const Invalid& invalid) {
        error = invalid.message;
        return std::nullopt;
    }
}

bool saveProject(const QString& path, const Document& document, QString& error) {
    error.clear();
    try {
        QSaveFile file(path);
        const auto bytes = encode(document);
        if (bytes.size() > maxProjectBytes) throw Invalid{"Project exceeds the 512 MiB file limit."};
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            error = file.errorString();
            return false;
        }
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.message;
        return false;
    }
}

std::optional<Document> loadProject(const QString& path, QString& error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return std::nullopt;
    }
    if (file.size() > maxProjectBytes) {
        error = "Project exceeds the 512 MiB file limit.";
        return std::nullopt;
    }
    return decodeProject(file.readAll(), error);
}
}
