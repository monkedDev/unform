#pragma once

#include "Core/Math.hpp"
#include "Emoji/Graphic.hpp"
#include "Geometry/Paths.hpp"
#include "Modifiers/Modifiers.hpp"
#include <QColor>
#include <QFont>
#include <QImage>
#include <QPainterPath>
#include <QMap>
#include <vector>

namespace unform {
enum class Shape { Rectangle, Ellipse, Polygon, Star, Spiral, Text, Image, Path, Group, Boolean, Emoji };
inline bool isTextured(Shape shape) { return shape == Shape::Image || shape == Shape::Emoji; }
enum class FillKind { Solid, Linear, Radial };
enum class StrokePlacement { Center, Inside, Outside };

struct ColorStop {
    double offset = 0;
    QColor color = Qt::white;
    bool operator==(const ColorStop&) const = default;
};

struct Gradient {
    FillKind kind = FillKind::Solid;
    QPointF start{-.5, 0}, end{.5, 0};
    std::vector<ColorStop> stops{{0, QColor("#a592fa")}, {1, QColor("#5b34bd")}};
    bool operator==(const Gradient&) const = default;
};

struct StrokeStyle {
    Qt::PenStyle dash = Qt::SolidLine;
    Qt::PenCapStyle cap = Qt::RoundCap;
    Qt::PenJoinStyle join = Qt::RoundJoin;
    StrokePlacement placement = StrokePlacement::Center;
    bool operator==(const StrokeStyle&) const = default;
};

struct LetterEdit {
    Transform transform;
    double bend = 0;
    bool operator==(const LetterEdit&) const = default;
};

struct Glyph {
    int index = 0;
    QPainterPath outline;
    Transform placement;
    QString emoji;
};

struct TextEmoji {
    QString sequence;
    QRectF box;
    QTransform placement;
    double bend = 0;
    bool operator==(const TextEmoji&) const = default;
};

struct Typography {
    double tracking = 0;
    double leading = 1;
    int alignment = 0;
    bool vertical = false;
    Outline baseline;
    QMap<int, LetterEdit> letters;
    std::vector<Glyph> glyphs;
    std::vector<TextEmoji> emojiQuads;
    QMap<QString, EmojiGraphic> appleArtwork;
};

struct Source {
    Shape shape = Shape::Rectangle;
    QSizeF size{240, 160};
    int sides = 6;
    double inner = 0.48;
    double turns = 3.5;
    QString text = QStringLiteral("unform");
    QFont font;
    QPainterPath glyphs;
    QImage image;
    EmojiGraphic emoji;
    Outline outline;
    QRectF crop{0, 0, 1, 1};
    bool nearest = false;
    Typography typography;

    bool sameGeometry(const Source& other) const;
};

struct Object {
    ObjectId id = ObjectId::createUuid();
    QString name;
    Source source;
    Transform transform;
    QColor fill{"#a592fa"};
    QColor stroke{"#282237"};
    double strokeWidth = 0;
    double opacity = 1;
    bool visible = true;
    bool locked = false;
    std::vector<Modifier> modifiers;
    WarpGrid warp;
    std::vector<DeformSpace> retainedDeforms;
    Gradient gradient;
    StrokeStyle strokeStyle;
    ObjectId parent;
    ObjectId mask;
    bool invertMask = false;
    BooleanOp booleanOp = BooleanOp::Union;
};

QString shapeName(Shape shape);
Object makeObject(Shape shape, QPointF position);
void updateGlyphs(Source& source);
void composeGlyphs(Source& source);
bool bindAppleArtwork(Source& source);
bool containsTextEmoji(QStringView text);

struct Scene {
    std::vector<Object> objects;
    Object* find(ObjectId id);
    const Object* find(ObjectId id) const;
    QTransform parentMatrix(const Object& object) const;
    QTransform worldMatrix(const Object& object) const;
    bool descendsFrom(const Object& object, ObjectId ancestor) const;
    bool isVisible(const Object& object) const;
    bool isLocked(const Object& object) const;
};
}
