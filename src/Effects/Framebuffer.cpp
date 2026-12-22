#include "Framebuffer.hpp"

namespace unform {
namespace {
QOpenGLFramebufferObjectFormat format(int samples, bool stencil) {
    QOpenGLFramebufferObjectFormat result;
    result.setInternalTextureFormat(GL_RGBA8);
    result.setSamples(samples);
    if (stencil) result.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
    return result;
}
}

Framebuffer::Framebuffer(QSize size, int samples) : size_(size), resolved_(size, format(0, samples == 0)) {
    if (samples > 0) multisampled_ = std::make_unique<QOpenGLFramebufferObject>(size, format(samples, true));
}

bool Framebuffer::bind() {
    return resolved_.isValid() && (!multisampled_ ? resolved_.bind() : multisampled_->isValid() && multisampled_->bind());
}

QImage Framebuffer::read(QOpenGLFunctions_4_5_Core& gl) {
    if (multisampled_)
        QOpenGLFramebufferObject::blitFramebuffer(&resolved_, multisampled_.get(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (!resolved_.bind()) return {};
    QImage image(size_, QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) return {};
    gl.glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl.glReadPixels(0, 0, size_.width(), size_.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
    if (gl.glGetError() != GL_NO_ERROR) return {};
    return image.mirrored(false, true);
}
}
