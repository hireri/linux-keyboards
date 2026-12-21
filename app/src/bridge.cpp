#include "bridge.h"

#include <QColor>
#include <QMetaObject>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace {

template <typename Fn>
void onMain(Bridge *self, Fn fn) {
    QMetaObject::invokeMethod(self, std::move(fn), Qt::QueuedConnection);
}

inline double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

inline QColor hsvColor(double h, double s, double v) {
    h = std::fmod(h, 1.0);
    if (h < 0.0) h += 1.0;
    return QColor::fromHsvF(float(h), float(clamp01(s)), float(clamp01(v)));
}

inline QColor scaleColor(const g70::Rgb &c, double k) {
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

LutProvider::LutProvider(Bridge *bridge) : QQuickImageProvider(QQuickImageProvider::Image), bridge_(bridge) {}

QImage LutProvider::requestImage(const QString &id, QSize *size, const QSize &) {
    const QString base = id.section(QLatin1Char('?'), 0, 0);
    QImage img;
    if (base == QLatin1String("lutprev")) img = bridge_->lutPrevImage();
    else if (base == QLatin1String("preview")) img = bridge_->previewLutImage();
    else if (base == QLatin1String("lightmap")) img = bridge_->lightmapImage();
    else if (base == QLatin1String("lightmapprev")) img = bridge_->lightmapPrevImage();
    else if (base == QLatin1String("previewlightmap")) img = bridge_->previewLightmapImage();
    else img = bridge_->lutImage();
    if (size) *size = img.size();
    return img;
}

Bridge::Bridge(QObject *parent)
    : QObject(parent),
      galaxy70_(std::make_unique<g70::Galaxy70Backend>()),
      via_(std::make_unique<g70::ViaBackend>()) {
    // Default to Galaxy 70 offline layout until probe() discovers a connected board
    activateBackend(galaxy70_.get());

    previewClock_.start();
    previewTimer_.setInterval(33);
    connect(&previewTimer_, &QTimer::timeout, this, &Bridge::renderEffectFrame);

    thread_ = std::thread(&Bridge::workerLoop, this);
}

Bridge::~Bridge() {
    previewTimer_.stop();
    {
        std::lock_guard<std::mutex> lk(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void Bridge::activateBackend(g70::KeyboardBackend *backend) {
    active_ = backend;
    info_ = active_->info();
    artPack_ = g70::ArtPack::resolve(info_.id);

    const auto &L = active_->layout();
    double maxX = 1.0, maxY = 1.0;
    for (const auto &k : L) {
        maxX = std::max(maxX, k.x + k.w);
        maxY = std::max(maxY, k.y + k.h);
    }

    keySlots_.clear();
    keyPos_.clear();
    keyRects_.clear();
    keySlots_.reserve(L.size());
    keyPos_.reserve(L.size());
    keyRects_.reserve(L.size());

    for (const auto &k : L) {
        keySlots_.push_back(k.slot);
        keyPos_.push_back({k.slot, clamp01((k.x + k.w * 0.5) / maxX), clamp01((k.y + k.h * 0.5) / maxY)});
        auto it = artPack_.keyRects.find(k.slot);
        if (it != artPack_.keyRects.end()) {
            keyRects_.push_back(it->second);
        } else {
            keyRects_.push_back({k.x / maxX, k.y / maxY, k.w / maxX, k.h / maxY});
        }
    }

    keyColors_ = active_->defaultPerKeyColors();
    rebuildLut();
    lutPrev_ = lut_;
    lightmapPrev_ = lightmap_;
    previewLut_ = QImage(g70::kSlots, 1, QImage::Format_RGBA8888);
    previewLut_.fill(Qt::black);
    previewLightmap_ = buildLightmap(previewLut_);
    previewColors_ = QStringList(int(L.size()), QStringLiteral("#000000"));

    emit deviceChanged();
    emit colorsReset(colors());
}

// --------------------------------------------------------------------------- state helpers
void Bridge::snapshotPrev() {
    lutPrev_ = lut_;
    lightmapPrev_ = lightmap_;
    ++lutPrevVersion_;
    emit lutPrevChanged();
}

void Bridge::rebuildLut() {
    lut_ = QImage(g70::kSlots, 1, QImage::Format_RGBA8888);
    lut_.fill(Qt::black);
    const size_t n = std::min(keySlots_.size(), keyColors_.size());
    for (size_t i = 0; i < n; ++i) {
        const int slot = keySlots_[i];
        if (slot > 0 && slot < g70::kSlots) {
            const g70::Rgb &c = keyColors_[i];
            lut_.setPixelColor(slot, 0, QColor(c.r, c.g, c.b));
        }
    }
    lightmap_ = buildLightmap(lut_);
    ++lutVersion_;
    emit lutChanged();
}

// Builds a smooth 160x64 optical lightmap from key rectangles + a 2-pass separable box blur.
QImage Bridge::buildLightmap(const QImage &lut) const {
    constexpr int W = 160, H = 64;
    std::vector<float> buf(size_t(W * H * 3), 0.0f);
    std::vector<float> tmp(size_t(W * H * 3), 0.0f);

    const size_t count = std::min(keySlots_.size(), keyRects_.size());
    for (size_t i = 0; i < count; ++i) {
        const int slot = keySlots_[i];
        if (slot <= 0 || slot >= lut.width()) continue;
        const QColor c = lut.pixelColor(slot, 0);
        if (c.red() == 0 && c.green() == 0 && c.blue() == 0) continue;
        const float r = c.red() / 255.0f, g = c.green() / 255.0f, b = c.blue() / 255.0f;
        const auto &rc = keyRects_[i];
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

QVariantList Bridge::keyRects() const {
    QVariantList out;
    for (const auto &r : keyRects_) {
        QVariantList q;
        q << r[0] << r[1] << r[2] << r[3];
        out << QVariant(q);
    }
    return out;
}

QString Bridge::hexOf(g70::Rgb c) const {
    return QStringLiteral("#%1%2%3")
        .arg(c.r, 2, 16, QLatin1Char('0'))
        .arg(c.g, 2, 16, QLatin1Char('0'))
        .arg(c.b, 2, 16, QLatin1Char('0'));
}

bool Bridge::fromHex(const QString &hex, g70::Rgb &out) const {
    QString s = hex.trimmed();
    if (s.startsWith(QLatin1Char('#'))) s.remove(0, 1);
    if (s.size() == 3) {
        const QChar a = s[0], b = s[1], c = s[2];
        s = QString() + a + a + b + b + c + c;
    }
    if (s.size() != 6) return false;
    bool ok = false;
    uint v = s.toUInt(&ok, 16);
    if (!ok) return false;
    out = {uint8_t((v >> 16) & 0xFF), uint8_t((v >> 8) & 0xFF), uint8_t(v & 0xFF)};
    return true;
}

QStringList Bridge::colors() const {
    QStringList out;
    out.reserve(int(keyColors_.size()));
    for (const auto &c : keyColors_) out << hexOf(c);
    return out;
}

QVariantList Bridge::layout() const {
    QVariantList out;
    if (!active_) return out;
    for (const auto &k : active_->layout()) {
        QVariantMap m;
        m.insert(QStringLiteral("label"), QString::fromStdString(k.label));
        m.insert(QStringLiteral("slot"), k.slot);
        m.insert(QStringLiteral("row"), k.row);
        m.insert(QStringLiteral("col"), k.col);
        m.insert(QStringLiteral("x"), k.x);
        m.insert(QStringLiteral("y"), k.y);
        m.insert(QStringLiteral("w"), k.w);
        m.insert(QStringLiteral("h"), k.h);
        out << m;
    }
    return out;
}

QVariantList Bridge::effects() const {
    QVariantList out;
    if (!active_) return out;
    for (const auto &e : active_->effects()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), e.id);
        m.insert(QStringLiteral("name"), QString::fromStdString(e.name));
        m.insert(QStringLiteral("isOff"), e.isOff);
        m.insert(QStringLiteral("alwaysRainbow"), e.alwaysRainbow);
        m.insert(QStringLiteral("usesSpeed"), e.usesSpeed);
        m.insert(QStringLiteral("usesDirection"), e.usesDirection);
        m.insert(QStringLiteral("isReactive"), e.isReactive);
        out << m;
    }
    return out;
}

QVariantList Bridge::commonKeycodes() const {
    QVariantList out;
    for (const auto &kv : g70::ViaBackend::commonKeycodes()) {
        QVariantMap m;
        m.insert(QStringLiteral("code"), int(kv.first));
        m.insert(QStringLiteral("label"), QString::fromStdString(kv.second));
        out << m;
    }
    return out;
}

// --------------------------------------------------------------------------- commands
void Bridge::refresh() {
    submit(QStringLiteral("probe"), [this]() -> QString {
        g70::KeyboardBackend *chosen = nullptr;
        if (galaxy70_->probe()) chosen = galaxy70_.get();
        else if (via_->probe()) chosen = via_.get();

        if (!chosen) {
            onMain(this, [this] {
                info_ = galaxy70_->info();
                emit transportChanged(QStringLiteral("none"), -1);
                emit deviceChanged();
            });
            return QStringLiteral("Keyboard not found");
        }

        const g70::DeviceInfo inf = chosen->info();
        onMain(this, [this, chosen, inf] {
            if (active_ != chosen || info_.id != inf.id) activateBackend(chosen);
            else info_ = inf;
            emit transportChanged(QString::fromStdString(inf.transport), inf.battery);
            emit deviceChanged();
        });
        if (inf.transport == "dongle") {
            return inf.battery >= 0
                ? QStringLiteral("Connected over 2.4 GHz · Battery %1%").arg(inf.battery)
                : QStringLiteral("Connected over 2.4 GHz");
        }
        return QStringLiteral("Connected over USB");
    });
}

void Bridge::readBattery() {
    submit(QStringLiteral("battery"), [this]() -> QString {
        if (!active_) return QStringLiteral("Keyboard not found");
        const int b = active_->readBattery();
        const auto inf = active_->info();
        onMain(this, [this, inf, b] {
            info_ = inf;
            emit transportChanged(QString::fromStdString(inf.transport), b);
        });
        return b >= 0 ? QStringLiteral("Battery %1%").arg(b) : QStringLiteral("No battery reply");
    });
}

void Bridge::setColor(int index, const QString &hex) {
    if (index < 0 || size_t(index) >= keyColors_.size()) return;
    g70::Rgb rgb;
    if (!fromHex(hex, rgb)) return;
    auto &cur = keyColors_[size_t(index)];
    if (cur.r == rgb.r && cur.g == rgb.g && cur.b == rgb.b) return;
    snapshotPrev();
    cur = rgb;
    rebuildLut();
    emit colorChanged(index, hexOf(rgb));
}

void Bridge::fillAll(const QString &hex) {
    g70::Rgb rgb;
    if (!fromHex(hex, rgb)) return;
    snapshotPrev();
    std::fill(keyColors_.begin(), keyColors_.end(), rgb);
    rebuildLut();
    emit colorsReset(colors());
}

void Bridge::applyPerKey(int brightness) {
    const auto cols = keyColors_;
    auto *dev = active_;
    submit(QStringLiteral("table"), [dev, cols, brightness]() -> QString {
        if (!dev) throw g70::DeviceError("Keyboard not found");
        dev->applyPerKey(cols, brightness);
        return QStringLiteral("Per-key lighting applied");
    });
}

void Bridge::applyEffect(int effect, const QString &hexColor, int brightness, int speed,
                         int direction, bool colorful) {
    g70::Rgb rgb{255, 255, 255};
    fromHex(hexColor, rgb);
    auto *dev = active_;
    submit(QStringLiteral("effect"), [=]() -> QString {
        if (!dev) throw g70::DeviceError("Keyboard not found");
        dev->applyEffect(effect, rgb, brightness, speed, direction, colorful);
        return QStringLiteral("Effect applied");
    });
}

void Bridge::readKeys() {
    auto *dev = active_;
    submit(QStringLiteral("read"), [this, dev]() -> QString {
        if (!dev) throw g70::DeviceError("Keyboard not found");
        const auto cols = dev->readPerKey();
        onMain(this, [this, cols] {
            if (cols.size() != keyColors_.size()) return;
            snapshotPrev();
            keyColors_ = cols;
            rebuildLut();
            emit colorsReset(colors());
        });
        return QStringLiteral("Loaded per-key lighting from keyboard");
    });
}

void Bridge::readKeymapLayer(int layer) {
    auto *dev = active_;
    submit(QStringLiteral("keymap"), [this, dev, layer]() -> QString {
        if (!dev) throw g70::DeviceError("Keyboard not found");
        const auto codes = dev->readKeymapLayer(layer);
        QStringList labels;
        labels.reserve(int(codes.size()));
        for (uint16_t kc : codes) {
            labels << QString::fromStdString(g70::ViaBackend::keycodeLabel(kc));
        }
        onMain(this, [this, layer, labels] { emit keymapLayerLoaded(layer, labels); });
        return QStringLiteral("Loaded layer %1").arg(layer);
    });
}

void Bridge::setKeycode(int layer, int keyIndex, int keycode) {
    if (!active_ || keyIndex < 0 || size_t(keyIndex) >= active_->layout().size()) return;
    const auto ks = active_->layout()[size_t(keyIndex)];
    auto *dev = active_;
    submit(QStringLiteral("setkey"), [this, dev, layer, ks, keycode]() -> QString {
        dev->setKeycode(layer, ks.row, ks.col, uint16_t(keycode));
        const auto codes = dev->readKeymapLayer(layer);
        QStringList labels;
        for (uint16_t kc : codes) labels << QString::fromStdString(g70::ViaBackend::keycodeLabel(kc));
        onMain(this, [this, layer, labels] { emit keymapLayerLoaded(layer, labels); });
        return QStringLiteral("Key updated");
    });
}

// --------------------------------------------------------------------------- live effect preview
void Bridge::setPreviewActive(bool active) {
    if (previewActive_ == active) return;
    previewActive_ = active;
    if (previewActive_) {
        renderEffectFrame();
        previewTimer_.start();
    } else {
        previewTimer_.stop();
    }
    emit previewActiveChanged();
}

void Bridge::setEffectPreview(int effect, const QString &hexColor, int speed, int direction, bool colorful) {
    previewEffect_ = effect;
    fromHex(hexColor, previewColor_);
    previewSpeed_ = std::clamp(speed, 0, 5);
    previewDirection_ = std::clamp(direction, 0, 3);
    previewColorful_ = colorful;
    if (previewActive_) renderEffectFrame();
}

void Bridge::triggerPreviewKey(int index) {
    if (index < 0 || size_t(index) >= keyPos_.size()) return;
    triggerKeyIdx_ = index;
    triggerX_ = keyPos_[size_t(index)].nx;
    triggerY_ = keyPos_[size_t(index)].ny;
    triggerTime_ = previewClock_.elapsed() / 1000.0;
    if (previewActive_) renderEffectFrame();
}

void Bridge::renderEffectFrame() {
    constexpr double kTwoPi = 6.283185307179586;
    const double tRaw = previewClock_.elapsed() / 1000.0;
    const double rate = 0.35 + previewSpeed_ * 0.36;
    const double t = tRaw * rate;

    double dx = -1.0, dy = 0.0;
    if (previewDirection_ == 1) { dx = 1.0; dy = 0.0; }
    else if (previewDirection_ == 2) { dx = 0.0; dy = -1.0; }
    else if (previewDirection_ == 3) { dx = 0.0; dy = 1.0; }

    double trigAge = (tRaw - triggerTime_) * rate;
    double tx = triggerX_, ty = triggerY_;
    int tIdx = triggerKeyIdx_;
    if (trigAge > 2.4 && !keyPos_.empty()) {
        const int beat = int(std::floor(t / 1.4));
        tIdx = int(std::floor(hash01(beat + 17) * keyPos_.size())) % int(keyPos_.size());
        tx = keyPos_[size_t(tIdx)].nx;
        ty = keyPos_[size_t(tIdx)].ny;
        trigAge = std::fmod(t, 1.4);
    }

    QImage img(g70::kSlots, 1, QImage::Format_RGBA8888);
    img.fill(Qt::black);
    QStringList hexList;
    if (!artPack_.valid) hexList.reserve(int(keyPos_.size()));

    auto pickColor = [&](double hue, double intensity) -> QColor {
        if (previewColorful_) return hsvColor(hue, 0.92, clamp01(intensity));
        return scaleColor(previewColor_, intensity);
    };

    for (size_t i = 0; i < keyPos_.size(); ++i) {
        const auto &kp = keyPos_[i];
        const double x = kp.nx, y = kp.ny;
        const double proj = x * dx + y * dy;
        QColor col = Qt::black;

        switch (previewEffect_) {
        case 0: col = Qt::black; break;
        case 1:
            col = previewColorful_ ? hsvColor(x * 0.85 + y * 0.15, 0.9, 1.0) : scaleColor(previewColor_, 1.0);
            break;
        case 2: {
            const double dist = std::hypot((x - tx) * 2.2, y - ty);
            const double k = (int(i) == tIdx ? 1.0 : std::exp(-dist * 9.0) * 0.35) * std::exp(-trigAge * 2.1);
            col = pickColor(hash01(tIdx) + 0.15, k);
            break;
        }
        case 3: {
            const double dist = std::hypot((x - tx) * 2.2, y - ty);
            const double dip = (int(i) == tIdx ? 1.0 : std::exp(-dist * 10.0) * 0.3) * std::exp(-trigAge * 2.1);
            col = pickColor(x * 0.7 + t * 0.05, 1.0 - dip);
            break;
        }
        case 4: {
            const double ph = hash01(int(i) + 3) * kTwoPi;
            const double spd = 1.6 + hash01(int(i) + 91) * 2.2;
            const double tw = std::pow(0.5 + 0.5 * std::sin(t * spd + ph), 5.0);
            col = pickColor(hash01(int(i) + 41) + t * 0.08, 0.10 + 0.90 * tw);
            break;
        }
        case 5: {
            const double colSeed = hash01(int(std::round(x * 18.0)) + 11);
            const double fall = std::fmod(y - t * (0.55 + colSeed * 0.45) + colSeed * 3.7, 1.0);
            const double f = fall < 0.0 ? fall + 1.0 : fall;
            col = pickColor(colSeed + t * 0.06, std::pow(1.0 - f, 3.2));
            break;
        }
        case 6:
            col = hsvColor(x * 0.85 - t * 0.22 + y * 0.18, 0.92, 1.0);
            break;
        case 7: {
            const double b = 0.08 + 0.92 * (0.5 - 0.5 * std::cos(t * 1.45));
            const double cycle = std::floor(t * 1.45 / kTwoPi) * 0.19;
            col = pickColor(cycle, b);
            break;
        }
        case 8:
            col = hsvColor(t * 0.12, 0.92, 1.0);
            break;
        case 9: {
            const double r = std::hypot((x - 0.5) * 1.6, y - 0.5);
            const double w = 0.5 + 0.5 * std::sin((r * 1.9 - t * 0.75) * kTwoPi);
            col = previewColorful_ ? hsvColor(r * 0.9 - t * 0.32, 0.92, 0.35 + 0.65 * w)
                                   : scaleColor(previewColor_, 0.12 + 0.88 * std::pow(w, 1.6));
            break;
        }
        case 10: {
            const double wave = 0.5 + 0.5 * std::sin((proj * 1.2 - t * 0.65) * kTwoPi);
            col = previewColorful_ ? hsvColor(proj * 0.7 - t * 0.30, 0.92, 0.45 + 0.55 * wave)
                                   : scaleColor(previewColor_, 0.12 + 0.88 * wave);
            break;
        }
        case 11: {
            const double p = std::fmod(proj - t * 0.55, 1.0);
            const double f = p < 0.0 ? p + 1.0 : p;
            col = pickColor(proj * 0.8 - t * 0.25, 0.08 + 0.92 * std::pow(std::sin(f * 3.14159265), 2.2));
            break;
        }
        case 12: {
            const double ang = std::atan2(y - 0.5, (x - 0.5) * 1.5) / kTwoPi + 0.5;
            const double sweep = 0.5 + 0.5 * std::cos((ang - t * 0.35) * kTwoPi);
            col = previewColorful_ ? hsvColor(ang - t * 0.32, 0.92, 0.55 + 0.45 * sweep)
                                   : scaleColor(previewColor_, 0.10 + 0.90 * std::pow(sweep, 1.8));
            break;
        }
        case 13: {
            const double r = std::hypot((x - tx) * 1.7, y - ty);
            const double ring = std::exp(-std::pow((r - trigAge * 0.85) * 7.5, 2.0)) * std::exp(-trigAge * 0.9);
            col = pickColor(r * 0.8 + hash01(tIdx), ring);
            break;
        }
        case 14: {
            const double rowMatch = std::exp(-std::pow((y - ty) * 14.0, 2.0));
            const double beam = std::exp(-std::pow((std::abs(x - tx) - trigAge * 0.95) * 9.0, 2.0));
            col = pickColor(std::abs(x - tx) * 0.6 + hash01(tIdx), rowMatch * beam * std::exp(-trigAge * 0.6));
            break;
        }
        case 15: {
            const double r = std::hypot((x - tx) * 1.7, y - ty);
            const double env = std::exp(-std::abs(r - trigAge * 0.65) * 4.5) * std::exp(-trigAge * 0.75);
            const double rip = 0.5 + 0.5 * std::cos((r * 5.0 - trigAge * 4.0) * kTwoPi);
            col = pickColor(r * 0.7 - trigAge * 0.4 + hash01(tIdx), env * (0.35 + 0.65 * rip));
            break;
        }
        case 16: {
            const double v = x * 0.75 + y * 0.45 - t * 0.32;
            const double w = 0.5 + 0.5 * std::sin(v * kTwoPi);
            col = previewColorful_ ? hsvColor(v, 0.88, 0.55 + 0.45 * w) : scaleColor(previewColor_, 0.18 + 0.82 * w);
            break;
        }
        case 17: {
            const double dist = std::abs(y - 0.5) * 2.0;
            const double pulse = 0.5 + 0.5 * std::sin(t * 2.4 - dist * 2.6);
            col = pickColor(0.55 - dist * 0.25 + t * 0.08, 0.10 + 0.90 * std::pow(pulse, 2.0));
            break;
        }
        case 18: {
            const double diag = (x + y * 0.65) * (previewDirection_ == 0 ? -1.0 : 1.0);
            const double p = std::fmod(diag - t * 0.55, 1.0);
            const double f = p < 0.0 ? p + 1.0 : p;
            col = pickColor(diag * 0.6 + t * 0.12, 0.10 + 0.90 * std::exp(-std::pow((f - 0.5) * 4.5, 2.0)));
            break;
        }
        case 19: {
            const double pos = 0.5 + 0.48 * std::sin(t * 1.85);
            col = pickColor(pos * 0.8 + t * 0.1, 0.06 + 0.94 * std::exp(-std::pow((x - pos) * 6.5, 2.0)));
            break;
        }
        default:
            col = scaleColor(previewColor_, 1.0);
            break;
        }

        if (kp.slot > 0 && kp.slot < g70::kSlots) img.setPixelColor(kp.slot, 0, col);
        if (!artPack_.valid) hexList << col.name();
    }

    if (artPack_.valid) {
        previewLut_ = img;
        previewLightmap_ = buildLightmap(previewLut_);
        ++previewLutVersion_;
        emit previewLutChanged();
    } else {
        previewColors_ = hexList;
        emit previewColorsChanged();
    }
}

// --------------------------------------------------------------------------- worker
void Bridge::submit(const QString &op, std::function<QString()> fn) {
    auto job = [this, op, fn = std::move(fn)] {
        bool ok = true;
        QString msg;
        try {
            msg = fn();
        } catch (const std::exception &e) {
            ok = false;
            msg = QString::fromUtf8(e.what());
        }
        onMain(this, [this, op, ok, msg] { emit jobDone(op, ok, msg); });
    };
    {
        std::lock_guard<std::mutex> lk(mu_);
        const bool wasIdle = jobs_.empty();
        jobs_.push_back(std::move(job));
        if (wasIdle) onMain(this, [this] { emit busyChanged(true); });
    }
    cv_.notify_one();
}

void Bridge::workerLoop() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lk(mu_);
            const bool woken = cv_.wait_for(lk, std::chrono::milliseconds(1500),
                                            [this] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            if (woken && !jobs_.empty()) {
                job = std::move(jobs_.front());
                jobs_.pop_front();
                if (jobs_.empty()) onMain(this, [this] { emit busyChanged(false); });
            }
        }
        if (job) job();
        else housekeeping();
    }
}

void Bridge::housekeeping() {
    using namespace std::chrono;
    g70::KeyboardBackend *found = nullptr;
    if (galaxy70_->probe()) found = galaxy70_.get();
    else if (via_->probe()) found = via_.get();

    const g70::DeviceInfo inf = found ? found->info() : galaxy70_->info();
    const bool changed = (inf.transport != lastTransport_) || (inf.id != lastDeviceId_);

    if (changed) {
        lastTransport_ = inf.transport;
        lastDeviceId_ = inf.id;
        lastBattery_ = inf.battery;
        lastBatteryAt_ = steady_clock::now();
        onMain(this, [this, found, inf] {
            if (found && (active_ != found || info_.id != inf.id)) activateBackend(found);
            else info_ = inf;
            emit transportChanged(QString::fromStdString(inf.transport), inf.battery);
            emit deviceChanged();
        });
        return;
    }

    if (found && inf.caps.hasBattery) {
        const auto now = steady_clock::now();
        if (lastBatteryAt_.time_since_epoch().count() == 0 || now - lastBatteryAt_ >= seconds(15)) {
            lastBatteryAt_ = now;
            const int pct = found->readBattery();
            if (pct != lastBattery_) {
                lastBattery_ = pct;
                onMain(this, [this, pct] { emit transportChanged(QStringLiteral("dongle"), pct); });
            }
        }
    }
}
