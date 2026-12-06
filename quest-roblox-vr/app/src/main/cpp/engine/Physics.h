#pragma once
#include <vector>

#include "Instance.h"

namespace bb {

struct OBB {
    Vec3 c;
    Mat3 r;
    Vec3 h;  // half extents
};

inline OBB partOBB(const BasePart& p) { return {p.cframe.p, p.cframe.r, p.size * 0.5f}; }
inline OBB aabbOBB(const Vec3& lo, const Vec3& hi) { return {(lo + hi) * 0.5f, Mat3(), (hi - lo) * 0.5f}; }
void obbBounds(const OBB& o, Vec3& lo, Vec3& hi);

// Separating-axis test. When `mtv` is given it receives the minimum translation that pushes `a` out of `b`.
bool obbOverlap(const OBB& a, const OBB& b, Vec3* mtv = nullptr);
bool rayOBB(const Vec3& origin, const Vec3& dir, const OBB& o, float& tHit, Vec3& normal);

class PhysicsWorld {
public:
    // Simulates unanchored, non-character parts (gravity + push-out collision, no rotation).
    void step(std::vector<BasePart*>& parts, float dt, float gravity);
};

}  // namespace bb
