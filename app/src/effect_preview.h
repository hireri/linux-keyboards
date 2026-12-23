// Software LUT / blurred lightmap builder and real-time effect preview renderer.
#pragma once

#include "keyboard_device.h"

#include <QImage>
#include <QStringList>
#include <array>
#include <vector>

namespace g70 {

struct PreviewKeyPos {
    int slot = 0;
    double nx = 0.0;
    double ny = 0.0;
};

struct EffectPreviewParams {
    PreviewKind kind = PreviewKind::Solid;
    Rgb color{10, 132, 255};
    int speed = 3;
    int direction = 0;
    bool colorful = false;
    double elapsedSec = 0.0;
    double triggerX = 0.5;
    double triggerY = 0.5;
    double triggerTime = -10.0;
    int triggerKeyIdx = 0;
    bool wantArtOutputs = true;
};

struct EffectPreviewFrame {
    QImage lut;
    QImage lightmap;
    QStringList hexColors;
};

bool isAnimatedPreviewKind(PreviewKind kind);

QImage buildSlotLut(const std::vector<int> &keySlots, const std::vector<Rgb> &keyColors);

QImage buildBlurredLightmap(const QImage &lut,
                            const std::vector<int> &keySlots,
                            const std::vector<std::array<double, 4>> &keyRects);

EffectPreviewFrame renderEffectPreviewFrame(const EffectPreviewParams &params,
                                            const std::vector<PreviewKeyPos> &keyPos,
                                            const std::vector<int> &keySlots,
                                            const std::vector<std::array<double, 4>> &keyRects,
                                            const std::vector<KeySpec> &layout);

}  // namespace g70
