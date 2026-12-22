#pragma once

#include "Scene/Scene.hpp"

namespace unform {
struct Document {
    static constexpr int maxDimension = 32768;
    QString name = "Untitled";
    QSize size{1080, 1080};
    QColor background{"#eeece6"};
    bool transparent = false;
    int grid = 16;
    std::vector<double> guidesX, guidesY;
    Scene scene;
};

Document sampleDocument();
}
