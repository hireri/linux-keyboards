#include "effect_preview.h"

#include <QColor>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace g70 {

namespace {

inline double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

inline QColor hsvColor(double h, double s, double v) {
    h = std::fmod(h, 1.0);
    if (h < 0.0) h += 1.0;
    return QColor::fromHsvF(float(h), float(clamp01(s)), float(clamp01(v)));
}

inline QColor scaleColor(const Rgb &c, double k) {
    k = clamp01(k);
    return QColor(int(std::round(c.r * k)), int(std::round(c.g * k)), int(std::round(c.b * k)));
}

inline double hash01(int i) {
    uint32_t x = uint32_t(i) * 2654435761u;
    x ^= x >> 13;
    x *= 1274126177u;
    return double(x & 0xFFFFu) / 65535.0;
}

}  // namespace

bool isAnimatedPreviewKind(PreviewKind kind) {
    switch (kind) {
    case PreviewKind::None:
    case PreviewKind::Off:
    case PreviewKind::Solid:
    case PreviewKind::AlphasMods:
    case PreviewKind::GradientUD:
    case PreviewKind::GradientLR:
        return false;
    default:
        return true;
    }
}

QImage buildSlotLut(const std::vector<int> &keySlots, const std::vector<Rgb> &keyColors) {
    QImage lut(kSlots, 1, QImage::Format_RGBA8888);
    lut.fill(Qt::black);
    const size_t n = std::min(keySlots.size(), keyColors.size());
    for (size_t i = 0; i < n; ++i) {
        const int slot = keySlots[i];
        if (slot > 0 && slot < kSlots) {
            const Rgb &c = keyColors[i];
            lut.setPixelColor(slot, 0, QColor(c.r, c.g, c.b));
        }
    }
    return lut;
}

QImage buildBlurredLightmap(const QImage &lut,
                            const std::vector<int> &keySlots,
                            const std::vector<std::array<double, 4>> &keyRects) {
    constexpr int W = 160, H = 64;
    thread_local std::vector<float> buf;
    thread_local std::vector<float> tmp;
    buf.assign(size_t(W * H * 3), 0.0f);
    tmp.resize(size_t(W * H * 3));

    const size_t count = std::min(keySlots.size(), keyRects.size());
    for (size_t i = 0; i < count; ++i) {
        const int slot = keySlots[i];
        if (slot <= 0 || slot >= lut.width()) continue;
        const QColor c = lut.pixelColor(slot, 0);
        if (c.red() == 0 && c.green() == 0 && c.blue() == 0) continue;
        const float r = c.red() / 255.0f, g = c.green() / 255.0f, b = c.blue() / 255.0f;
        const auto &rc = keyRects[i];
        const int x0 = std::clamp(int(std::floor(rc[0] * W)) - 1, 0, W - 1);
        const int y0 = std::clamp(int(std::floor(rc[1] * H)) - 1, 0, H - 1);
        const int x1 = std::clamp(int(std::ceil((rc[0] + rc[2]) * W)) + 1, 0, W);
        const int y1 = std::clamp(int(std::ceil((rc[1] + rc[3]) * H)) + 1, 0, H);
        for (int y = y0; y < y1; ++y) {
            float *row = buf.data() + size_t(y * W * 3);
            for (int x = x0; x < x1; ++x) {
                row[x * 3 + 0] = std::max(row[x * 3 + 0], r);
                row[x * 3 + 1] = std::max(row[x * 3 + 1], g);
                row[x * 3 + 2] = std::max(row[x * 3 + 2], b);
            }
        }
    }

    auto boxBlur = [&](int rad) {
        const float inv = 1.0f / float(2 * rad + 1);
        for (int y = 0; y < H; ++y) {
            const float *src = buf.data() + size_t(y * W * 3);
            float *dst = tmp.data() + size_t(y * W * 3);
            for (int x = 0; x < W; ++x) {
                float sr = 0, sg = 0, sb = 0;
                for (int k = -rad; k <= rad; ++k) {
                    const int xx = std::clamp(x + k, 0, W - 1);
                    sr += src[xx * 3 + 0];
                    sg += src[xx * 3 + 1];
                    sb += src[xx * 3 + 2];
                }
                dst[x * 3 + 0] = sr * inv;
                dst[x * 3 + 1] = sg * inv;
                dst[x * 3 + 2] = sb * inv;
            }
        }
        for (int x = 0; x < W; ++x) {
            for (int y = 0; y < H; ++y) {
                float sr = 0, sg = 0, sb = 0;
                for (int k = -rad; k <= rad; ++k) {
                    const int yy = std::clamp(y + k, 0, H - 1);
                    const float *p = tmp.data() + size_t((yy * W + x) * 3);
                    sr += p[0]; sg += p[1]; sb += p[2];
                }
                float *dst = buf.data() + size_t((y * W + x) * 3);
                dst[0] = sr * inv;
                dst[1] = sg * inv;
                dst[2] = sb * inv;
            }
        }
    };

    boxBlur(3);
    boxBlur(3);

    QImage out(W, H, QImage::Format_RGBA8888);
    for (int y = 0; y < H; ++y) {
        uchar *line = out.scanLine(y);
        const float *src = buf.data() + size_t(y * W * 3);
        for (int x = 0; x < W; ++x) {
            line[x * 4 + 0] = uchar(std::clamp(src[x * 3 + 0] * 255.0f, 0.0f, 255.0f));
            line[x * 4 + 1] = uchar(std::clamp(src[x * 3 + 1] * 255.0f, 0.0f, 255.0f));
            line[x * 4 + 2] = uchar(std::clamp(src[x * 3 + 2] * 255.0f, 0.0f, 255.0f));
            line[x * 4 + 3] = 255;
        }
    }
    return out;
}

EffectPreviewFrame renderEffectPreviewFrame(const EffectPreviewParams &params,
                                            const std::vector<PreviewKeyPos> &keyPos,
                                            const std::vector<int> &keySlots,
                                            const std::vector<std::array<double, 4>> &keyRects,
                                            const std::vector<KeySpec> &layout) {
    constexpr double kTwoPi = 6.283185307179586;
    const double tRaw = params.elapsedSec;
    const double rate = 0.35 + params.speed * 0.36;
    const double t = tRaw * rate;

    double dx = -1.0, dy = 0.0;
    if (params.direction == 1) { dx = 1.0; dy = 0.0; }
    else if (params.direction == 2) { dx = 0.0; dy = -1.0; }
    else if (params.direction == 3) { dx = 0.0; dy = 1.0; }

    double trigAge = (tRaw - params.triggerTime) * rate;
    double tx = params.triggerX, ty = params.triggerY;
    int tIdx = params.triggerKeyIdx;
    if (trigAge > 2.4 && !keyPos.empty()) {
        const int beat = int(std::floor(t / 1.4));
        tIdx = int(std::floor(hash01(beat + 17) * keyPos.size())) % int(keyPos.size());
        tx = keyPos[size_t(tIdx)].nx;
        ty = keyPos[size_t(tIdx)].ny;
        trigAge = std::fmod(t, 1.4);
    }

    QImage img(kSlots, 1, QImage::Format_RGBA8888);
    img.fill(Qt::black);
    QStringList hexList;
    if (!params.wantArtOutputs) hexList.reserve(int(keyPos.size()));

    auto pickColor = [&](double hue, double intensity) -> QColor {
        if (params.colorful) return hsvColor(hue, 0.92, clamp01(intensity));
        return scaleColor(params.color, intensity);
    };

    for (size_t i = 0; i < keyPos.size(); ++i) {
        const auto &kp = keyPos[i];
        const double x = kp.nx, y = kp.ny;
        const double proj = x * dx + y * dy;
        QColor col = Qt::black;

        switch (params.kind) {
        case PreviewKind::Off:
            col = Qt::black;
            break;
        case PreviewKind::None:
        case PreviewKind::Solid:
            col = params.colorful ? hsvColor(x * 0.85 + y * 0.15, 0.9, 1.0) : scaleColor(params.color, 1.0);
            break;
        case PreviewKind::AlphasMods: {
            const bool isMod = (i < layout.size() && (layout[i].w > 1.15 || x < 0.12 || x > 0.86 || y < 0.15));
            const QColor base = scaleColor(params.color, 1.0);
            col = isMod ? hsvColor(base.hsvHueF() + 0.12, std::max(0.5, double(base.hsvSaturationF())), 0.95) : base;
            break;
        }
        case PreviewKind::GradientUD: {
            const QColor base = scaleColor(params.color, 1.0);
            col = hsvColor(base.hsvHueF() + y * 0.25, std::max(0.55, double(base.hsvSaturationF())), 1.0);
            break;
        }
        case PreviewKind::GradientLR: {
            const QColor base = scaleColor(params.color, 1.0);
            col = hsvColor(base.hsvHueF() + x * 0.30, std::max(0.55, double(base.hsvSaturationF())), 1.0);
            break;
        }
        case PreviewKind::ReactiveKey: {
            const double dist = std::hypot((x - tx) * 2.2, y - ty);
            const double k = (int(i) == tIdx ? 1.0 : std::exp(-dist * 9.0) * 0.35) * std::exp(-trigAge * 2.1);
            col = pickColor(hash01(tIdx) + 0.15, k);
            break;
        }
        case PreviewKind::ReactiveFadeOff: {
            const double dist = std::hypot((x - tx) * 2.2, y - ty);
            const double dip = (int(i) == tIdx ? 1.0 : std::exp(-dist * 10.0) * 0.3) * std::exp(-trigAge * 2.1);
            col = pickColor(x * 0.7 + t * 0.05, 1.0 - dip);
            break;
        }
        case PreviewKind::Twinkle: {
            const double ph = hash01(int(i) + 3) * kTwoPi;
            const double spd = 1.6 + hash01(int(i) + 91) * 2.2;
            const double tw = std::pow(0.5 + 0.5 * std::sin(t * spd + ph), 5.0);
            col = pickColor(hash01(int(i) + 41) + t * 0.08, 0.10 + 0.90 * tw);
            break;
        }
        case PreviewKind::Rain: {
            const double colSeed = hash01(int(std::round(x * 18.0)) + 11);
            const double fall = std::fmod(y - t * (0.55 + colSeed * 0.45) + colSeed * 3.7, 1.0);
            const double f = fall < 0.0 ? fall + 1.0 : fall;
            col = pickColor(colSeed + t * 0.06, std::pow(1.0 - f, 3.2));
            break;
        }
        case PreviewKind::RainbowWave:
            col = hsvColor(x * 0.85 - t * 0.22 + y * 0.18, 0.92, 1.0);
            break;
        case PreviewKind::Breathing: {
            const double b = 0.08 + 0.92 * (0.5 - 0.5 * std::cos(t * 1.45));
            const double cycle = std::floor(t * 1.45 / kTwoPi) * 0.19;
            col = pickColor(cycle, b);
            break;
        }
        case PreviewKind::SpectrumCycle:
            col = hsvColor(t * 0.12, 0.92, 1.0);
            break;
        case PreviewKind::RippleOut: {
            const double r = std::hypot((x - 0.5) * 1.6, y - 0.5);
            const double w = 0.5 + 0.5 * std::sin((r * 1.9 - t * 0.75) * kTwoPi);
            col = params.colorful ? hsvColor(r * 0.9 - t * 0.32, 0.92, 0.35 + 0.65 * w)
                                  : scaleColor(params.color, 0.12 + 0.88 * std::pow(w, 1.6));
            break;
        }
        case PreviewKind::ScrollingWave: {
            const double wave = 0.5 + 0.5 * std::sin((proj * 1.2 - t * 0.65) * kTwoPi);
            col = params.colorful ? hsvColor(proj * 0.7 - t * 0.30, 0.92, 0.45 + 0.55 * wave)
                                  : scaleColor(params.color, 0.12 + 0.88 * wave);
            break;
        }
        case PreviewKind::Marquee: {
            const double p = std::fmod(proj - t * 0.55, 1.0);
            const double f = p < 0.0 ? p + 1.0 : p;
            col = pickColor(proj * 0.8 - t * 0.25, 0.08 + 0.92 * std::pow(std::sin(f * 3.14159265), 2.2));
            break;
        }
        case PreviewKind::Pinwheel: {
            const double ang = std::atan2(y - 0.5, (x - 0.5) * 1.5) / kTwoPi + 0.5;
            const double sweep = 0.5 + 0.5 * std::cos((ang - t * 0.35) * kTwoPi);
            col = params.colorful ? hsvColor(ang - t * 0.32, 0.92, 0.55 + 0.45 * sweep)
                                  : scaleColor(params.color, 0.10 + 0.90 * std::pow(sweep, 1.8));
            break;
        }
        case PreviewKind::ReactiveRing: {
            const double r = std::hypot((x - tx) * 1.7, y - ty);
            const double ring = std::exp(-std::pow((r - trigAge * 0.85) * 7.5, 2.0)) * std::exp(-trigAge * 0.9);
            col = pickColor(r * 0.8 + hash01(tIdx), ring);
            break;
        }
        case PreviewKind::ReactiveRowBeam: {
            const double rowMatch = std::exp(-std::pow((y - ty) * 14.0, 2.0));
            const double beam = std::exp(-std::pow((std::abs(x - tx) - trigAge * 0.95) * 9.0, 2.0));
            col = pickColor(std::abs(x - tx) * 0.6 + hash01(tIdx), rowMatch * beam * std::exp(-trigAge * 0.6));
            break;
        }
        case PreviewKind::ReactiveRipple: {
            const double r = std::hypot((x - tx) * 1.7, y - ty);
            const double env = std::exp(-std::abs(r - trigAge * 0.65) * 4.5) * std::exp(-trigAge * 0.75);
            const double rip = 0.5 + 0.5 * std::cos((r * 5.0 - trigAge * 4.0) * kTwoPi);
            col = pickColor(r * 0.7 - trigAge * 0.4 + hash01(tIdx), env * (0.35 + 0.65 * rip));
            break;
        }
        case PreviewKind::DiagonalWave: {
            const double v = x * 0.75 + y * 0.45 - t * 0.32;
            const double w = 0.5 + 0.5 * std::sin(v * kTwoPi);
            col = params.colorful ? hsvColor(v, 0.88, 0.55 + 0.45 * w) : scaleColor(params.color, 0.18 + 0.82 * w);
            break;
        }
        case PreviewKind::CenterPulse: {
            const double dist = std::abs(y - 0.5) * 2.0;
            const double pulse = 0.5 + 0.5 * std::sin(t * 2.4 - dist * 2.6);
            col = pickColor(0.55 - dist * 0.25 + t * 0.08, 0.10 + 0.90 * std::pow(pulse, 2.0));
            break;
        }
        case PreviewKind::DiagonalBand: {
            const double diag = (x + y * 0.65) * (params.direction == 0 ? -1.0 : 1.0);
            const double p = std::fmod(diag - t * 0.55, 1.0);
            const double f = p < 0.0 ? p + 1.0 : p;
            col = pickColor(diag * 0.6 + t * 0.12, 0.10 + 0.90 * std::exp(-std::pow((f - 0.5) * 4.5, 2.0)));
            break;
        }
        case PreviewKind::Scanner: {
            const double pos = 0.5 + 0.48 * std::sin(t * 1.85);
            col = pickColor(pos * 0.8 + t * 0.1, 0.06 + 0.94 * std::exp(-std::pow((x - pos) * 6.5, 2.0)));
            break;
        }
        }

        if (kp.slot > 0 && kp.slot < kSlots) img.setPixelColor(kp.slot, 0, col);
        if (!params.wantArtOutputs) hexList << col.name();
    }

    EffectPreviewFrame frame;
    if (params.wantArtOutputs) {
        frame.lut = std::move(img);
        frame.lightmap = buildBlurredLightmap(frame.lut, keySlots, keyRects);
    } else {
        frame.hexColors = std::move(hexList);
    }
    return frame;
}

}  // namespace g70
