#include "Graphic.hpp"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <algorithm>
#include <array>

namespace unform {
namespace {
struct StyleInfo { const char* key; const char* name; const char* notice; };
constexpr std::array styles{
    StyleInfo{"noto", "Google Noto Emoji", "Google Noto Emoji artwork © Google, Inc. · Apache-2.0 · https://github.com/googlefonts/noto-emoji"},
    StyleInfo{"twemoji", "Twemoji", "Twemoji graphics © Twitter, Inc. and contributors · CC BY 4.0 · https://github.com/jdecked/twemoji"},
    StyleInfo{"openmoji", "OpenMoji", "OpenMoji artwork by the OpenMoji project · CC BY-SA 4.0 · https://openmoji.org"},
    StyleInfo{"apple", "Apple Emoji", "Apple Emoji artwork · user-provided resource"},
    StyleInfo{"samsung", "Samsung Emoji", "Samsung Emoji artwork · user-provided resource"},
};

QByteArray svgDocument(const QByteArray& original) {
    const auto offset = original.indexOf("<!DOCTYPE");
    if (offset < 0) return original;
    const auto end = original.indexOf("]>", offset);
    if (end < 0) return {};
    const auto declaration = original.sliced(offset, end + 2 - offset);
    // Older Noto exports use this exact Illustrator namespace declaration.
    // Expand its namespace aliases without passing an external DTD to Qt.
    if (emojiDigest(declaration.simplified()) != "ec96453b77922b4f14a4bfacd73c0a8ed96f19b5a886060bea13746b63acbf62") return {};
    auto result = original;
    result.remove(offset, declaration.size());
    result.replace("&ns_extend;", "http://ns.adobe.com/Extensibility/1.0/");
    result.replace("&ns_ai;", "http://ns.adobe.com/AdobeIllustrator/10.0/");
    result.replace("&ns_graphs;", "http://ns.adobe.com/Graphs/1.0/");
    result.replace("&ns_vars;", "http://ns.adobe.com/Variables/1.0/");
    result.replace("&ns_imrep;", "http://ns.adobe.com/ImageReplacement/1.0/");
    result.replace("&ns_sfw;", "http://ns.adobe.com/SaveForWeb/1.0/");
    result.replace("&ns_custom;", "http://ns.adobe.com/GenericCustomNamespace/1.0/");
    result.replace("&ns_adobe_xpath;", "http://ns.adobe.com/XPath/1.0/");
    return result;
}

bool safeSvg(const QByteArray& bytes) {
    QXmlStreamReader xml(bytes);
    static const QRegularExpression cssUrl(R"css(url\s*\(\s*['"]?([^'")\s]+))css", QRegularExpression::CaseInsensitiveOption);
    bool root = false;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference
            || token == QXmlStreamReader::ProcessingInstruction) return false;
        if (xml.isStartElement()) {
            if (!root && xml.name() != u"svg") return false;
            root = true;
            if (xml.name() == u"script" || xml.name() == u"foreignObject" || xml.name() == u"text"
                || xml.name() == u"font" || xml.name() == u"animate" || xml.name() == u"animateTransform") return false;
            for (const auto& a : xml.attributes()) {
                if (a.name() == u"href") {
                    const auto value = a.value().trimmed();
                    if (!value.startsWith(u'#') && !value.startsWith(u"data:image/png;base64,")
                        && !value.startsWith(u"data:image/jpeg;base64,")) return false;
                }
                auto matches = cssUrl.globalMatch(a.value().toString());
                while (matches.hasNext()) if (!matches.next().capturedView(1).startsWith(u'#')) return false;
            }
        } else if (xml.isCharacters()) {
            auto matches = cssUrl.globalMatch(xml.text().toString());
            while (matches.hasNext()) if (!matches.next().capturedView(1).startsWith(u'#')) return false;
        }
    }
    return root && !xml.hasError();
}

bool supportedSize(QSize size) {
    return size.isValid() && !size.isEmpty() && size.width() <= 8192 && size.height() <= 8192;
}
}

QString emojiStyleName(EmojiStyle style) { return QString::fromLatin1(styles.at(size_t(style)).name); }
QString emojiStyleKey(EmojiStyle style) { return QString::fromLatin1(styles.at(size_t(style)).key); }
QString emojiAttribution(EmojiStyle style) { return QString::fromUtf8(styles.at(size_t(style)).notice); }

std::optional<EmojiStyle> emojiStyleFromKey(const QString& key) {
    for (size_t i = 0; i < styles.size(); ++i)
        if (key == QLatin1StringView(styles[i].key)) return EmojiStyle(i);
    return std::nullopt;
}

bool isPrivateEmojiStyle(EmojiStyle style) { return style == EmojiStyle::Apple || style == EmojiStyle::Samsung; }

QString emojiId(QStringView unicode) {
    QStringList points;
    const auto codes = unicode.toString().toUcs4();
    if (codes.size() > 64) return {};
    for (const auto cp : codes) {
        if (cp <= 0x20 || cp == 0xfffd || (cp >= 0xd800 && cp <= 0xdfff)) return {};
        points.append(QString::number(cp, 16));
    }
    return points.join(u'-');
}

QString emojiUnicode(QStringView sequence) {
    if (sequence.isEmpty() || sequence.size() > 448) return {};
    const auto parts = sequence.split(u'-');
    QList<char32_t> codes;
    for (const auto part : parts) {
        bool ok = false;
        const uint point = part.toUInt(&ok, 16);
        if (!ok || point <= 0x20 || point > 0x10ffff || point == 0xfffd || (point >= 0xd800 && point <= 0xdfff))
            return {};
        codes.append(char32_t(point));
    }
    if (codes.size() > 64) return {};
    return QString::fromUcs4(codes.data(), codes.size());
}

QString emojiLookup(QStringView sequence) {
    QStringList result;
    for (auto part : emojiId(emojiUnicode(sequence)).split(u'-')) {
        if (part != u"fe0e" && part != u"fe0f" && !part.isEmpty()) result.append(std::move(part));
    }
    return result.join(u'-');
}

QString emojiUserRoot() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/emoji"; }

QString emojiBlobPath(const QString& userRoot, EmojiStyle style, const QByteArray& digest) {
    if (!isPrivateEmojiStyle(style) || !validEmojiDigest(digest)) return {};
    return QDir(userRoot).filePath(emojiStyleKey(style) + "/blobs/" + QString::fromLatin1(digest) + ".png");
}

bool validEmojiDigest(const QByteArray& digest) {
    return digest.size() == 64 && std::ranges::all_of(digest, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

QByteArray emojiDigest(const QByteArray& bytes) { return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex(); }

QByteArray readEmojiBytes(const EmojiGraphic& graphic) {
    if (!graphic.bytes.isEmpty()) return graphic.bytes;
    if (graphic.embedded) return {};
    QFile file(emojiBlobPath(emojiUserRoot(), graphic.style, graphic.digest));
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxEmojiBytes) return {};
    auto bytes = file.readAll();
    return emojiDigest(bytes) == graphic.digest ? bytes : QByteArray{};
}

QSize emojiNativeSize(const QByteArray& bytes, EmojiFormat format) {
    if (bytes.isEmpty() || bytes.size() > maxEmojiBytes) return {};
    if (format == EmojiFormat::Svg) {
        const auto document = svgDocument(bytes);
        if (!safeSvg(document)) return {};
        const QSvgRenderer renderer(document);
        const auto size = renderer.defaultSize();
        return renderer.isValid() && supportedSize(size) ? size : QSize{};
    }
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "PNG");
    const auto size = reader.size();
    return supportedSize(size) ? size : QSize{};
}

QImage renderEmoji(const QByteArray& bytes, EmojiFormat format, QSize pixels) {
    if (format == EmojiFormat::Png) {
        if (!emojiNativeSize(bytes, format).isValid()) return {};
        auto result = QImage::fromData(bytes, "PNG");
        if (!pixels.isEmpty()) result = result.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        return result.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    }
    if (bytes.isEmpty() || bytes.size() > maxEmojiBytes) return {};
    const auto document = svgDocument(bytes);
    if (!safeSvg(document)) return {};
    QSvgRenderer renderer(document);
    if (!renderer.isValid()) return {};
    if (pixels.isEmpty()) pixels = renderer.defaultSize();
    if (!supportedSize(pixels)) return {};
    QImage image(pixels, QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) return {};
    image.fill(Qt::transparent);
    renderer.setAspectRatioMode(Qt::IgnoreAspectRatio);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(QPointF(), pixels));
    return image;
}
}
