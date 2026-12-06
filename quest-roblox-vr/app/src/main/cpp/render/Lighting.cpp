#include "Lighting.h"

#include <cmath>
#include <cstdio>

namespace bb {
namespace {

template <class T>
T attr(Instance& i, const char* name, T def) {
    auto it = i.attrs.find(name);
    if (it == i.attrs.end()) return def;
    if (auto v = std::get_if<T>(&it->second)) return *v;
    return def;
}

float smoothstep(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

Color3 mix(const Color3& a, const Color3& b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
Color3 scale(const Color3& c, float s) { return {c.r * s, c.g * s, c.b * s}; }
Color3 add(const Color3& a, const Color3& b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }

}  // namespace

float parseTimeOfDay(const std::string& s) {
    int h = 14, m = 0, sec = 0;
    std::sscanf(s.c_str(), "%d:%d:%d", &h, &m, &sec);
    float t = h + m / 60.0f + sec / 3600.0f;
    t = std::fmod(t, 24.0f);
    return t < 0 ? t + 24 : t;
}

LightingParams computeLighting(DataModel& dm) {
    LightingParams lp;
    auto lightingRef = dm.getService("Lighting");
    Instance& L = *lightingRef;
    float hours = parseTimeOfDay(attr<std::string>(L, "TimeOfDay", "14:00:00"));
    double minutes = attr<double>(L, "ClockTime", -1);
    if (minutes >= 0) hours = static_cast<float>(minutes);
    float lat = static_cast<float>(attr<double>(L, "GeographicLatitude", 41.73)) * 3.14159265f / 180.0f;
    float brightness = static_cast<float>(attr<double>(L, "Brightness", 1.0));

    // Sun path for a 0-declination day: rises in the east (+X), sets in the west (-X), tilted south by latitude.
    float H = (hours - 12.0f) / 24.0f * 2.0f * 3.14159265f;
    Vec3 sun = normalize(Vec3(-std::sin(H), std::cos(H) * std::cos(lat), std::cos(H) * std::sin(lat)));
    lp.sunDir = sun;
    float day = smoothstep(-0.08f, 0.12f, sun.y);
    Color3 sunColor = mix(Color3(1.0f, 0.55f, 0.28f), Color3(1.0f, 0.97f, 0.9f), smoothstep(0.0f, 0.35f, sun.y));
    Color3 shiftTop = attr<Color3>(L, "ColorShift_Top", Color3(0, 0, 0));
    Color3 shiftBottom = attr<Color3>(L, "ColorShift_Bottom", Color3(0, 0, 0));
    if (day > 0.001f) {
        lp.lamp0Dir = -sun;
        lp.lamp0Color = scale(add(scale(sunColor, 0.85f * day), shiftTop), brightness);
    } else {
        lp.lamp0Dir = sun;  // moon opposite the sun
        lp.lamp0Color = scale(add(Color3(0.12f, 0.13f, 0.18f), shiftTop), brightness);
    }
    lp.lamp1Color = scale(shiftBottom, brightness);
    lp.ambient = attr<Color3>(L, "Ambient", Color3(0, 0, 0));
    lp.outdoorAmbient = scale(attr<Color3>(L, "OutdoorAmbient", Color3::rgb(127, 127, 127)), 0.35f + 0.65f * day);
    lp.fogColor = attr<Color3>(L, "FogColor", Color3::rgb(192, 192, 192));
    lp.fogStart = static_cast<float>(attr<double>(L, "FogStart", 0.0));
    lp.fogEnd = static_cast<float>(attr<double>(L, "FogEnd", 100000.0));
    lp.skyTint = mix(Color3(0.12f, 0.12f, 0.2f), Color3(1, 1, 1), day);
    lp.sunVisible = sun.y > -0.1f;
    lp.globalShadows = attr<bool>(L, "GlobalShadows", true);
    lp.outlines = attr<bool>(L, "Outlines", true);
    return lp;
}

}  // namespace bb
