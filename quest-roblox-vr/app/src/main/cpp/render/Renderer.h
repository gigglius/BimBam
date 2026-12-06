#pragma once
#include <GLES3/gl3.h>

#include <vector>

#include "../engine/Assets.h"
#include "../engine/Engine.h"
#include "LightGrid.h"
#include "Lighting.h"

namespace bb {

struct RenderVertex {
    float p[3];
    float n[3];
    uint8_t c[4];
    float uv[2];    // stud-space coordinates on the face
    float face[3];  // studs atlas group (-1 = smooth), face width, face height (studs)
};

class Renderer {
public:
    bool init(Assets* assets);
    // Per-frame scene preparation (shared by both eyes).
    void prepare(Engine& engine, const Vec3& focus);
    // Draws into the currently bound framebuffer/viewport.
    void renderView(const Mat4& view, const Mat4& proj, const Vec3& eye);
    void shutdown();
    bool linearOutput = false;  // set when rendering into an sRGB swapchain
    LightGrid& lightGrid() { return grid_; }
    const LightingParams& lighting() const { return lp_; }

private:
    void buildStudsFallback();
    void uploadGrid(const LightGridData& g);
    void appendPart(const BasePart& p, std::vector<RenderVertex>& v, std::vector<uint32_t>& idx);
    void drawBatch(const std::vector<RenderVertex>& v, const std::vector<uint32_t>& idx, GLuint vao, GLuint vbo, GLuint ibo);

    GLuint partProg_ = 0, skyProg_ = 0, spriteProg_ = 0;
    GLuint studsTex_ = 0, gridTex_ = 0, skyTex_ = 0, sunTex_ = 0, moonTex_ = 0, faceTex_ = 0, whiteTex_ = 0;
    GLuint vao_[3] = {}, vbo_[3] = {}, ibo_[3] = {};
    GLuint skyVao_ = 0, skyVbo_ = 0, quadVao_ = 0, quadVbo_ = 0;
    bool hasSky_ = false, hasGrid_ = false;
    std::vector<RenderVertex> opaqueV_, transV_;
    std::vector<uint32_t> opaqueI_, transI_;
    struct Decal { CFrame cf; Vec3 size; GLuint tex; float alpha; };
    std::vector<Decal> decals_;
    LightingParams lp_;
    LightGrid grid_;
    LightGridData gridData_;
    Engine* engine_ = nullptr;
};

}  // namespace bb
