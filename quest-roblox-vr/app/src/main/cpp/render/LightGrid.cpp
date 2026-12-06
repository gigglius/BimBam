#include "LightGrid.h"

#include <cmath>

#include "../engine/Physics.h"

namespace bb {

LightGrid::~LightGrid() {
    if (worker_.joinable()) worker_.join();
}

void LightGrid::build(LightGridData& g, const std::vector<std::pair<Vec3, Vec3>>& boxes, const std::vector<float>& opacity,
                      const LightingParams& lp) {
    const int NX = LightGridData::NX, NY = LightGridData::NY, NZ = LightGridData::NZ;
    const float C = LightGridData::CELL;
    std::vector<float> occ(static_cast<size_t>(NX) * NY * NZ, 0.0f);
    auto idx = [&](int x, int y, int z) { return (static_cast<size_t>(z) * NY + y) * NX + x; };
    for (size_t b = 0; b < boxes.size(); b++) {
        Vec3 lo = (boxes[b].first - g.origin) / C, hi = (boxes[b].second - g.origin) / C;
        int x0 = std::max(0, static_cast<int>(std::floor(lo.x))), x1 = std::min(NX - 1, static_cast<int>(std::floor(hi.x)));
        int y0 = std::max(0, static_cast<int>(std::floor(lo.y))), y1 = std::min(NY - 1, static_cast<int>(std::floor(hi.y)));
        int z0 = std::max(0, static_cast<int>(std::floor(lo.z))), z1 = std::min(NZ - 1, static_cast<int>(std::floor(hi.z)));
        for (int z = z0; z <= z1; z++) {
            float fz = std::min(hi.z, z + 1.0f) - std::max(lo.z, static_cast<float>(z));
            for (int y = y0; y <= y1; y++) {
                float fy = std::min(hi.y, y + 1.0f) - std::max(lo.y, static_cast<float>(y));
                for (int x = x0; x <= x1; x++) {
                    float fx = std::min(hi.x, x + 1.0f) - std::max(lo.x, static_cast<float>(x));
                    float cover = std::max(0.0f, fx) * std::max(0.0f, fy) * std::max(0.0f, fz);
                    float& o = occ[idx(x, y, z)];
                    o = std::min(1.0f, o + cover * 2.5f * opacity[b]);
                }
            }
        }
    }
    auto march = [&](float sx, float sy, float sz, const Vec3& d, int maxSteps) {
        float T = 1.0f;
        for (int s = 1; s <= maxSteps && T > 0.02f; s++) {
            int x = static_cast<int>(sx + d.x * s), y = static_cast<int>(sy + d.y * s), z = static_cast<int>(sz + d.z * s);
            if (x < 0 || y < 0 || z < 0 || x >= NX || y >= NY || z >= NZ) break;
            T *= 1.0f - occ[idx(x, y, z)];
        }
        return T;
    };
    Vec3 toSun = normalize(-lp.lamp0Dir);
    const Vec3 skyDirs[5] = {{0, 1, 0}, normalize(Vec3(1, 1, 0)), normalize(Vec3(-1, 1, 0)), normalize(Vec3(0, 1, 1)),
                             normalize(Vec3(0, 1, -1))};
    g.rgba.assign(static_cast<size_t>(NX) * NY * NZ * 4, 0);
    for (int z = 0; z < NZ; z++)
        for (int y = 0; y < NY; y++)
            for (int x = 0; x < NX; x++) {
                float cx = x + 0.5f, cy = y + 0.5f, cz = z + 0.5f;
                float sunVis = lp.globalShadows && toSun.y > 0 ? march(cx, cy, cz, toSun, 96) : 1.0f;
                float sky = 0;
                for (auto& d : skyDirs) sky += march(cx, cy, cz, d, 24);
                sky /= 5.0f;
                size_t o = idx(x, y, z) * 4;
                g.rgba[o + 0] = static_cast<uint8_t>(std::clamp(lp.outdoorAmbient.r * sky, 0.0f, 1.0f) * 255 + 0.5f);
                g.rgba[o + 1] = static_cast<uint8_t>(std::clamp(lp.outdoorAmbient.g * sky, 0.0f, 1.0f) * 255 + 0.5f);
                g.rgba[o + 2] = static_cast<uint8_t>(std::clamp(lp.outdoorAmbient.b * sky, 0.0f, 1.0f) * 255 + 0.5f);
                g.rgba[o + 3] = static_cast<uint8_t>(sunVis * 255 + 0.5f);
            }
}

void LightGrid::update(const std::vector<BasePart*>& parts, const Vec3& focus, const LightingParams& lp, double time) {
    if (busy_) return;
    const float C = LightGridData::CELL;
    Vec3 origin(std::floor(focus.x / 32) * 32 - LightGridData::NX * C / 2, std::floor(focus.y / 32) * 32 - 48,
                std::floor(focus.z / 32) * 32 - LightGridData::NZ * C / 2);
    double hash = parts.size() + lp.lamp0Dir.x * 31 + lp.lamp0Dir.y * 17 + lp.outdoorAmbient.r * 7 + (lp.globalShadows ? 3 : 0);
    for (auto* p : parts)
        if (!p->characterLimb) hash += p->cframe.p.x * 1.3 + p->cframe.p.y * 2.7 + p->cframe.p.z * 3.1 + p->size.x + p->size.y * 5 + p->transparency;
    bool moved = !(origin == lastOrigin_);
    if (!moved && hash == lastHash_) return;
    if (!moved && lastBuild_ >= 0 && time - lastBuild_ < 0.25) return;
    lastHash_ = hash;
    lastOrigin_ = origin;
    lastBuild_ = time;

    std::vector<std::pair<Vec3, Vec3>> boxes;
    std::vector<float> opacity;
    for (auto* p : parts) {
        if (p->transparency >= 0.95f) continue;
        Vec3 lo, hi;
        obbBounds(partOBB(*p), lo, hi);
        boxes.push_back({lo, hi});
        opacity.push_back(1.0f - p->transparency);
    }
    if (worker_.joinable()) worker_.join();
    busy_ = true;
    auto job = [this, origin, boxes = std::move(boxes), opacity = std::move(opacity), lp]() {
        LightGridData g;
        g.origin = origin;
        build(g, boxes, opacity, lp);
        std::lock_guard<std::mutex> lk(mu_);
        result_ = std::move(g);
        ready_ = true;
        busy_ = false;
    };
    if (async_) worker_ = std::thread(job);
    else job();
}

bool LightGrid::takeResult(LightGridData& out) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!ready_) return false;
    out = std::move(result_);
    ready_ = false;
    return true;
}

}  // namespace bb
