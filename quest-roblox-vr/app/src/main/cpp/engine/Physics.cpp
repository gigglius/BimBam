#include "Physics.h"

#include <cfloat>

namespace bb {

void obbBounds(const OBB& o, Vec3& lo, Vec3& hi) {
    Vec3 e = vabs(o.r.col(0)) * o.h.x + vabs(o.r.col(1)) * o.h.y + vabs(o.r.col(2)) * o.h.z;
    lo = o.c - e;
    hi = o.c + e;
}

static float projectRadius(const OBB& o, const Vec3& axis) {
    return o.h.x * std::fabs(dot(o.r.col(0), axis)) + o.h.y * std::fabs(dot(o.r.col(1), axis)) +
           o.h.z * std::fabs(dot(o.r.col(2), axis));
}

bool obbOverlap(const OBB& a, const OBB& b, Vec3* mtv) {
    Vec3 axes[15];
    int n = 0;
    for (int i = 0; i < 3; i++) axes[n++] = a.r.col(i);
    for (int i = 0; i < 3; i++) axes[n++] = b.r.col(i);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            Vec3 c = cross(a.r.col(i), b.r.col(j));
            float l = length(c);
            if (l > 1e-4f) axes[n++] = c / l;
        }
    Vec3 d = a.c - b.c;
    float best = FLT_MAX;
    Vec3 bestAxis;
    for (int i = 0; i < n; i++) {
        const Vec3& ax = axes[i];
        float dist = dot(d, ax);
        float overlap = projectRadius(a, ax) + projectRadius(b, ax) - std::fabs(dist);
        if (overlap <= 0) return false;
        // Prefer face axes slightly to avoid jitter on edge axes.
        float weighted = i < 6 ? overlap : overlap * 1.05f + 0.01f;
        if (weighted < best) {
            best = weighted;
            bestAxis = dist < 0 ? -ax : ax;
            if (mtv) *mtv = bestAxis * overlap;
        }
    }
    return true;
}

bool rayOBB(const Vec3& origin, const Vec3& dir, const OBB& o, float& tHit, Vec3& normal) {
    Vec3 p = o.r.transposed() * (origin - o.c);
    Vec3 dl = o.r.transposed() * dir;
    float tmin = 0, tmax = 1;
    int axis = -1;
    float sign = 1;
    for (int i = 0; i < 3; i++) {
        if (std::fabs(dl[i]) < 1e-9f) {
            if (std::fabs(p[i]) > o.h[i]) return false;
            continue;
        }
        float t1 = (-o.h[i] - p[i]) / dl[i], t2 = (o.h[i] - p[i]) / dl[i];
        float s = -1;
        if (t1 > t2) { std::swap(t1, t2); s = 1; }
        if (t1 > tmin) { tmin = t1; axis = i; sign = s; }
        tmax = std::min(tmax, t2);
        if (tmin > tmax) return false;
    }
    tHit = tmin;
    Vec3 nl;
    if (axis >= 0) nl[axis] = sign;
    normal = o.r * nl;
    return true;
}

void PhysicsWorld::step(std::vector<BasePart*>& parts, float dt, float gravity) {
    std::vector<BasePart*> solids;
    solids.reserve(parts.size());
    for (auto* p : parts)
        if (p->canCollide && !p->characterLimb) solids.push_back(p);

    for (auto* p : parts) {
        if (p->anchored || p->characterLimb || p->sleeping) continue;
        p->velocity.y -= gravity * dt;
        Vec3 move = p->velocity * dt;
        int steps = std::max(1, static_cast<int>(length(move) / 0.5f) + 1);
        Vec3 sub = move / static_cast<float>(steps);
        bool grounded = false;
        for (int s = 0; s < steps; s++) {
            p->cframe.p += sub;
            if (!p->canCollide) continue;
            OBB me = partOBB(*p);
            Vec3 lo, hi;
            obbBounds(me, lo, hi);
            for (auto* o : solids) {
                if (o == p) continue;
                Vec3 olo, ohi;
                OBB other = partOBB(*o);
                obbBounds(other, olo, ohi);
                if (olo.x > hi.x || ohi.x < lo.x || olo.y > hi.y || ohi.y < lo.y || olo.z > hi.z || ohi.z < lo.z) continue;
                Vec3 mtv;
                if (!obbOverlap(me, other, &mtv)) continue;
                p->cframe.p += mtv;
                me.c = p->cframe.p;
                Vec3 n = normalize(mtv);
                float vn = dot(p->velocity, n);
                if (vn < 0) p->velocity -= n * (vn * (1 + p->elasticity * 0.2f));
                if (n.y > 0.7f) grounded = true;
            }
        }
        if (grounded) {
            p->velocity.x *= 0.85f;
            p->velocity.z *= 0.85f;
            if (length(p->velocity) < 0.5f) {
                p->velocity = Vec3();
                p->sleeping = true;
            }
        }
    }
}

}  // namespace bb
