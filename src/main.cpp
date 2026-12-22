#include "UI/MainWindow.hpp"
#include "UI/Theme.hpp"
#include <QSurfaceFormat>

int main(int argc, char** argv) {
    QCoreApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(4, 5);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setSamples(4);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    app.setOrganizationName("unform");
    app.setApplicationName("unform");
    app.setApplicationVersion(QStringLiteral(UNFORM_VERSION));
    unform::applyTheme(app);
    const auto arguments = app.arguments();
    unform::MainWindow window(arguments.size() == 1);
    if (arguments.size() > 1) window.openProject(arguments.at(1));
    window.show();
    return app.exec();
}
