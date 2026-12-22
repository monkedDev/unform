#pragma once

#include "Scene/Scene.hpp"
#include <QHash>
#include <QSet>
#include <memory>
#include <mutex>
#include <optional>

namespace unform {
struct Vertex {
    float x, y, u, v;
};

struct Geometry {
    struct InlineEmoji {
        QString key;
        std::vector<Vertex> vertices;
        QRectF bounds;
    };
    std::vector<Vertex> fill;
    std::vector<Vertex> stroke;
    std::vector<Vertex> image;
    std::vector<InlineEmoji> emoji;
    QPainterPath fillPath;
    QPainterPath strokePath;
    QPainterPath emojiPath;
    QRectF bounds;
};

QPainterPath sourcePath(const Source& source);
std::vector<Vertex> tessellate(const QPainterPath& path);
Geometry buildGeometry(const Object& object);

class GeometryCache {
public:
    std::shared_ptr<const Geometry> get(const Object& object);
    std::shared_ptr<const Geometry> get(const Scene& scene, const Object& object);
    QRectF worldBounds(const Scene& scene, const Object& object);
    QPainterPath worldArea(const Scene& scene, const Object& object);
    QPainterPath maskArea(const Scene& scene, const Object& object, const QRectF& canvas);
    std::vector<QPainterPath> divideParts(const Scene& scene, const Object& object);
    void setDraft(QSet<ObjectId> draft) { draft_ = std::move(draft); }
    void setBackground(bool enabled) { background_ = enabled; }
    bool hasPending() const;
    void prune(const QSet<ObjectId>& live);

private:
    struct Entry {
        Source source;
        std::vector<Modifier> modifiers;
        double strokeWidth = 0;
        StrokeStyle strokeStyle;
        WarpGrid warp;
        std::vector<DeformSpace> spaces;
        bool draft = false;
        std::shared_ptr<const Geometry> geometry;
    };
    struct BooleanCache {
        struct Job { std::mutex mutex; std::optional<Outline> result; };
        std::vector<QPainterPath> inputs;
        BooleanOp op = BooleanOp::Union;
        Outline result;
        std::shared_ptr<Job> pending;
    };
    struct MaskCache {
        QRectF canvas;
        std::vector<std::pair<QPainterPath, bool>> inputs;
        QPainterPath result;
    };
    std::shared_ptr<const Geometry> getLocal(const Scene* scene, const Object& object, bool inherited);
    QHash<ObjectId, BooleanCache> booleans_;
    QHash<ObjectId, MaskCache> masks_;
    QHash<ObjectId, Entry> entries_;
    QSet<ObjectId> draft_;
    bool background_ = false;
};
}
