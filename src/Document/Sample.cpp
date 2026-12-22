#include "Document.hpp"

namespace unform {
Document sampleDocument() {
    Document doc;
    doc.name = "Phase Field";
    doc.size = {1000, 1000};
    doc.background = QColor("#efede5");
    const QColor black("#1e1b21");
    const QColor purple("#6444ed");
    auto& objects = doc.scene.objects;
    const auto addText = [&](QString name, QString text, QPointF topLeft, int pixels, QColor color, QString family, int weight) {
        auto object = makeObject(Shape::Text, {});
        object.name = std::move(name);
        object.source.text = std::move(text);
        object.source.font = QFont(std::move(family));
        object.source.font.setPixelSize(pixels);
        object.source.font.setWeight(QFont::Weight(weight));
        updateGlyphs(object.source);
        object.transform.position = topLeft + QPointF(object.source.size.width() / 2, object.source.size.height() / 2);
        object.fill = color;
        objects.push_back(std::move(object));
    };
    const auto addLine = [&](QString name, QPointF p, QSizeF size, QColor color) {
        auto object = makeObject(Shape::Rectangle, p);
        object.name = std::move(name);
        object.source.size = size;
        object.fill = color;
        objects.push_back(std::move(object));
    };
    addLine("Header rule", {500, 101}, {888, 2}, black);
    addLine("Footer rule", {500, 900}, {888, 2}, black);
    addText("Series", "UNFORM STUDIES   /   01", {55, 55}, 24, black, "Consolas", QFont::DemiBold);
    addText("Index", "FIG. 01", {855, 55}, 23, black, "Consolas", QFont::Normal);
    addText("Title", "Phase Field", {52, 126}, 91, black, "Segoe UI", QFont::Black);
    addText("Caption", "GEOMETRIC DEFORMATION", {56, 929}, 22, black, "Consolas", QFont::Normal);
    addText("Edition", "SERIES A", {842, 929}, 22, black, "Consolas", QFont::Normal);

    auto field = makeObject(Shape::Star, {510, 555});
    field.name = "Phase field";
    field.source.size = {610, 610};
    field.source.sides = 16;
    field.source.inner = .67;
    field.transform.rotation = -8;
    field.fill = purple;
    auto twist = defaultModifier(ModifierKind::Twist);
    twist.amount = 140;
    field.modifiers.push_back(twist);
    auto wave = defaultModifier(ModifierKind::Wave);
    wave.amount = 24;
    wave.frequency = 2.4;
    wave.direction = 24;
    field.modifiers.push_back(wave);
    objects.push_back(field);

    for (int i = 0; i < 9; ++i) {
        auto trace = field;
        trace.id = ObjectId::createUuid();
        trace.name = "Field iso-line " + QString::number(i + 1);
        const double scale = (i + 1) / 10.;
        trace.transform.scale = {scale, scale};
        trace.transform.rotation -= 13 * (1 - scale);
        trace.fill = Qt::transparent;
        trace.stroke = QColor("#efeae9");
        trace.strokeWidth = 2.3 / std::sqrt(scale);
        objects.push_back(std::move(trace));
    }

    const QColor marker("#6a5a87");
    addLine("Registration axis X", {100, 550}, {36, 1.5}, marker);
    addLine("Registration axis Y", {100, 550}, {1.5, 36}, marker);
    addLine("Registration axis X", {900, 550}, {36, 1.5}, marker);
    addLine("Registration axis Y", {900, 550}, {1.5, 36}, marker);
    return doc;
}
}
