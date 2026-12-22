#include "Renderer.hpp"
#include "Effects/Framebuffer.hpp"
#include <QOpenGLContext>
#include <QVector2D>
#include <QVector4D>
#include <bit>

namespace unform {
namespace {
constexpr char vertexShader[] = R"glsl(#version 450 core
layout(location = 0) in vec2 point;
layout(location = 1) in vec2 uv;
uniform vec2 axisX, axisY, origin, viewport;
out vec2 texcoord;
out vec2 screenPoint;
out vec2 localPoint;
void main() {
    screenPoint = origin + point.x * axisX + point.y * axisY;
    texcoord = uv;
    localPoint = point;
    gl_Position = vec4(screenPoint / viewport * vec2(2, -2) + vec2(-1, 1), 0, 1);
}
)glsl";

constexpr char fragmentShader[] = R"glsl(#version 450 core
in vec2 texcoord;
in vec2 screenPoint;
in vec2 localPoint;
layout(location = 0) out vec4 pixel;
uniform sampler2D bitmap;
uniform vec4 ink, strokeInk;
uniform int mode;
uniform float layerOpacity;
uniform vec2 origin, axisX, axisY;
uniform float checkerStep, gridStep, gridLine;
uniform int stopCount, gradientKind;
uniform vec2 gradientStart, gradientEnd, gradientSize;
uniform float stops[32];
uniform vec4 colors[32];
vec4 paintFill() {
    if (gradientKind == 0 || stopCount == 0) return ink;
    vec2 p = localPoint / gradientSize - gradientStart;
    vec2 d = gradientEnd - gradientStart;
    float t = gradientKind == 1 ? dot(p, d) / max(dot(d,d), 1e-8) : length(p) / max(length(d), .0001);
    if (t <= stops[0]) return colors[0] * ink.a;
    for (int i = 1; i < stopCount; ++i) {
        if (t <= stops[i])
            return mix(colors[i-1], colors[i], (t - stops[i-1]) / max(stops[i] - stops[i-1], 1e-8)) * ink.a;
    }
    return colors[stopCount-1] * ink.a;
}
void main() {
    if (mode == 4 || mode == 5) {
        vec4 fill = mode == 5 ? texture(bitmap, texcoord) * ink : paintFill();
        pixel = (strokeInk + fill * (1 - strokeInk.a)) * layerOpacity;
    } else if (mode == 1) {
        pixel = texture(bitmap, texcoord) * ink;
    } else if (mode == 2) {
        vec2 p = floor(screenPoint / checkerStep);
        float shade = mix(.29, .35, mod(p.x + p.y, 2));
        pixel = vec4(vec3(shade), 1);
    } else if (mode == 3) {
        vec2 gridPoint = (screenPoint - origin) / gridStep;
        vec2 distanceToLine = abs(fract(gridPoint + .5) - .5) * gridStep;
        float coverage = 1 - smoothstep(.2, gridLine, min(distanceToLine.x, distanceToLine.y));
        pixel = ink * coverage;
    } else if (mode == 6) {
        pixel = paintFill();
    } else {
        pixel = ink;
    }
}
)glsl";
}

bool Renderer::initialize(QString& error) {
    if (!initializeOpenGLFunctions()) {
        error = "An OpenGL 4.5 Core context is required. Check the graphics driver.";
        return false;
    }
    auto program = std::make_unique<QOpenGLShaderProgram>();
    if (!program->addShaderFromSourceCode(QOpenGLShader::Vertex, vertexShader)
        || !program->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentShader) || !program->link()) {
        error = program->log();
        return false;
    }
    program_ = std::move(program);
    device_ = QString::fromLatin1(reinterpret_cast<const char*>(glGetString(GL_RENDERER))) + " · OpenGL "
            + QString::fromLatin1(reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    GLint samples = 0;
    GLint renderbufferLimit = 0;
    GLint viewportLimits[2]{};
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &textureLimit_);
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &renderbufferLimit);
    glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewportLimits);
    glGetIntegerv(GL_MAX_SAMPLES, &samples);
    exportLimit_ = QSize(std::min({textureLimit_, renderbufferLimit, viewportLimits[0]}),
                         std::min({textureLimit_, renderbufferLimit, viewportLimits[1]}));
    samples_ = std::min(samples, 4);
    constexpr Vertex quad[]{{0, 0, 0, 0}, {1, 0, 1, 0}, {1, 1, 1, 1},
                            {0, 0, 0, 0}, {1, 1, 1, 1}, {0, 1, 0, 1}};
    allocate(quadVao_, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

void Renderer::allocate(GLuint& vao, GLuint& vbo) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, u)));
}

void Renderer::destroy(GpuObject& object) {
    glDeleteVertexArrays(1, &object.vao);
    glDeleteBuffers(1, &object.vbo);
    glDeleteTextures(1, &object.texture);
}

void Renderer::release() {
    if (!ready()) return;
    for (auto& object : objects_) destroy(object);
    for (auto& clip : clips_) destroy(clip.mesh);
    for (auto& texture : emojiTextures_) glDeleteTextures(1, &texture.id);
    emojiTextures_.clear();
    emojiTextureBytes_ = 0;
    objects_.clear();
    clips_.clear();
    glDeleteVertexArrays(1, &quadVao_);
    glDeleteBuffers(1, &quadVbo_);
    program_.reset();
}

void Renderer::start(QSize size, QColor background) {
    missingEmoji_.clear();
    renderedEmoji_.clear();
    ++frame_;
    glViewport(0, 0, size.width(), size.height());
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_DITHER);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    glEnable(GL_MULTISAMPLE);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    const auto alpha = background.alphaF();
    glClearColor(background.redF() * alpha, background.greenF() * alpha, background.blueF() * alpha, alpha);
    glClear(GL_COLOR_BUFFER_BIT);
    program_->bind();
    program_->setUniformValue("viewport", QVector2D(size.width(), size.height()));
    program_->setUniformValue("bitmap", 0);
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::finish() {
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    program_->release();
    pruneEmojiTextures();
}

void Renderer::affine(const QTransform& t) {
    program_->setUniformValue("axisX", QVector2D(t.m11(), t.m12()));
    program_->setUniformValue("axisY", QVector2D(t.m21(), t.m22()));
    program_->setUniformValue("origin", QVector2D(t.dx(), t.dy()));
}

void Renderer::color(QColor value, double opacity) {
    const float alpha = float(value.alphaF() * opacity);
    program_->setUniformValue("ink", QVector4D(value.redF() * alpha, value.greenF() * alpha, value.blueF() * alpha, alpha));
}

void Renderer::drawObject(const Object& object, const GpuObject& gpu, GLuint texture, bool clipped) {
    const bool raster = gpu.image && texture;
    const bool gradient = !raster && object.gradient.kind != FillKind::Solid && !object.gradient.stops.empty();
    const bool interior = (raster || gpu.fill) && (gradient || object.fill.alpha());
    const bool outline = gpu.stroke && object.stroke.alpha();
    const GLint strokeFirst = gpu.fill + gpu.image;
    const auto drawInterior = [&](double opacity, int mode) {
        color(gradient ? QColor(Qt::white) : object.fill, opacity);
        program_->setUniformValue("mode", mode == 0 && gradient ? 6 : mode + int(raster));
        if (raster) glBindTexture(GL_TEXTURE_2D, texture);
        glDrawArrays(GL_TRIANGLES, raster ? gpu.fill : 0, raster ? gpu.image : gpu.fill);
    };
    program_->setUniformValue("gradientKind", gradient ? int(object.gradient.kind) : 0);
    if (gradient) {
        std::array<QVector4D, 32> colors;
        std::array<GLfloat, 32> offsets{};
        const int count = int(std::min<size_t>(32, object.gradient.stops.size()));
        for (int i = 0; i < count; ++i) {
            const auto& stop = object.gradient.stops[i];
            const auto a = stop.color.alphaF();
            colors[i] = QVector4D(stop.color.redF() * a, stop.color.greenF() * a, stop.color.blueF() * a, a);
            offsets[i] = float(stop.offset);
        }
        program_->setUniformValue("stopCount", count);
        program_->setUniformValueArray("stops", offsets.data(), count, 1);
        program_->setUniformValueArray("colors", colors.data(), count);
        program_->setUniformValue("gradientStart", QVector2D(object.gradient.start));
        program_->setUniformValue("gradientEnd", QVector2D(object.gradient.end));
        program_->setUniformValue("gradientSize", QVector2D(object.source.size.width(), object.source.size.height()));
    }
    const auto drawStroke = [&] {
        color(object.stroke, object.opacity);
        program_->setUniformValue("mode", 0);
        glDrawArrays(GL_TRIANGLES, strokeFirst, gpu.stroke);
    };
    if (!(interior && outline && object.opacity < 1)) {
        if (interior) drawInterior(object.opacity, 0);
        if (outline) drawStroke();
        return;
    }

    // Keep fill, stroke and overlap disjoint per sample so opacity is applied once.
    glEnable(GL_STENCIL_TEST);
    const int clipBit = clipped ? 4 : 0;
    glStencilMask(3);
    glClearStencil(0);
    glClear(GL_STENCIL_BUFFER_BIT);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilFunc(clipped ? GL_EQUAL : GL_ALWAYS, clipBit | 1, clipBit);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    drawStroke();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilFunc(GL_EQUAL, clipBit, clipBit | 3);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    drawInterior(object.opacity, 0);

    glStencilFunc(GL_EQUAL, clipBit | 1, clipBit | 3);
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    const auto a = object.stroke.alphaF();
    program_->setUniformValue("strokeInk",
        QVector4D(object.stroke.redF() * a, object.stroke.greenF() * a, object.stroke.blueF() * a, a));
    program_->setUniformValue("layerOpacity", float(object.opacity));
    drawInterior(1, 4);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    drawStroke();
    glDisable(GL_STENCIL_TEST);
}

void Renderer::updateMesh(GpuObject& target, std::shared_ptr<const Geometry> source) {
    if (target.geometry == source) return;
    target.geometry = std::move(source);
    const auto& mesh = *target.geometry;
    target.fill = GLsizei(mesh.fill.size());
    target.image = GLsizei(mesh.image.size());
    target.stroke = GLsizei(mesh.stroke.size());
    if (!target.vao) allocate(target.vao, target.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, target.vbo);
    const auto bytes = [](size_t count) { return GLsizeiptr(count) * sizeof(Vertex); };
    size_t emojiCount = 0;
    for (const auto& glyph : mesh.emoji) emojiCount += glyph.vertices.size();
    glBufferData(GL_ARRAY_BUFFER, bytes(target.fill + target.image + target.stroke + emojiCount), nullptr, GL_DYNAMIC_DRAW);
    if (target.fill) glBufferSubData(GL_ARRAY_BUFFER, 0, bytes(target.fill), mesh.fill.data());
    if (target.image) glBufferSubData(GL_ARRAY_BUFFER, bytes(target.fill), bytes(target.image), mesh.image.data());
    if (target.stroke) glBufferSubData(GL_ARRAY_BUFFER, bytes(target.fill + target.image), bytes(target.stroke), mesh.stroke.data());
    auto offset = bytes(target.fill + target.image + target.stroke);
    for (const auto& glyph : mesh.emoji) {
        const auto length = bytes(glyph.vertices.size());
        glBufferSubData(GL_ARRAY_BUFFER, offset, length, glyph.vertices.data());
        offset += length;
    }
}

void Renderer::drawTextEmoji(const Object& object, const GpuObject& gpu, const QTransform& toPixels, bool clipped) {
    if (gpu.geometry->emoji.empty()) return;
    if (clipped) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_EQUAL, 4, 4);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    }
    GLint first = gpu.fill + gpu.image + gpu.stroke;
    const auto& artwork = object.source.typography.appleArtwork;
    for (const auto& glyph : gpu.geometry->emoji) {
        const auto graphic = artwork.constFind(glyph.key);
        const auto texture = graphic == artwork.constEnd() ? 0 : emojiTexture(graphic.value(), glyph.bounds, toPixels);
        if (texture) {
            renderedEmoji_.insert(EmojiStyle::Apple);
            affine(toPixels);
            color(Qt::white, object.opacity);
            program_->setUniformValue("mode", 1);
            glBindVertexArray(gpu.vao);
            glBindTexture(GL_TEXTURE_2D, texture);
            glDrawArrays(GL_TRIANGLES, first, GLsizei(glyph.vertices.size()));
        } else {
            const auto label = object.name + " (Apple " + glyph.key.toUpper() + ")";
            if (missingEmoji_.size() < 12 && !missingEmoji_.contains(label)) missingEmoji_.append(label);
            missingEmoji(glyph.bounds, toPixels, object.opacity);
        }
        first += GLint(glyph.vertices.size());
    }
}

void Renderer::updateTexture(GpuObject& target, const QImage& image, bool nearest) {
    if (image.isNull() || (target.imageKey == image.cacheKey() && target.nearest == nearest)) return;
    if (!target.texture) glGenTextures(1, &target.texture);
    glBindTexture(GL_TEXTURE_2D, target.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, nearest ? GL_NEAREST : GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, nearest ? GL_NEAREST : GL_LINEAR);
    target.nearest = nearest;
    if (target.imageKey == image.cacheKey()) return;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    auto pixels = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    if (pixels.width() > textureLimit_ || pixels.height() > textureLimit_)
        pixels = pixels.scaled(QSize(textureLimit_, textureLimit_), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    uploadPixels(pixels);
    target.imageKey = image.cacheKey();
}

void Renderer::uploadPixels(const QImage& pixels) {
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pixels.width(), pixels.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.constBits());
    glGenerateMipmap(GL_TEXTURE_2D);
}

GLuint Renderer::emojiTexture(const EmojiGraphic& graphic, QRectF bounds, const QTransform& toPixels) {
    const int limit = std::min(textureLimit_, 8192);
    const auto bucket = [limit](double px) {
        return std::min(limit, int(std::bit_ceil(unsigned(std::ceil(std::clamp(px, 64., double(limit)))))));
    };
    QSize pixels;
    if (graphic.format == EmojiFormat::Svg) {
        pixels = QSize(bucket(bounds.width() * length({toPixels.m11(), toPixels.m12()})),
                       bucket(bounds.height() * length({toPixels.m21(), toPixels.m22()})));
    }
    const auto key = graphic.digest + ':' + QByteArray::number(pixels.width()) + '/' + QByteArray::number(pixels.height());
    if (auto match = emojiTextures_.find(key); match != emojiTextures_.end()) {
        match->used = frame_;
        return match->id;
    }
    const auto bytes = readEmojiBytes(graphic);
    auto image = renderEmoji(bytes, graphic.format, pixels);
    if (image.isNull()) return 0;
    if (image.width() > limit || image.height() > limit)
        image = image.scaled(QSize(limit, limit), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    uploadPixels(image);
    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &texture);
        return 0;
    }
    const auto cost = image.sizeInBytes() * 4 / 3;
    emojiTextures_.insert(key, {texture, frame_, cost});
    emojiTextureBytes_ += cost;
    return texture;
}

void Renderer::pruneEmojiTextures() {
    constexpr qsizetype budget = 256ll * 1024 * 1024;
    for (auto it = emojiTextures_.begin(); it != emojiTextures_.end();) {
        if (frame_ - it->used > 120 || (emojiTextureBytes_ > budget && it->used != frame_)) {
            emojiTextureBytes_ -= it->bytes;
            glDeleteTextures(1, &it->id);
            it = emojiTextures_.erase(it);
        } else ++it;
    }
}

void Renderer::missingEmoji(QRectF bounds, const QTransform& toPixels, double opacity) {
    if (exporting_ || bounds.isEmpty()) return;
    const auto base = QTransform::fromScale(bounds.width(), bounds.height())
                    * QTransform::fromTranslate(bounds.x(), bounds.y()) * toPixels;
    program_->setUniformValue("mode", 0);
    glBindVertexArray(quadVao_);
    color(QColor("#705a82"), opacity * .42);
    affine(base);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    color(QColor("#cba8e7"), opacity);
    for (double angle : {-45., 45.}) {
        QTransform mark;
        mark.translate(.5, .5).rotate(angle).translate(-.32, -.018).scale(.64, .036);
        affine(mark * base);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
}

void Renderer::scene(const Scene& sceneData, const QTransform& view, QRectF canvas, ObjectId isolation) {
    QSet<ObjectId> live;
    QSet<ObjectId> usedMasks;
    QHash<ObjectId, std::vector<const Object*>> children;
    QSet<ObjectId> maskSources;
    for (const auto& object : sceneData.objects) {
        live.insert(object.id);
        children[object.parent].push_back(&object);
        if (!object.mask.isNull()) maskSources.insert(object.mask);
    }
    const auto draw = [&](auto&& recurse, ObjectId parent, const QTransform& transform, double opacity, bool clipped) -> void {
        for (const auto* item : children.value(parent)) {
            if (!item->visible || item->opacity <= 0 || (maskSources.contains(item->id) && isolation != item->id)) continue;
            const auto world = boundedAffine(item->transform.matrix() * transform);
            const bool insideIsolation = isolation.isNull() || isolation == item->id || sceneData.descendsFrom(*item, isolation);
            const bool hasMask = clipped || !item->mask.isNull();
            if (item->source.shape == Shape::Group) {
                recurse(recurse, item->id, world, opacity * item->opacity, hasMask);
                continue;
            }
            if (!insideIsolation) continue;
            auto& gpu = objects_[item->id];
            updateMesh(gpu, geometry_.get(sceneData, *item));
            updateTexture(gpu, item->source.image, item->source.nearest);
            if (hasMask) {
                usedMasks.insert(item->id);
                auto& clip = clips_[item->id];
                const auto area = geometry_.maskArea(sceneData, *item, canvas);
                if (!clip.mesh.geometry || clip.area != area) {
                    clip.area = area;
                    auto mesh = std::make_shared<Geometry>();
                    mesh->fill = tessellate(area);
                    updateMesh(clip.mesh, std::move(mesh));
                }
                glEnable(GL_STENCIL_TEST);
                glStencilMask(4);
                glClearStencil(0);
                glClear(GL_STENCIL_BUFFER_BIT);
                glStencilFunc(GL_ALWAYS, 4, 4);
                glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
                glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                affine(view);
                glBindVertexArray(clip.mesh.vao);
                program_->setUniformValue("mode", 0);
                glDrawArrays(GL_TRIANGLES, 0, clip.mesh.fill);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glStencilFunc(GL_EQUAL, 4, 4);
                glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
            }
            const auto toPixels = world * view;
            GLuint texture = gpu.texture;
            if (item->source.shape == Shape::Emoji) {
                texture = emojiTexture(item->source.emoji, gpu.geometry->bounds, toPixels);
                if (texture) renderedEmoji_.insert(item->source.emoji.style);
                else {
                    if (missingEmoji_.size() < 12 && !missingEmoji_.contains(item->name)) missingEmoji_.append(item->name);
                    missingEmoji(gpu.geometry->bounds, toPixels, item->opacity * opacity);
                }
            }
            affine(toPixels);
            glBindVertexArray(gpu.vao);
            auto styled = *item;
            styled.opacity *= opacity;
            drawObject(styled, gpu, texture, hasMask);
            drawTextEmoji(styled, gpu, toPixels, hasMask);
            glDisable(GL_STENCIL_TEST);
        }
    };
    if (const auto* isolated = sceneData.find(isolation)) {
        bool clipped = false;
        double opacity = 1;
        for (auto parent = sceneData.find(isolated->parent); parent; parent = sceneData.find(parent->parent)) {
            clipped |= !parent->mask.isNull();
            opacity *= parent->opacity;
        }
        draw(draw, isolated->parent, sceneData.parentMatrix(*isolated), opacity, clipped);
    } else draw(draw, {}, {}, 1, false);
    geometry_.prune(live);
    for (auto it = objects_.begin(); it != objects_.end();) {
        if (!live.contains(it.key())) {
            destroy(it.value());
            it = objects_.erase(it);
        } else ++it;
    }
    for (auto it = clips_.begin(); it != clips_.end();) {
        if (!usedMasks.contains(it.key())) {
            destroy(it->mesh);
            it = clips_.erase(it);
        } else ++it;
    }
}

void Renderer::preview(const Document& document, const Camera& camera, QSize size, double dpr, bool grid, ObjectId isolation) {
    start(size, QColor("#151519"));
    const auto view = camera.matrix() * QTransform::fromScale(dpr, dpr);
    const QRectF screenDocument = view.mapRect(QRectF(QPointF(), document.size));
    const QRect clip = screenDocument.toAlignedRect().intersected(QRect(QPoint(), size));
    const auto paper = QTransform::fromScale(document.size.width(), document.size.height()) * view;
    affine(paper);
    glBindVertexArray(quadVao_);
    if (document.transparent) {
        program_->setUniformValue("mode", 2);
        program_->setUniformValue("checkerStep", float(10 * dpr));
    } else {
        QColor background = document.background;
        background.setAlpha(255);
        color(background, 1);
        program_->setUniformValue("mode", 0);
    }
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEnable(GL_SCISSOR_TEST);
    glScissor(clip.x(), size.height() - (clip.y() + clip.height()), clip.width(), clip.height());
    scene(document.scene, view, QRectF(QPointF(), document.size), isolation);
    const float gridStep = float(document.grid * camera.zoom * dpr);
    if (grid && gridStep >= 6 * dpr) {
        affine(paper);
        color(QColor(119, 106, 170, 90), 1);
        program_->setUniformValue("mode", 3);
        program_->setUniformValue("gridStep", gridStep);
        program_->setUniformValue("gridLine", float(std::max(.7, dpr)));
        glBindVertexArray(quadVao_);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    finish();
}

QImage Renderer::exportImage(const Document& document, QSize size, bool transparent, QString& error) {
    error.clear();
    if (size.isEmpty() || size.width() > exportLimit_.width() || size.height() > exportLimit_.height()) {
        error = QString("The GPU framebuffer limit is %1 × %2 pixels.").arg(exportLimit_.width()).arg(exportLimit_.height());
        return {};
    }
    const auto previous = QOpenGLContext::currentContext()->defaultFramebufferObject();
    QImage result;
    exporting_ = true;
    while (glGetError() != GL_NO_ERROR) {}
    {
        Framebuffer target(size, samples_);
        if (target.bind()) {
            QColor background = document.background;
            background.setAlpha(transparent ? 0 : 255);
            start(size, background);
            scene(document.scene, QTransform::fromScale(double(size.width()) / document.size.width(),
                                                        double(size.height()) / document.size.height()),
                  QRectF(QPointF(), document.size));
            finish();
            if (missingEmoji_.isEmpty()) result = target.read(*this);
            else error = "Emoji artwork is unavailable for: " + missingEmoji_.join(", ")
                       + ". Import the original collection or replace those emoji before exporting.";
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, previous);
    exporting_ = false;
    if (result.isNull() && error.isEmpty()) error = "Unable to allocate or read the export framebuffer. Try a smaller output size.";
    if (!result.isNull() && !renderedEmoji_.isEmpty()) {
        QStringList credits;
        for (int i = 0; i <= int(EmojiStyle::Samsung); ++i)
            if (renderedEmoji_.contains(EmojiStyle(i))) credits.append(emojiAttribution(EmojiStyle(i)));
        result.setText("Description", "Emoji artwork used in a rendered composition. Placement and geometry may be adapted.");
        result.setText("Attribution", credits.join(u'\n'));
    }
    return result;
}
}
