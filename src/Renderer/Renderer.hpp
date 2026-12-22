#pragma once

#include "Document/Document.hpp"
#include "Geometry/Geometry.hpp"
#include <QOpenGLFunctions_4_5_Core>
#include <QOpenGLShaderProgram>

namespace unform {
class Renderer : protected QOpenGLFunctions_4_5_Core {
public:
    explicit Renderer(GeometryCache& geometry) : geometry_(geometry) {}
    bool initialize(QString& error);
    void release();
    bool ready() const { return bool(program_); }
    QString device() const { return device_; }
    int textureLimit() const { return textureLimit_; }
    void preview(const Document& document, const Camera& camera, QSize pixels, double dpr, bool grid, ObjectId isolation = {});
    QImage exportImage(const Document& document, QSize size, bool transparent, QString& error);

private:
    struct GpuObject {
        std::shared_ptr<const Geometry> geometry;
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint texture = 0;
        qint64 imageKey = 0;
        GLsizei fill = 0;
        GLsizei stroke = 0;
        GLsizei image = 0;
        bool nearest = false;
    };

    void start(QSize size, QColor background);
    void finish();
    void affine(const QTransform& transform);
    void color(QColor value, double opacity);
    void drawObject(const Object& object, const GpuObject& gpu, GLuint texture, bool clipped);
    void drawTextEmoji(const Object& object, const GpuObject& gpu, const QTransform& toPixels, bool clipped);
    void scene(const Scene& scene, const QTransform& view, QRectF canvas, ObjectId isolation = {});
    void updateMesh(GpuObject& target, std::shared_ptr<const Geometry> source);
    void updateTexture(GpuObject& target, const QImage& image, bool nearest);
    void uploadPixels(const QImage& pixels);
    GLuint emojiTexture(const EmojiGraphic& graphic, QRectF bounds, const QTransform& toPixels);
    void missingEmoji(QRectF bounds, const QTransform& toPixels, double opacity);
    void pruneEmojiTextures();
    void allocate(GLuint& vao, GLuint& vbo);
    void destroy(GpuObject& object);

    GeometryCache& geometry_;
    QHash<ObjectId, GpuObject> objects_;
    struct Clip { QPainterPath area; GpuObject mesh; };
    QHash<ObjectId, Clip> clips_;
    struct EmojiTexture { GLuint id = 0; quint64 used = 0; qsizetype bytes = 0; };
    QHash<QByteArray, EmojiTexture> emojiTextures_;
    QStringList missingEmoji_;
    QSet<EmojiStyle> renderedEmoji_;
    quint64 frame_ = 0;
    qsizetype emojiTextureBytes_ = 0;
    bool exporting_ = false;
    std::unique_ptr<QOpenGLShaderProgram> program_;
    GLuint quadVao_ = 0;
    GLuint quadVbo_ = 0;
    int samples_ = 0;
    int textureLimit_ = 0;
    QSize exportLimit_;
    QString device_;
};
}
