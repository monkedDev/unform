#pragma once

#include <QByteArray>
#include <QImage>
#include <QStringList>
#include <optional>

namespace unform {
enum class EmojiStyle { Noto, Twemoji, OpenMoji, Apple, Samsung };
enum class EmojiFormat { Svg, Png };

struct EmojiGraphic {
    QString sequence;
    EmojiStyle style = EmojiStyle::Noto;
    EmojiFormat format = EmojiFormat::Svg;
    QByteArray digest;
    QSize nativeSize;
    bool embedded = true;
    QByteArray bytes;
};

inline constexpr qsizetype maxEmojiBytes = 20 * 1024 * 1024;
QString emojiStyleName(EmojiStyle style);
QString emojiStyleKey(EmojiStyle style);
QString emojiAttribution(EmojiStyle style);
std::optional<EmojiStyle> emojiStyleFromKey(const QString& key);
bool isPrivateEmojiStyle(EmojiStyle style);
QString emojiId(QStringView unicode);
QString emojiUnicode(QStringView sequence);
QString emojiLookup(QStringView sequence);
QString emojiUserRoot();
QString emojiBlobPath(const QString& userRoot, EmojiStyle style, const QByteArray& digest);
bool validEmojiDigest(const QByteArray& digest);
QByteArray emojiDigest(const QByteArray& bytes);
QByteArray readEmojiBytes(const EmojiGraphic& graphic);
QSize emojiNativeSize(const QByteArray& bytes, EmojiFormat format);
QImage renderEmoji(const QByteArray& bytes, EmojiFormat format, QSize pixels = {});
}
