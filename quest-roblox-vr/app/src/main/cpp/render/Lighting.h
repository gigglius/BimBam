#pragma once
#include "../engine/Instance.h"

namespace bb {

// The constants the 2014 shaders receive (globals.h: Lamp0Dir/Lamp0Color/Lamp1Color/AmbientColor/FogParams...).
struct LightingParams {
    Vec3 lamp0Dir{0, -1, 0};  // direction the key light travels (shader uses -Lamp0Dir)
    Color3 lamp0Color{1, 1, 1};
    Color3 lamp1Color{0, 0, 0};
    Color3 ambient{0, 0, 0};
    Color3 outdoorAmbient{0.5f, 0.5f, 0.5f};  // sky light baked into the light grid
    Color3 fogColor{0.75f, 0.75f, 0.75f};
    float fogStart = 0, fogEnd = 100000;
    Color3 skyTint{1, 1, 1};
    Vec3 sunDir{0, 1, 0};  // toward the sun (for the sun sprite)
    bool sunVisible = true;
    bool globalShadows = true;
    bool outlines = true;
};

float parseTimeOfDay(const std::string& s);  // hours 0..24
LightingParams computeLighting(DataModel& dm);

}  // namespace bb
