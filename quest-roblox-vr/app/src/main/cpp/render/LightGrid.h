#pragma once
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include "../engine/Instance.h"
#include "Lighting.h"

namespace bb {

// 2014-style voxel lighting: 4-stud cells, rgb = OutdoorAmbient * sky visibility, a = sun visibility.
struct LightGridData {
    static constexpr int NX = 64, NY = 32, NZ = 64;
    static constexpr float CELL = 4.0f;
    Vec3 origin;  // world position of the grid's min corner
    std::vector<uint8_t> rgba;
};

class LightGrid {
public:
    ~LightGrid();
    void setAsync(bool a) { async_ = a; }
    // Starts a rebuild when the scene, lighting or focus point changed enough.
    void update(const std::vector<BasePart*>& parts, const Vec3& focus, const LightingParams& lp, double time);
    bool takeResult(LightGridData& out);  // true when a new grid is ready for upload
    static void build(LightGridData& g, const std::vector<std::pair<Vec3, Vec3>>& boxes,
                      const std::vector<float>& opacity, const LightingParams& lp);

private:
    std::thread worker_;
    std::atomic<bool> busy_{false};
    std::mutex mu_;
    bool ready_ = false;
    bool async_ = true;
    LightGridData result_;
    double lastBuild_ = -1;
    double lastHash_ = 0;
    Vec3 lastOrigin_{1e9f, 0, 0};
};

}  // namespace bb
