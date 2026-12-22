#pragma once

#include "Document/Document.hpp"
#include <optional>

namespace unform {
QByteArray encodeProject(const Document& document);
std::optional<Document> decodeProject(const QByteArray& bytes, QString& error);
bool saveProject(const QString& path, const Document& document, QString& error);
std::optional<Document> loadProject(const QString& path, QString& error);
}
