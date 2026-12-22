#pragma once

#include "Graphic.hpp"
#include <QCache>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <array>

namespace unform {
struct EmojiEntry {
    QString id, category, name, russian, keywords;
    QString base;
    QList<int> tones;
};

struct EmojiImport {
    int count = 0;
    int skipped = 0;
    QString error;
};

class EmojiCatalog {
public:
    explicit EmojiCatalog(QString builtins = {}, QString userRoot = {});
    void load();
    void reload(EmojiStyle style);
    const QList<EmojiEntry>& entries() const { return entries_; }
    const EmojiEntry* entry(QStringView id) const;
    QStringList categories() const;
    bool contains(EmojiStyle style, QStringView id);
    bool installed(EmojiStyle style);
    QString tone(EmojiStyle style, QStringView id, int value);
    QStringList variants(EmojiStyle style, QStringView id);
    QList<QString> find(EmojiStyle style, QStringView query, const QString& category,
                        const QStringList& subset = {}, int tone = 0);
    std::optional<EmojiGraphic> graphic(EmojiStyle style, QStringView id);
    QImage thumbnail(EmojiStyle style, QStringView id);
    static EmojiImport importPng(EmojiStyle style, const QString& directory, const QString& userRoot, bool embed);
    static QString normalizedSearch(QStringView text);

private:
    const QJsonObject& index(EmojiStyle style);
    void addExtras(const QJsonObject& index);
    QByteArray asset(EmojiStyle style, const QString& key, EmojiFormat& format, bool& embed, QByteArray& digest);
    QString builtins_, userRoot_;
    bool loaded_ = false;
    QList<EmojiEntry> entries_;
    QHash<QString, qsizetype> row_;
    QHash<QString, QStringList> variants_;
    std::array<std::optional<QJsonObject>, 5> indexes_;
    QCache<QString, QImage> thumbs_{240};
};
}
