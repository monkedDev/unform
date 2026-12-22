#include "Catalog.hpp"
#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>

namespace unform {
namespace {
QByteArray readFile(const QString& path, qint64 limit) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > limit) return {};
    return file.readAll();
}

bool writeFile(const QString& path, const QByteArray& bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QString filenameId(QString name) {
    static const QRegularExpression hex(R"(^(?:emoji[-_]?u?|u\+?|0x)?[0-9a-f]{2,6}(?:[-_ +](?:u\+?|0x)?[0-9a-f]{2,6})*$)",
                                        QRegularExpression::CaseInsensitiveOption);
    if (hex.match(name).hasMatch()) {
        static const QRegularExpression prefix(R"(emoji[-_]?u?|u\+?|0x)", QRegularExpression::CaseInsensitiveOption);
        name.remove(prefix);
        name.replace(u'_', u'-').replace(u' ', u'-').replace(u'+', u'-');
        return emojiLookup(name);
    }
    const auto codes = name.toUcs4();
    if (std::ranges::none_of(codes, [](char32_t cp) { return cp >= 0x2000; })) return {};
    return emojiLookup(emojiId(name));
}

QString baseOf(QStringView seq, QList<int>& tones) {
    QStringList nodes;
    for (const auto& code : emojiLookup(seq).split(u'-')) {
        const auto value = code.toUInt(nullptr, 16);
        if (value >= 0x1f3fb && value <= 0x1f3ff) tones.append(int(value - 0x1f3fa));
        else nodes.append(code);
    }
    auto key = nodes.join(u'-');
    static const QHash<QString, QString> aliases{
        {"1faf1-200d-1faf2", "1f91d"},
        {"1f469-200d-1f91d-200d-1f469", "1f46d"},
        {"1f469-200d-1f91d-200d-1f468", "1f46b"},
        {"1f468-200d-1f91d-200d-1f468", "1f46c"},
        {"1f9d1-200d-2764-200d-1f9d1", "1f491"},
        {"1f9d1-200d-2764-200d-1f48b-200d-1f9d1", "1f48f"},
    };
    if (!tones.isEmpty()) key = aliases.value(key, key);
    return key;
}
}

EmojiCatalog::EmojiCatalog(QString builtins, QString userRoot)
    : builtins_(builtins.isEmpty() ? QCoreApplication::applicationDirPath() + "/emoji" : std::move(builtins)),
      userRoot_(userRoot.isEmpty() ? emojiUserRoot() : std::move(userRoot)) {}

QString EmojiCatalog::normalizedSearch(QStringView text) {
    static const QRegularExpression separators(QStringLiteral(R"([^\p{L}\p{N}]+)"), QRegularExpression::UseUnicodePropertiesOption);
    return text.toString().normalized(QString::NormalizationForm_KC).toCaseFolded()
        .replace(u'ё', u'е').replace(separators, " ").simplified();
}

void EmojiCatalog::load() {
    if (loaded_) return;
    loaded_ = true;
    const auto values = QJsonDocument::fromJson(readFile(builtins_ + "/catalog.json", 8 * 1024 * 1024)).array();
    entries_.reserve(values.size());
    for (const auto& value : values) {
        const auto list = value.toArray();
        if (list.size() != 6) continue;
        EmojiEntry item;
        item.id = list[0].toString();
        item.category = list[1].toString();
        item.name = list[2].toString();
        item.russian = list[3].toString();
        item.keywords = normalizedSearch(item.name + " " + item.russian + " " + list[4].toString()
                                         + " " + list[5].toString() + " " + item.category);
        item.base = baseOf(item.id, item.tones);
        row_.insert(emojiLookup(item.id), entries_.size());
        if (!item.tones.isEmpty()) variants_[item.base].append(item.id);
        entries_.append(std::move(item));
    }
}

void EmojiCatalog::reload(EmojiStyle style) {
    indexes_[size_t(style)].reset();
    thumbs_.clear();
    index(style);
}

const QJsonObject& EmojiCatalog::index(EmojiStyle style) {
    load();
    auto& value = indexes_[size_t(style)];
    if (!value) {
        value.emplace();
        if (style == EmojiStyle::Apple) {
            const auto path = userRoot_ + "/apple/index.json";
            value = QJsonDocument::fromJson(readFile(path, 8 * 1024 * 1024)).object();
            addExtras(*value);
        }
    }
    return *value;
}

void EmojiCatalog::addExtras(const QJsonObject& index) {
    for (auto it = index.begin(); it != index.end(); ++it) {
        if (row_.contains(it.key()) || emojiUnicode(it.key()).isEmpty()) continue;
        EmojiEntry item;
        item.id = it.key();
        item.category = "Imported";
        item.name = it.key().toUpper();
        item.keywords = normalizedSearch(item.name);
        item.base = baseOf(item.id, item.tones);
        row_.insert(it.key(), entries_.size());
        if (!item.tones.isEmpty()) variants_[item.base].append(item.id);
        entries_.append(std::move(item));
    }
}

const EmojiEntry* EmojiCatalog::entry(QStringView id) const {
    const auto row = row_.value(emojiLookup(id), -1);
    return row >= 0 ? &entries_[row] : nullptr;
}

QStringList EmojiCatalog::categories() const {
    QStringList result;
    for (const auto& row : entries_) if (!result.contains(row.category)) result.append(row.category);
    return result;
}

bool EmojiCatalog::contains(EmojiStyle style, QStringView id) { return index(style).contains(emojiLookup(id)); }
bool EmojiCatalog::installed(EmojiStyle style) { return !index(style).isEmpty(); }

QStringList EmojiCatalog::variants(EmojiStyle style, QStringView id) {
    const auto& available = index(style);
    const auto* row = entry(id);
    const auto base = row ? row->base : emojiLookup(id);
    QStringList result;
    const auto* entry = this->entry(base);
    if (available.contains(base)) result.append(entry ? entry->id : base);
    for (const auto& variant : variants_.value(base)) if (available.contains(emojiLookup(variant))) result.append(variant);
    return result;
}

QString EmojiCatalog::tone(EmojiStyle style, QStringView id, int value) {
    if (value == 0) return id.toString();
    for (const auto& variant : variants(style, id)) {
        const auto* row = entry(variant);
        if (!row || row->tones.isEmpty()) continue;
        if (std::ranges::all_of(row->tones, [value](int t) { return t == value; })) return variant;
    }
    return id.toString();
}

QList<QString> EmojiCatalog::find(EmojiStyle style, QStringView query, const QString& category, const QStringList& subset, int selectedTone) {
    const auto& assets = index(style);
    const auto exact = emojiLookup(emojiId(query.trimmed()));
    const auto textualId = emojiLookup(query.trimmed());
    const auto words = normalizedSearch(query).split(u' ', Qt::SkipEmptyParts);
    QList<QString> result;
    const auto accepts = [&](const EmojiEntry& row) {
        const auto key = emojiLookup(row.id);
        if (!assets.contains(key) || (!category.isEmpty() && category != row.category)) return false;
        if (query.isEmpty()) return true;
        if (exact == key || textualId == key) return true;
        return !words.empty() && std::ranges::all_of(words, [&](const auto& token) { return row.keywords.contains(token); });
    };
    if (!subset.empty()) {
        for (const auto& id : subset) if (const auto* row = entry(id); row && accepts(*row)) result.append(row->id);
        return result;
    }
    QSet<QString> seen;
    for (const auto& row : entries_) {
        if (!accepts(row)) continue;
        const auto lookup = emojiLookup(row.id);
        const bool direct = exact == lookup || textualId == lookup;
        const auto* base = entry(row.base);
        if (!row.tones.isEmpty() && base && !direct && accepts(*base)) continue;
        const auto id = direct ? row.id : tone(style, row.id, selectedTone);
        if (!seen.contains(id)) { seen.insert(id); result.append(id); }
    }
    return result;
}

QByteArray EmojiCatalog::asset(EmojiStyle style, const QString& key, EmojiFormat& format, bool& embed, QByteArray& digest) {
    if (style != EmojiStyle::Apple) return {};
    const auto entry = index(style).value(key).toObject();
    embed = entry["embed"].toBool();
    digest = entry["digest"].toString().toLatin1();
    format = EmojiFormat::Png;
    auto bytes = readFile(emojiBlobPath(userRoot_, style, digest), maxEmojiBytes);
    return !bytes.isEmpty() && emojiDigest(bytes) == digest ? bytes : QByteArray{};
}

std::optional<EmojiGraphic> EmojiCatalog::graphic(EmojiStyle style, QStringView id) {
    EmojiGraphic graphic;
    graphic.style = style;
    const auto lookup = emojiLookup(id);
    graphic.bytes = asset(style, lookup, graphic.format, graphic.embedded, graphic.digest);
    graphic.nativeSize = emojiNativeSize(graphic.bytes, graphic.format);
    if (!graphic.nativeSize.isValid()) return std::nullopt;
    const auto* item = entry(id);
    graphic.sequence = item ? item->id : id.toString();
    if (graphic.digest.isEmpty()) graphic.digest = emojiDigest(graphic.bytes);
    if (!graphic.embedded) graphic.bytes.clear();
    return graphic;
}

QImage EmojiCatalog::thumbnail(EmojiStyle style, QStringView id) {
    const auto sequence = emojiLookup(id);
    const auto key = emojiStyleKey(style) + "/" + sequence;
    if (auto* image = thumbs_.object(key)) return *image;
    EmojiFormat format = EmojiFormat::Svg;
    bool embed = true;
    QByteArray digest;
    const auto bytes = asset(style, sequence, format, embed, digest);
    const auto size = emojiNativeSize(bytes, format);
    const auto image = size.isValid() ? renderEmoji(bytes, format, size.scaled(96, 96, Qt::KeepAspectRatio)) : QImage{};
    thumbs_.insert(key, new QImage(image));
    return image;
}

EmojiImport EmojiCatalog::importPng(EmojiStyle style, const QString& directory, const QString& userRoot, bool embed) {
    EmojiImport result;
    if (style != EmojiStyle::Apple) {
        result.error = "The text catalog accepts an Apple PNG collection.";
        return result;
    }
    const auto path = QDir(userRoot).filePath(emojiStyleKey(style));
    if (!QDir().mkpath(path + "/blobs")) {
        result.error = "Could not create the local emoji library.";
        return result;
    }
    QJsonObject assets;
    QDirIterator entries(directory, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        entries.next();
        const auto info = entries.fileInfo();
        if (info.suffix().compare("png", Qt::CaseInsensitive) != 0) continue;
        const auto id = filenameId(info.completeBaseName());
        const auto bytes = readFile(info.filePath(), maxEmojiBytes);
        if (id.isEmpty() || assets.contains(id) || !emojiNativeSize(bytes, EmojiFormat::Png).isValid()
            || QImage::fromData(bytes, "PNG").isNull()) {
            ++result.skipped;
            continue;
        }
        const auto digest = emojiDigest(bytes);
        const auto blob = emojiBlobPath(userRoot, style, digest);
        const auto installed = readFile(blob, maxEmojiBytes);
        if (installed != bytes && !writeFile(blob, bytes)) {
            result.error = "Could not write an image to the local emoji library.";
            return result;
        }
        assets.insert(id, QJsonObject{{"digest", QString::fromLatin1(digest)}, {"embed", embed}});
    }
    if (assets.isEmpty()) result.error = "No PNGs named with Unicode emoji identifiers were found.";
    else if (!writeFile(path + "/index.json", QJsonDocument(assets).toJson(QJsonDocument::Compact)))
        result.error = "Could not activate the imported emoji collection.";
    else result.count = int(assets.size());
    return result;
}
}
