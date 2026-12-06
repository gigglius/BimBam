#pragma once
#include <cmath>
#include <algorithm>

namespace bb {

constexpr float kPi = 3.14159265358979f;

struct Vec2 { float x = 0, y = 0; };

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3 operator/(const Vec3& o) const { return {x / o.x, y / o.y, z / o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
    float operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
    float& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
};

inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(const Vec3& v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(const Vec3& v) {
    float l = length(v);
    return l > 1e-12f ? v / l : Vec3{0, 0, 0};
}
inline Vec3 vmin(const Vec3& a, const Vec3& b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline Vec3 vmax(const Vec3& a, const Vec3& b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
inline Vec3 vabs(const Vec3& a) { return {std::fabs(a.x), std::fabs(a.y), std::fabs(a.z)}; }
inline Vec3 lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};

// Row-major 3x3 rotation. Columns are the right, up and back vectors.
struct Mat3 {
    float m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    Vec3 col(int c) const { return {m[0][c], m[1][c], m[2][c]}; }
    void setCol(int c, const Vec3& v) { m[0][c] = v.x; m[1][c] = v.y; m[2][c] = v.z; }
    Vec3 operator*(const Vec3& v) const {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    }
    Mat3 operator*(const Mat3& o) const {
        Mat3 r;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                r.m[i][j] = m[i][0] * o.m[0][j] + m[i][1] * o.m[1][j] + m[i][2] * o.m[2][j];
        return r;
    }
    Mat3 transposed() const {
        Mat3 r;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) r.m[i][j] = m[j][i];
        return r;
    }
    static Mat3 rotX(float a) { Mat3 r; float c = std::cos(a), s = std::sin(a); r.m[1][1] = c; r.m[1][2] = -s; r.m[2][1] = s; r.m[2][2] = c; return r; }
    static Mat3 rotY(float a) { Mat3 r; float c = std::cos(a), s = std::sin(a); r.m[0][0] = c; r.m[0][2] = s; r.m[2][0] = -s; r.m[2][2] = c; return r; }
    static Mat3 rotZ(float a) { Mat3 r; float c = std::cos(a), s = std::sin(a); r.m[0][0] = c; r.m[0][1] = -s; r.m[1][0] = s; r.m[1][1] = c; return r; }
    static Mat3 fromQuat(const Quat& q) {
        Mat3 r;
        float x = q.x, y = q.y, z = q.z, w = q.w;
        r.m[0][0] = 1 - 2 * (y * y + z * z); r.m[0][1] = 2 * (x * y - z * w); r.m[0][2] = 2 * (x * z + y * w);
        r.m[1][0] = 2 * (x * y + z * w); r.m[1][1] = 1 - 2 * (x * x + z * z); r.m[1][2] = 2 * (y * z - x * w);
        r.m[2][0] = 2 * (x * z - y * w); r.m[2][1] = 2 * (y * z + x * w); r.m[2][2] = 1 - 2 * (x * x + y * y);
        return r;
    }
    // Roblox CFrame.Angles / fromEulerAnglesXYZ order: Rx * Ry * Rz.
    static Mat3 fromEulerXYZ(float rx, float ry, float rz) { return rotX(rx) * rotY(ry) * rotZ(rz); }
    void toEulerXYZ(float& rx, float& ry, float& rz) const {
        ry = std::asin(std::clamp(m[0][2], -1.0f, 1.0f));
        if (std::fabs(m[0][2]) < 0.9999f) {
            rx = std::atan2(-m[1][2], m[2][2]);
            rz = std::atan2(-m[0][1], m[0][0]);
        } else {
            rx = std::atan2(m[2][1], m[1][1]);
            rz = 0;
        }
    }
};

struct CFrame {
    Vec3 p;
    Mat3 r;
    CFrame() = default;
    explicit CFrame(const Vec3& pos) : p(pos) {}
    CFrame(const Vec3& pos, const Mat3& rot) : p(pos), r(rot) {}
    Vec3 operator*(const Vec3& v) const { return r * v + p; }
    CFrame operator*(const CFrame& o) const { return {r * o.p + p, r * o.r}; }
    CFrame inverse() const { Mat3 t = r.transposed(); return {t * (-p), t}; }
    Vec3 vectorToWorld(const Vec3& v) const { return r * v; }
    Vec3 vectorToObject(const Vec3& v) const { return r.transposed() * v; }
    Vec3 right() const { return r.col(0); }
    Vec3 up() const { return r.col(1); }
    Vec3 look() const { return -r.col(2); }
    static CFrame lookAt(const Vec3& eye, const Vec3& target, const Vec3& upHint = {0, 1, 0}) {
        Vec3 back = normalize(eye - target);
        if (length(back) < 1e-6f) return CFrame(eye);
        Vec3 right = cross(upHint, back);
        if (length(right) < 1e-6f) right = cross(Vec3{0, 0, 1}, back);
        right = normalize(right);
        Vec3 up = cross(back, right);
        Mat3 m;
        m.setCol(0, right); m.setCol(1, up); m.setCol(2, back);
        return {eye, m};
    }
};

// Column-major 4x4 matrix for GL.
struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float& at(int row, int col) { return m[col * 4 + row]; }
    float at(int row, int col) const { return m[col * 4 + row]; }
    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++) {
                float s = 0;
                for (int k = 0; k < 4; k++) s += at(i, k) * o.at(k, j);
                r.at(i, j) = s;
            }
        return r;
    }
    static Mat4 fromCFrame(const CFrame& cf, const Vec3& scale = {1, 1, 1}) {
        Mat4 r;
        for (int i = 0; i < 3; i++) {
            r.at(i, 0) = cf.r.m[i][0] * scale.x;
            r.at(i, 1) = cf.r.m[i][1] * scale.y;
            r.at(i, 2) = cf.r.m[i][2] * scale.z;
            r.at(i, 3) = cf.p[i];
        }
        return r;
    }
    static Mat4 perspectiveFov(float left, float right, float up, float down, float nearZ, float farZ) {
        // Angles in radians (left/down negative), OpenGL clip space.
        float l = std::tan(left), r = std::tan(right), u = std::tan(up), d = std::tan(down);
        float w = r - l, h = u - d;
        Mat4 m;
        m.at(0, 0) = 2 / w; m.at(0, 2) = (r + l) / w;
        m.at(1, 1) = 2 / h; m.at(1, 2) = (u + d) / h;
        m.at(2, 2) = -(farZ + nearZ) / (farZ - nearZ); m.at(2, 3) = -2 * farZ * nearZ / (farZ - nearZ);
        m.at(3, 2) = -1; m.at(3, 3) = 0;
        return m;
    }
    static Mat4 perspective(float fovY, float aspect, float nearZ, float farZ) {
        float t = std::atan(std::tan(fovY / 2) * aspect);
        return perspectiveFov(-t, t, fovY / 2, -fovY / 2, nearZ, farZ);
    }
};

struct Color3 {
    float r = 0, g = 0, b = 0;
    Color3() = default;
    Color3(float r_, float g_, float b_) : r(r_), g(g_), b(b_) {}
    static Color3 rgb(int r, int g, int b) { return {r / 255.0f, g / 255.0f, b / 255.0f}; }
    bool operator==(const Color3& o) const { return r == o.r && g == o.g && b == o.b; }
};

}  // namespace bb
