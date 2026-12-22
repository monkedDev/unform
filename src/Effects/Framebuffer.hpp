#pragma once

#include <QImage>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions_4_5_Core>
#include <memory>

namespace unform {
class Framebuffer {
public:
    Framebuffer(QSize size, int samples);
    bool bind();
    QImage read(QOpenGLFunctions_4_5_Core& gl);

private:
    QSize size_;
    std::unique_ptr<QOpenGLFramebufferObject> multisampled_;
    QOpenGLFramebufferObject resolved_;
};
}
