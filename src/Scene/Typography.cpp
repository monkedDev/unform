#include "Scene.hpp"
#include "Emoji/Catalog.hpp"
#include <QFontMetricsF>
#include <QGlyphRun>
#include <QTextLayout>
#include <QTextBoundaryFinder>

namespace unform {
namespace {
QPainterPath bentGlyph(const QPainterPath& outline, double bend) {
    if (std::abs(bend) < .001) return outline;
    QPainterPath path;
    path.setFillRule(outline.fillRule());
    Modifier modifier = defaultModifier(ModifierKind::Bend);
    modifier.amount = bend;
    for (const auto& polygon : outline.toSubpathPolygons()) {
        for (qsizetype i = 0; i < polygon.size(); ++i) {
            const auto mapped = deform(polygon[i], modifier, outline.boundingRect().size());
            if (i == 0) path.moveTo(mapped);
            else path.lineTo(mapped);
        }
        path.closeSubpath();
    }
    return path;
}

bool emojiCandidate(QStringView text) {
    return std::ranges::any_of(text, [](QChar c) {
        return c.isHighSurrogate() || c.unicode() == 0xfe0f || c.unicode() == 0x20e3
            || (c.unicode() >= 0x231a && c.unicode() <= 0x27bf)
            || c.unicode() == 0x2b50 || c.unicode() == 0x2b55;
    });
}

EmojiCatalog& textCatalog() {
    static thread_local EmojiCatalog catalog;
    catalog.load();
    return catalog;
}

QString textEmoji(QStringView cluster) {
    if (!emojiCandidate(cluster) || cluster.contains(u'\ufe0e')) return {};
    const auto id = emojiId(cluster);
    if (id.isEmpty()) return {};
    const auto* entry = textCatalog().entry(id);
    if (entry) {
        if (entry->id.contains("fe0f") && !cluster.contains(u'\ufe0f') && !cluster.contains(u'\u200d')
            && !cluster.contains(u'\u20e3')) return {};
        return entry->id;
    }
    if (cluster.contains(u'\ufe0f')) return id;
    for (auto cp : cluster.toString().toUcs4())
        if (cp >= 0x1f300 && cp <= 0x1faff) return id;
    return {};
}

struct TextLine {
    QString shaped;
    QList<int> original;
    QMap<int, QString> emoji;
};

TextLine shapeLine(const QString& line) {
    TextLine result;
    if (!emojiCandidate(line)) {
        result.shaped = line;
        return result;
    }
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, line);
    int start = 0;
    result.shaped.reserve(line.size());
    result.original.reserve(line.size());
    for (auto end = finder.toNextBoundary(); end >= 0; end = finder.toNextBoundary()) {
        const auto cluster = QStringView(line).sliced(start, end - start);
        const auto sequence = textEmoji(cluster);
        if (sequence.isEmpty()) {
            result.shaped += cluster;
            for (auto i = start; i < end; ++i) result.original.append(i);
        } else {
            result.emoji.insert(int(result.shaped.size()), sequence);
            result.shaped += u'\u2003';
            result.original.append(start);
        }
        start = int(end);
    }
    return result;
}
}

bool containsTextEmoji(QStringView text) {
    return emojiCandidate(text) && !shapeLine(text.toString()).emoji.isEmpty();
}

bool bindAppleArtwork(Source& source) {
    auto& type = source.typography;
    const auto missing = std::ranges::any_of(type.emojiQuads, [&](const TextEmoji& glyph) {
        return !type.appleArtwork.contains(emojiLookup(glyph.sequence));
    });
    if (!missing) return false;
    auto& catalog = textCatalog();
    catalog.reload(EmojiStyle::Apple);
    QSet<QString> searched;
    bool changed = false;
    for (const auto& glyph : type.emojiQuads) {
        auto key = emojiLookup(glyph.sequence);
        if (type.appleArtwork.contains(key) || searched.contains(key)) continue;
        searched.insert(key);
        if (auto asset = catalog.graphic(EmojiStyle::Apple, glyph.sequence)) {
            type.appleArtwork.insert(key, std::move(*asset));
            changed = true;
        }
    }
    return changed;
}

void composeGlyphs(Source& source) {
    QPainterPath result;
    result.setFillRule(Qt::WindingFill);
    source.typography.emojiQuads.clear();
    for (const auto& glyph : source.typography.glyphs) {
        const auto edit = source.typography.letters.value(glyph.index);
        const auto transform = edit.transform.matrix() * glyph.placement.matrix();
        if (glyph.emoji.isEmpty()) result.addPath(transform.map(bentGlyph(glyph.outline, edit.bend)));
        else source.typography.emojiQuads.push_back({glyph.emoji, glyph.outline.boundingRect(), transform, edit.bend});
    }
    source.glyphs = std::move(result);
}

void updateGlyphs(Source& source) {
    auto& type = source.typography;
    type.glyphs.clear();
    auto font = source.font;
    font.setLetterSpacing(QFont::AbsoluteSpacing, type.tracking);
    const QFontMetricsF metrics(font);
    const auto lines = source.text.split(u'\n');
    std::vector<TextLine> shaped;
    shaped.reserve(lines.size());
    std::vector<double> widths;
    double maxWidth = 0;
    for (const auto& line : lines) {
        shaped.push_back(shapeLine(line));
        widths.push_back(metrics.horizontalAdvance(shaped.back().shaped));
        maxWidth = std::max(maxWidth, widths.back());
    }
    const auto guide = type.baseline.path();
    const double guideLength = guide.length();
    int offset = 0;
    QRectF bounds;
    for (qsizetype row = 0; row < lines.size(); ++row) {
        const auto& line = lines[row];
        const auto& runText = shaped[row];
        QTextLayout layout(runText.shaped, font);
        layout.beginLayout();
        auto textLine = layout.createLine();
        if (textLine.isValid()) textLine.setLineWidth(1e8);
        layout.endLayout();
        const double align = (maxWidth - widths[row]) * type.alignment / 2;
        const double leading = row * metrics.lineSpacing() * type.leading;
        const auto placementFor = [&](QPointF anchor, double baselineShift, int index) {
            Transform placement;
            placement.position = anchor + QPointF(align, leading);
            if (guideLength > .001) {
                const double along = anchor.x() + align;
                const double clamped = std::clamp(along, 0., guideLength);
                const double t = guide.percentAtLength(clamped);
                placement.rotation = -guide.angleAtPercent(t);
                placement.position = guide.pointAtPercent(t)
                    + rotate({along - clamped, leading + baselineShift}, radians(placement.rotation));
            } else if (type.vertical) {
                const double cell = std::max(1., metrics.height() + type.tracking);
                placement.position = {leading, index * cell + align + baselineShift};
            }
            return placement;
        };
        const auto flags = QTextLayout::RetrieveGlyphIndexes | QTextLayout::RetrieveGlyphPositions
                         | QTextLayout::RetrieveStringIndexes;
        for (const auto& run : layout.glyphRuns(0, -1, flags)) {
            const auto indexes = run.glyphIndexes();
            const auto positions = run.positions();
            const auto strings = run.stringIndexes();
            const auto raw = run.rawFont();
            for (qsizetype i = 0; i < indexes.size() && i < positions.size() && i < strings.size(); ++i) {
                const int visualIndex = int(strings[i]);
                if (runText.emoji.contains(visualIndex)) continue;
                const int original = runText.original.isEmpty() ? visualIndex : runText.original.value(visualIndex, visualIndex);
                auto glyph = raw.pathForGlyph(indexes[i]);
                if (glyph.isEmpty()) continue;
                glyph.setFillRule(Qt::WindingFill);
                const auto center = glyph.boundingRect().center();
                const auto placement = placementFor(positions[i] + center, center.y(), visualIndex);
                glyph.translate(-center);
                bounds |= placement.matrix().mapRect(glyph.boundingRect());
                type.glyphs.push_back({offset + original, glyph, placement, {}});
            }
        }
        if (textLine.isValid()) for (auto it = runText.emoji.begin(); it != runText.emoji.end(); ++it) {
            const double em = font.pixelSize() > 0 ? font.pixelSize() : metrics.height();
            const double center = textLine.cursorToX(it.key(), QTextLine::Leading)
                + (textLine.cursorToX(it.key(), QTextLine::Trailing) - textLine.cursorToX(it.key(), QTextLine::Leading)) / 2;
            const double shift = (metrics.descent() - metrics.ascent()) / 2;
            const auto placement = placementFor({center, textLine.ascent() + shift}, shift, it.key());
            QPainterPath box;
            box.addRect(-em / 2, -em / 2, em, em);
            bounds |= placement.matrix().mapRect(box.boundingRect());
            type.glyphs.push_back({offset + runText.original[it.key()], box, placement, it.value()});
        }
        offset += int(line.size()) + 1;
    }
    if (guideLength <= .001)
        for (auto& glyph : type.glyphs) glyph.placement.position -= bounds.center();
    source.size = QSizeF(std::max(1.0, bounds.width()), std::max(1.0, bounds.height()));
    composeGlyphs(source);
    QSet<QString> used;
    for (const auto& glyph : type.emojiQuads) used.insert(emojiLookup(glyph.sequence));
    type.appleArtwork.removeIf([&](auto it) { return !used.contains(it.key()); });
    bindAppleArtwork(source);
}
}
