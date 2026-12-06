#include "Renderer.h"

#include <GLES2/gl2ext.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../engine/Log.h"
#include "../engine/Physics.h"

#ifndef GL_COMPRESSED_RGB8_ETC2
#define GL_COMPRESSED_RGB8_ETC2 0x9274
#endif

namespace bb {
namespace {

const char* kPartVS = R"(#version 300 es
precision highp float;
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNrm;
layout(location=2) in vec4 aCol;
layout(location=3) in vec2 aUv;
layout(location=4) in vec3 aFace;
uniform mat4 uViewProj;
uniform vec3 uEye;
uniform vec3 uLamp0Dir;
uniform vec3 uLamp0Color;
uniform vec3 uLamp1Color;
uniform vec3 uFog;          // start, end, 1/(end-start)
uniform vec3 uGridOrigin;
uniform vec3 uGridInvSize;
out vec4 vCol;
out vec2 vUv;
out vec3 vFace;
out vec3 vDiffuse;
out float vSpec;
out vec3 vGrid;
out float vFog;
out float vDepth;
void main() {
    gl_Position = uViewProj * vec4(aPos, 1.0);
    vec3 n = normalize(aNrm);
    // 2014 default.hlsl vertex lighting: key lamp + back lamp, Blinn specular via lit().
    float ndotl = dot(n, -uLamp0Dir);
    vDiffuse = clamp(ndotl, 0.0, 1.0) * uLamp0Color + max(-ndotl, 0.0) * uLamp1Color;
    vec3 v = normalize(uEye - aPos);
    vec3 h = normalize(-uLamp0Dir + v);
    vSpec = ndotl > 0.0 ? 0.4 * pow(max(dot(n, h), 0.0), 9.0) : 0.0;
    // lgridOffset: sample 1.5 cells (6 studs) along the normal to avoid self-occlusion.
    vGrid = (aPos + n * 6.0 - uGridOrigin) * uGridInvSize;
    vDepth = length(uEye - aPos);
    vFog = clamp((uFog.y - vDepth) * uFog.z, 0.0, 1.0);
    vCol = aCol;
    vUv = aUv;
    vFace = aFace;
}
)";

const char* kPartFS = R"(#version 300 es
precision highp float;
precision highp sampler3D;
uniform sampler2D uStuds;
uniform sampler3D uGrid;
uniform vec3 uAmbient;
uniform vec3 uLamp0Color;
uniform vec3 uOutdoor;
uniform vec3 uFogColor;
uniform float uUseGrid;
uniform float uOutlines;
uniform float uLinearOut;
in vec4 vCol;
in vec2 vUv;
in vec3 vFace;
in vec3 vDiffuse;
in float vSpec;
in vec3 vGrid;
in float vFog;
in float vDepth;
out vec4 oColor;
void main() {
    vec3 albedo = vCol.rgb;
    if (vFace.x >= 0.0) {
        // studs.dds: 16 cells of 2x2 studs; 4 cells per surface type (studs, weld, inlet, universal).
        vec2 suv = vUv * 0.5;
        vec2 auv = vec2(fract(suv.x), (vFace.x * 4.0 + fract(suv.y)) / 16.0);
        vec2 scale = vec2(1.0, 1.0 / 16.0);
        float s = textureGrad(uStuds, auv, dFdx(suv) * scale, dFdy(suv) * scale).r;
        albedo *= 2.0 * s;
    }
    vec4 light = vec4(uOutdoor, 1.0);
    if (uUseGrid > 0.5 && all(greaterThanEqual(vGrid, vec3(0.0))) && all(lessThanEqual(vGrid, vec3(1.0))))
        light = texture(uGrid, vGrid);
    float shadow = light.a;
    vec3 col = (uAmbient + vDiffuse * shadow + light.rgb) * albedo + uLamp0Color * (vSpec * shadow);
    if (uOutlines > 0.5) {
        vec2 e2 = min(vUv, vFace.yz - vUv);
        float e = min(e2.x, e2.y);
        float px = e / max(fwidth(e), 1e-4);
        float fade = clamp(1.0 - vDepth / 250.0, 0.0, 1.0);
        col *= mix(1.0, mix(0.7, 1.0, clamp(px * 0.6, 0.0, 1.0)), fade);
    }
    col = mix(uFogColor, col, vFog);
    oColor = vec4(col, vCol.a);
    if (uLinearOut > 0.5) oColor.rgb = pow(max(oColor.rgb, vec3(0.0)), vec3(2.2));
}
)";

const char* kSkyVS = R"(#version 300 es
precision highp float;
layout(location=0) in vec3 aPos;
uniform mat4 uViewRotProj;
out vec3 vDir;
void main() {
    vDir = aPos;
    vec4 p = uViewRotProj * vec4(aPos, 1.0);
    gl_Position = p.xyww;
}
)";

const char* kSkyFS = R"(#version 300 es
precision highp float;
uniform samplerCube uSky;
uniform float uHasSky;
uniform vec3 uTint;
uniform vec3 uFogColor;
uniform float uFogAmount;
uniform float uLinearOut;
in vec3 vDir;
out vec4 oColor;
void main() {
    vec3 d = normalize(vDir);
    vec3 c;
    if (uHasSky > 0.5) c = texture(uSky, d).rgb;
    else c = mix(vec3(0.62, 0.74, 0.88), vec3(0.24, 0.47, 0.82), clamp(d.y * 1.6, 0.0, 1.0));
    c *= uTint;
    c = mix(c, uFogColor, uFogAmount);
    oColor = vec4(c, 1.0);
    if (uLinearOut > 0.5) oColor.rgb = pow(max(oColor.rgb, vec3(0.0)), vec3(2.2));
}
)";

const char* kSpriteVS = R"(#version 300 es
precision highp float;
layout(location=0) in vec2 aCorner;
uniform mat4 uViewProj;
uniform vec3 uCenter;
uniform vec3 uRight;
uniform vec3 uUp;
uniform float uDepthFar;
out vec2 vUv;
void main() {
    vUv = vec2(aCorner.x * 0.5 + 0.5, 0.5 - aCorner.y * 0.5);
    vec4 p = uViewProj * vec4(uCenter + uRight * aCorner.x + uUp * aCorner.y, 1.0);
    gl_Position = uDepthFar > 0.5 ? p.xyww : p;
}
)";

const char* kSpriteFS = R"(#version 300 es
precision highp float;
uniform sampler2D uTex;
uniform vec4 uColor;
uniform float uLinearOut;
in vec2 vUv;
out vec4 oColor;
void main() {
    oColor = texture(uTex, vUv) * uColor;
    if (uLinearOut > 0.5) oColor.rgb = pow(max(oColor.rgb, vec3(0.0)), vec3(2.2));
}
)";

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        BB_LOGE("shader compile failed: %s", log);
    }
    return s;
}

GLuint link(const char* vs, const char* fs) {
    GLuint p = glCreateProgram();
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        BB_LOGE("program link failed: %s", log);
    }
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

GLint U(GLuint prog, const char* name) { return glGetUniformLocation(prog, name); }
void setColor(GLuint prog, const char* name, const Color3& c) { glUniform3f(U(prog, name), c.r, c.g, c.b); }
void setVec(GLuint prog, const char* name, const Vec3& v) { glUniform3f(U(prog, name), v.x, v.y, v.z); }

void uploadTexture(GLenum target, const TextureData& t, bool mips) {
    for (size_t i = 0; i < t.mips.size() && (mips || i == 0); i++) {
        int w = std::max(1, t.width >> i), h = std::max(1, t.height >> i);
        const auto& d = t.mips[i];
        if (t.format == TextureData::ETC1)
            glCompressedTexImage2D(target, static_cast<GLint>(i), GL_COMPRESSED_RGB8_ETC2, w, h, 0, static_cast<GLsizei>(d.size()), d.data());
        else if (t.format == TextureData::L8)
            glTexImage2D(target, static_cast<GLint>(i), GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, d.data());
        else
            glTexImage2D(target, static_cast<GLint>(i), GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, d.data());
    }
}

GLuint makeTexture2D(const TextureData& t, bool repeat) {
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    uploadTexture(GL_TEXTURE_2D, t, true);
    bool hasMips = t.mips.size() > 1;
    if (!hasMips && t.format != TextureData::ETC1) { glGenerateMipmap(GL_TEXTURE_2D); hasMips = true; }
    if (t.format == TextureData::L8) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_RED);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, hasMips ? 1000 : 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, hasMips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    return tex;
}

int studsGroup(int surface) {
    switch (surface) {
        case kStuds: return 0;
        case kWeld: return 1;
        case kInlet: return 2;
        case kUniversal: return 3;
        default: return -1;
    }
}

struct MeshBuilder {
    std::vector<RenderVertex>& v;
    std::vector<uint32_t>& idx;
    const CFrame& cf;
    uint8_t col[4];
    bool flip = false;
    void tri3(uint32_t a, uint32_t b, uint32_t c) {
        if (flip) idx.insert(idx.end(), {a, c, b});
        else idx.insert(idx.end(), {a, b, c});
    }

    void vert(const Vec3& lp, const Vec3& ln, float u, float vv, float group, float fw, float fh) {
        RenderVertex r;
        Vec3 wp = cf * lp, wn = cf.vectorToWorld(ln);
        r.p[0] = wp.x; r.p[1] = wp.y; r.p[2] = wp.z;
        r.n[0] = wn.x; r.n[1] = wn.y; r.n[2] = wn.z;
        std::memcpy(r.c, col, 4);
        r.uv[0] = u; r.uv[1] = vv;
        r.face[0] = group; r.face[1] = fw; r.face[2] = fh;
        v.push_back(r);
    }
    // Quad with corners c0..c3 (counter-clockwise seen from outside); uv extents in studs.
    void quad(const Vec3& c0, const Vec3& c1, const Vec3& c2, const Vec3& c3, const Vec3& n, float fw, float fh, float group) {
        uint32_t b = static_cast<uint32_t>(v.size());
        vert(c0, n, 0, 0, group, fw, fh);
        vert(c1, n, fw, 0, group, fw, fh);
        vert(c2, n, fw, fh, group, fw, fh);
        vert(c3, n, 0, fh, group, fw, fh);
        tri3(b, b + 1, b + 2);
        tri3(b, b + 2, b + 3);
    }
    void tri(const Vec3& a, const Vec3& b2, const Vec3& c, const Vec3& n, float fw, float fh, Vec2 ua, Vec2 ub, Vec2 uc) {
        uint32_t b = static_cast<uint32_t>(v.size());
        vert(a, n, ua.x, ua.y, -1, fw, fh);
        vert(b2, n, ub.x, ub.y, -1, fw, fh);
        vert(c, n, uc.x, uc.y, -1, fw, fh);
        tri3(b, b + 1, b + 2);
    }
};

}  // namespace

bool Renderer::init(Assets* assets) {
    partProg_ = link(kPartVS, kPartFS);
    skyProg_ = link(kSkyVS, kSkyFS);
    spriteProg_ = link(kSpriteVS, kSpriteFS);

    TextureData t;
    if (assets && assets->loadTexture("android/textures/studs.dds", t)) studsTex_ = makeTexture2D(t, true);
    else buildStudsFallback();

    if (assets) {
        static const char* faces[6] = {"rt", "lf", "up", "dn", "bk", "ft"};  // +X -X +Y -Y +Z -Z
        glGenTextures(1, &skyTex_);
        glBindTexture(GL_TEXTURE_CUBE_MAP, skyTex_);
        int loaded = 0;
        bool allMips = true;
        for (int i = 0; i < 6; i++) {
            TextureData f;
            std::string tex = std::string("android/textures/sky/sky512_") + faces[i] + ".tex";
            std::string jpg = std::string("content/sky/null_plainsky512_") + faces[i] + ".jpg";
            if (assets->loadTexture(tex, f) || assets->loadTexture(jpg, f)) {
                uploadTexture(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, f, true);
                allMips = allMips && f.mips.size() > 1;
                loaded++;
            }
        }
        hasSky_ = loaded == 6;
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, allMips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, allMips ? 1000 : 0);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (assets->loadTexture("content/sky/sun.jpg", t)) sunTex_ = makeTexture2D(t, false);
        if (assets->loadTexture("content/sky/moon.jpg", t)) moonTex_ = makeTexture2D(t, false);
        if (assets->loadTexture("content/textures/face.png", t)) faceTex_ = makeTexture2D(t, false);
    }
    BB_LOGI("renderer: studs=%s sky=%s face=%s", studsTex_ ? "ok" : "none", hasSky_ ? "2014" : "procedural",
            faceTex_ ? "2014" : "none");

    TextureData white;
    white.width = white.height = 1;
    white.mips.assign(1, {255, 255, 255, 255});
    whiteTex_ = makeTexture2D(white, false);

    glGenTextures(1, &gridTex_);
    glBindTexture(GL_TEXTURE_3D, gridTex_);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    for (GLenum w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) glTexParameteri(GL_TEXTURE_3D, w, GL_CLAMP_TO_EDGE);

    glGenVertexArrays(3, vao_);
    glGenBuffers(3, vbo_);
    glGenBuffers(3, ibo_);
    for (int i = 0; i < 3; i++) {
        glBindVertexArray(vao_[i]);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_[i]);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_[i]);
        const GLsizei st = sizeof(RenderVertex);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, reinterpret_cast<void*>(offsetof(RenderVertex, p)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, reinterpret_cast<void*>(offsetof(RenderVertex, n)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, reinterpret_cast<void*>(offsetof(RenderVertex, c)));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, st, reinterpret_cast<void*>(offsetof(RenderVertex, uv)));
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, st, reinterpret_cast<void*>(offsetof(RenderVertex, face)));
    }

    const float cube[] = {-1, -1, -1, 1, -1, -1, 1, 1, -1, -1, -1, -1, 1, 1, -1, -1, 1, -1, -1, -1, 1, 1, 1, 1, 1, -1, 1,
                          -1, -1, 1, -1, 1, 1, 1, 1, 1, -1, -1, -1, -1, 1, -1, -1, 1, 1, -1, -1, -1, -1, 1, 1, -1, -1, 1,
                          1, -1, -1, 1, 1, 1, 1, 1, -1, 1, -1, -1, 1, -1, 1, 1, 1, 1, -1, -1, -1, 1, -1, 1, 1, -1, -1,
                          -1, -1, -1, -1, -1, 1, 1, -1, 1, -1, 1, -1, 1, 1, 1, 1, 1, -1, -1, 1, -1, -1, 1, 1, 1, 1, 1};
    glGenVertexArrays(1, &skyVao_);
    glGenBuffers(1, &skyVbo_);
    glBindVertexArray(skyVao_);
    glBindBuffer(GL_ARRAY_BUFFER, skyVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof cube, cube, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, nullptr);

    const float quad[] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
    glGenVertexArrays(1, &quadVao_);
    glGenBuffers(1, &quadVbo_);
    glBindVertexArray(quadVao_);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glBindVertexArray(0);
    return glGetError() == GL_NO_ERROR;
}

void Renderer::buildStudsFallback() {
    // Procedural stand-in for studs.dds when the user's 2014 OBB is not installed.
    TextureData t;
    t.format = TextureData::L8;
    t.width = 128;
    t.height = 2048;
    std::vector<uint8_t> px(128 * 2048, 128);
    for (int y = 0; y < 2048; y++)
        for (int x = 0; x < 128; x++) {
            int group = y / 512;
            float cx = (x % 64) - 31.5f, cy = (y % 64) - 31.5f;
            float r = std::sqrt(cx * cx + cy * cy);
            float shade = 0;
            bool studCell = group == 0 || (group == 3 && ((x / 64 + y / 64) % 2 == 0));
            bool inletCell = group == 2 || (group == 3 && !studCell);
            if (studCell && r > 13 && r < 17) shade = (cx + cy) < 0 ? 40.0f : -40.0f;
            if (inletCell && std::fabs(cx) < 17 && std::fabs(cy) < 17 && (std::fabs(cx) > 13 || std::fabs(cy) > 13))
                shade = (cx + cy) < 0 ? -30.0f : 30.0f;
            if (group == 1 && std::abs(((x + y) % 64) - 32) < 2) shade = -35;
            px[y * 128 + x] = static_cast<uint8_t>(std::clamp(128.0f + shade, 0.0f, 255.0f));
        }
    t.mips.push_back(std::move(px));
    studsTex_ = makeTexture2D(t, true);
}

void Renderer::appendPart(const BasePart& p, std::vector<RenderVertex>& v, std::vector<uint32_t>& idx) {
    float hx = p.size.x / 2, hy = p.size.y / 2, hz = p.size.z / 2;
    MeshBuilder mb{v, idx, p.cframe, {}};
    auto to8 = [](float f) { return static_cast<uint8_t>(std::clamp(f, 0.0f, 1.0f) * 255 + 0.5f); };
    mb.col[0] = to8(p.color.r);
    mb.col[1] = to8(p.color.g);
    mb.col[2] = to8(p.color.b);
    mb.col[3] = to8(1 - p.transparency);
    PartShape shape = p.renderShape();
    const int* s = p.surfaces;  // Right, Top, Back, Left, Bottom, Front
    if (shape == PartShape::Ball || shape == PartShape::Cylinder) {
        const int seg = 20, rings = shape == PartShape::Ball ? 12 : 1;
        if (shape == PartShape::Ball) {
            float r = std::min({hx, hy, hz});
            uint32_t base = static_cast<uint32_t>(v.size());
            for (int i = 0; i <= rings; i++) {
                float th = 3.14159265f * i / rings;
                for (int j = 0; j <= seg; j++) {
                    float ph = 2 * 3.14159265f * j / seg;
                    Vec3 n(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
                    mb.vert(n * r, n, 0.5f, 0.5f, -1, 1, 1);
                }
            }
            for (int i = 0; i < rings; i++)
                for (int j = 0; j < seg; j++) {
                    uint32_t a = base + i * (seg + 1) + j, b = a + seg + 1;
                    idx.insert(idx.end(), {a, a + 1, b, b, a + 1, b + 1});
                }
        } else {
            float r = std::min(hy, hz);
            uint32_t base = static_cast<uint32_t>(v.size());
            for (int j = 0; j <= seg; j++) {
                float ph = 2 * 3.14159265f * j / seg;
                Vec3 n(0, std::cos(ph), std::sin(ph));
                mb.vert(Vec3(-hx, n.y * r, n.z * r), n, 0.5f, 0.5f, -1, 1, 1);
                mb.vert(Vec3(hx, n.y * r, n.z * r), n, 0.5f, 0.5f, -1, 1, 1);
            }
            for (int j = 0; j < seg; j++) {
                uint32_t a = base + j * 2;
                idx.insert(idx.end(), {a, a + 2, a + 1, a + 1, a + 2, a + 3});
            }
            for (int side = -1; side <= 1; side += 2) {
                uint32_t c = static_cast<uint32_t>(v.size());
                Vec3 n(static_cast<float>(side), 0, 0);
                mb.vert(Vec3(side * hx, 0, 0), n, 0.5f, 0.5f, -1, 1, 1);
                for (int j = 0; j <= seg; j++) {
                    float ph = 2 * 3.14159265f * j / seg;
                    mb.vert(Vec3(side * hx, std::cos(ph) * r, std::sin(ph) * r), n, 0.5f, 0.5f, -1, 1, 1);
                }
                for (int j = 0; j < seg; j++)
                    if (side > 0) idx.insert(idx.end(), {c, c + 1 + j, c + 2 + j});
                    else idx.insert(idx.end(), {c, c + 2 + j, c + 1 + j});
            }
        }
        return;
    }
    if (shape == PartShape::Wedge) {
        // Tall face at +Z (Back), slope rising from the front-bottom edge to the back-top edge.
        mb.flip = true;
        mb.quad({-hx, -hy, hz}, {hx, -hy, hz}, {hx, -hy, -hz}, {-hx, -hy, -hz}, {0, -1, 0}, p.size.x, p.size.z, static_cast<float>(studsGroup(s[4])));
        mb.quad({hx, -hy, hz}, {-hx, -hy, hz}, {-hx, hy, hz}, {hx, hy, hz}, {0, 0, 1}, p.size.x, p.size.y, static_cast<float>(studsGroup(s[2])));
        Vec3 sn = normalize(Vec3(0, p.size.z, -p.size.y));
        float slopeLen = std::sqrt(p.size.y * p.size.y + p.size.z * p.size.z);
        mb.quad({-hx, -hy, -hz}, {hx, -hy, -hz}, {hx, hy, hz}, {-hx, hy, hz}, sn, p.size.x, slopeLen, -1);
        mb.tri({hx, -hy, -hz}, {hx, -hy, hz}, {hx, hy, hz}, {1, 0, 0}, p.size.z, p.size.y, {0, 0}, {p.size.z, 0}, {p.size.z, p.size.y});
        mb.tri({-hx, -hy, hz}, {-hx, -hy, -hz}, {-hx, hy, hz}, {-1, 0, 0}, p.size.z, p.size.y, {0, 0}, {p.size.z, 0}, {0, p.size.y});
        return;
    }
    // Block: Roblox NormalId order.
    mb.quad({hx, -hy, hz}, {hx, -hy, -hz}, {hx, hy, -hz}, {hx, hy, hz}, {1, 0, 0}, p.size.z, p.size.y, static_cast<float>(studsGroup(s[0])));
    mb.quad({-hx, hy, hz}, {hx, hy, hz}, {hx, hy, -hz}, {-hx, hy, -hz}, {0, 1, 0}, p.size.x, p.size.z, static_cast<float>(studsGroup(s[1])));
    mb.quad({-hx, -hy, hz}, {hx, -hy, hz}, {hx, hy, hz}, {-hx, hy, hz}, {0, 0, 1}, p.size.x, p.size.y, static_cast<float>(studsGroup(s[2])));
    mb.quad({-hx, -hy, -hz}, {-hx, -hy, hz}, {-hx, hy, hz}, {-hx, hy, -hz}, {-1, 0, 0}, p.size.z, p.size.y, static_cast<float>(studsGroup(s[3])));
    mb.quad({-hx, -hy, -hz}, {hx, -hy, -hz}, {hx, -hy, hz}, {-hx, -hy, hz}, {0, -1, 0}, p.size.x, p.size.z, static_cast<float>(studsGroup(s[4])));
    mb.quad({hx, -hy, -hz}, {-hx, -hy, -hz}, {-hx, hy, -hz}, {hx, hy, -hz}, {0, 0, -1}, p.size.x, p.size.y, static_cast<float>(studsGroup(s[5])));
}

void Renderer::uploadGrid(const LightGridData& g) {
    glBindTexture(GL_TEXTURE_3D, gridTex_);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, LightGridData::NX, LightGridData::NY, LightGridData::NZ, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, g.rgba.data());
    hasGrid_ = true;
}

void Renderer::prepare(Engine& engine, const Vec3& focus) {
    engine_ = &engine;
    lp_ = computeLighting(engine.dm());
    grid_.update(engine.parts(), focus, lp_, engine.gameTime());
    LightGridData g;
    if (grid_.takeResult(g)) {
        gridData_.origin = g.origin;
        uploadGrid(g);
    }
    opaqueV_.clear(); opaqueI_.clear(); transV_.clear(); transI_.clear();
    decals_.clear();
    std::vector<std::pair<float, const BasePart*>> trans;
    for (auto* p : engine.parts()) {
        if (p->hiddenLocally || p->transparency >= 0.999f) continue;
        if (p->transparency > 0.001f) trans.push_back({length(p->cframe.p - focus), p});
        else appendPart(*p, opaqueV_, opaqueI_);
        for (auto& c : p->children())
            if ((c->className == "Decal" || c->className == "Texture") && c->name == "face") {
                decals_.push_back({p->cframe, p->size, faceTex_ ? faceTex_ : whiteTex_, faceTex_ ? 1.0f : 0.0f});
            }
        if (p->name == "Head" && p->parent() && p->parent()->findFirstChildOfClass("Humanoid") && faceTex_)
            decals_.push_back({p->cframe, p->size, faceTex_, 1.0f});
    }
    std::sort(trans.begin(), trans.end(), [](auto& a, auto& b) { return a.first > b.first; });
    for (auto& t : trans) appendPart(*t.second, transV_, transI_);
}

void Renderer::drawBatch(const std::vector<RenderVertex>& v, const std::vector<uint32_t>& idx, GLuint vao, GLuint vbo, GLuint ibo) {
    if (idx.empty()) return;
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(RenderVertex)), v.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idx.size() * 4), idx.data(), GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(idx.size()), GL_UNSIGNED_INT, nullptr);
}

void Renderer::renderView(const Mat4& view, const Mat4& proj, const Vec3& eye) {
    Mat4 vp = proj * view;
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glClearColor(lp_.fogColor.r, lp_.fogColor.g, lp_.fogColor.b, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    float fogRange = std::max(0.01f, lp_.fogEnd - lp_.fogStart);
    // Parts
    glUseProgram(partProg_);
    glUniformMatrix4fv(U(partProg_, "uViewProj"), 1, GL_FALSE, vp.m);
    setVec(partProg_, "uEye", eye);
    setVec(partProg_, "uLamp0Dir", lp_.lamp0Dir);
    setColor(partProg_, "uLamp0Color", lp_.lamp0Color);
    setColor(partProg_, "uLamp1Color", lp_.lamp1Color);
    setColor(partProg_, "uAmbient", lp_.ambient);
    setColor(partProg_, "uOutdoor", lp_.outdoorAmbient);
    setColor(partProg_, "uFogColor", lp_.fogColor);
    glUniform3f(U(partProg_, "uFog"), lp_.fogStart, lp_.fogEnd, 1.0f / fogRange);
    setVec(partProg_, "uGridOrigin", gridData_.origin);
    glUniform3f(U(partProg_, "uGridInvSize"), 1.0f / (LightGridData::NX * LightGridData::CELL),
                1.0f / (LightGridData::NY * LightGridData::CELL), 1.0f / (LightGridData::NZ * LightGridData::CELL));
    glUniform1f(U(partProg_, "uUseGrid"), hasGrid_ ? 1.0f : 0.0f);
    glUniform1f(U(partProg_, "uOutlines"), lp_.outlines ? 1.0f : 0.0f);
    glUniform1f(U(partProg_, "uLinearOut"), linearOutput ? 1.0f : 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, studsTex_);
    glUniform1i(U(partProg_, "uStuds"), 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_3D, gridTex_);
    glUniform1i(U(partProg_, "uGrid"), 1);
    glDisable(GL_BLEND);
    drawBatch(opaqueV_, opaqueI_, vao_[0], vbo_[0], ibo_[0]);

    // Sky (drawn after opaque geometry at the far plane)
    Mat4 viewRot = view;
    viewRot.m[12] = viewRot.m[13] = viewRot.m[14] = 0;
    Mat4 skyVP = proj * viewRot;
    glUseProgram(skyProg_);
    glUniformMatrix4fv(U(skyProg_, "uViewRotProj"), 1, GL_FALSE, skyVP.m);
    glUniform1f(U(skyProg_, "uHasSky"), hasSky_ ? 1.0f : 0.0f);
    glUniform1f(U(skyProg_, "uLinearOut"), linearOutput ? 1.0f : 0.0f);
    setColor(skyProg_, "uTint", lp_.skyTint);
    setColor(skyProg_, "uFogColor", lp_.fogColor);
    glUniform1f(U(skyProg_, "uFogAmount"), lp_.fogEnd < 1000 ? 1.0f : 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, skyTex_);
    glUniform1i(U(skyProg_, "uSky"), 0);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glBindVertexArray(skyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 36);

    // Sun / moon sprites, additive, at the far plane.
    glUseProgram(spriteProg_);
    glUniform1f(U(spriteProg_, "uLinearOut"), linearOutput ? 1.0f : 0.0f);
    glEnable(GL_BLEND);
    auto sprite = [&](GLuint tex, const Vec3& dir, float size, const float* color, bool far) {
        Vec3 d = normalize(dir);
        Vec3 right = normalize(cross(std::fabs(d.y) > 0.99f ? Vec3(1, 0, 0) : Vec3(0, 1, 0), d));
        Vec3 up = cross(d, right);
        glUniformMatrix4fv(U(spriteProg_, "uViewProj"), 1, GL_FALSE, (far ? skyVP : vp).m);
        setVec(spriteProg_, "uCenter", d * 10.0f);
        setVec(spriteProg_, "uRight", right * size);
        setVec(spriteProg_, "uUp", up * size);
        glUniform1f(U(spriteProg_, "uDepthFar"), far ? 1.0f : 0.0f);
        glUniform4fv(U(spriteProg_, "uColor"), 1, color);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);
        glUniform1i(U(spriteProg_, "uTex"), 0);
        glBindVertexArray(quadVao_);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    };
    if (lp_.fogEnd >= 1000) {
        glBlendFunc(GL_ONE, GL_ONE);
        const float sunCol[4] = {1, 1, 1, 1};
        if (sunTex_ && lp_.sunVisible) sprite(sunTex_, lp_.sunDir, 1.6f, sunCol, true);
        const float moonCol[4] = {0.9f, 0.9f, 0.9f, 1};
        if (moonTex_ && lp_.sunDir.y < 0.1f) sprite(moonTex_, -lp_.sunDir, 0.8f, moonCol, true);
    }
    glDepthMask(GL_TRUE);

    // Decals (character face): textured quad on the front of the head, alpha blended.
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1, -1);
    for (auto& d : decals_) {
        if (d.alpha <= 0) continue;
        Vec3 center = d.cf * Vec3(0, 0, -d.size.z / 2 - 0.01f);
        Vec3 right = d.cf.vectorToWorld(Vec3(-d.size.y / 2, 0, 0));  // face appears mirrored from the viewer side
        Vec3 up = d.cf.vectorToWorld(Vec3(0, d.size.y / 2, 0));
        glUniformMatrix4fv(U(spriteProg_, "uViewProj"), 1, GL_FALSE, vp.m);
        setVec(spriteProg_, "uCenter", center);
        setVec(spriteProg_, "uRight", right);
        setVec(spriteProg_, "uUp", up);
        glUniform1f(U(spriteProg_, "uDepthFar"), 0);
        const float c[4] = {1, 1, 1, d.alpha};
        glUniform4fv(U(spriteProg_, "uColor"), 1, c);
        glBindTexture(GL_TEXTURE_2D, d.tex);
        glBindVertexArray(quadVao_);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);

    // Transparent parts, back to front.
    glEnable(GL_CULL_FACE);
    glUseProgram(partProg_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, studsTex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_3D, gridTex_);
    glDepthMask(GL_FALSE);
    drawBatch(transV_, transI_, vao_[1], vbo_[1], ibo_[1]);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

void Renderer::shutdown() {
    GLuint texs[] = {studsTex_, gridTex_, skyTex_, sunTex_, moonTex_, faceTex_, whiteTex_};
    glDeleteTextures(7, texs);
    glDeleteBuffers(3, vbo_);
    glDeleteBuffers(3, ibo_);
    glDeleteVertexArrays(3, vao_);
    glDeleteProgram(partProg_);
    glDeleteProgram(skyProg_);
    glDeleteProgram(spriteProg_);
}

}  // namespace bb
