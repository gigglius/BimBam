#pragma once
#include <string>
#include "Math.h"

namespace bb {

struct BrickColorInfo {
    int number;
    const char* name;
    unsigned char r, g, b;
};

const BrickColorInfo& brickColorByNumber(int number);
const BrickColorInfo* brickColorByName(const std::string& name);
const BrickColorInfo& brickColorNearest(const Color3& c);
const BrickColorInfo& brickColorRandom();
inline Color3 brickColorToColor3(const BrickColorInfo& b) { return Color3::rgb(b.r, b.g, b.b); }

}  // namespace bb
