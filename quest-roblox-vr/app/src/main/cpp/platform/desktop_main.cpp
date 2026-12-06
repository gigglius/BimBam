// Desktop harness: runs the same engine + GLES3 renderer in a GLFW window (or headless under xvfb) for testing.
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "../engine/Engine.h"
#include "../engine/Log.h"
#include "../render/Renderer.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb/stb_image_write.h"

using namespace bb;

static std::string readText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int main(int argc, char** argv) {
    std::string place, content, obb, shot, script, timeOfDay;
    int frames = -1, width = 1280, height = 720;
    float camYaw = 0, camPitch = -0.25f, camDist = 16;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--place") place = next();
        else if (a == "--content") content = next();
        else if (a == "--obb") obb = next();
        else if (a == "--screenshot") shot = next();
        else if (a == "--frames") frames = std::stoi(next());
        else if (a == "--script") script = next();
        else if (a == "--time") timeOfDay = next();
        else if (a == "--yaw") camYaw = std::stof(next());
        else if (a == "--pitch") camPitch = std::stof(next());
        else if (a == "--dist") camDist = std::stof(next());
        else if (a == "--size") { width = std::stoi(next()); height = std::stoi(next()); }
    }
    if (!shot.empty() && frames < 0) frames = 90;

    if (!glfwInit()) { BB_LOGE("glfwInit failed"); return 1; }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
    glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    GLFWwindow* win = glfwCreateWindow(width, height, "BimBam 2014 (desktop)", nullptr, nullptr);
    if (!win) { BB_LOGE("window creation failed"); return 1; }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);
    BB_LOGI("GL: %s / %s", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    Assets assets;
    if (!obb.empty()) assets.addSource(openZipSource(obb));
    if (!content.empty()) assets.addSource(openDirSource(content));

    Engine engine;
    engine.firstPerson = false;
    if (!place.empty()) {
        std::string err;
        if (!engine.loadPlaceXml(readText(place), err)) { BB_LOGE("place: %s", err.c_str()); return 1; }
    } else {
        engine.loadDefaultPlace();
    }
    if (!timeOfDay.empty()) engine.dm().getService("Lighting")->setProperty("TimeOfDay", std::string(timeOfDay));
    engine.start();
    if (!script.empty()) engine.scripts().runString(readText(script), script);

    Renderer renderer;
    if (!renderer.init(assets.empty() ? nullptr : &assets)) BB_LOGW("renderer init reported a GL error");
    if (!shot.empty()) renderer.lightGrid().setAsync(false);

    double last = glfwGetTime();
    for (int frame = 0; !glfwWindowShouldClose(win) && (frames < 0 || frame < frames); frame++) {
        double now = glfwGetTime();
        double dt = shot.empty() ? now - last : 1 / 60.0;
        last = now;
        glfwPollEvents();
        InputState in;
        auto key = [&](int k) { return glfwGetKey(win, k) == GLFW_PRESS; };
        in.move.y = (key(GLFW_KEY_W) ? 1.f : 0.f) - (key(GLFW_KEY_S) ? 1.f : 0.f);
        in.move.x = (key(GLFW_KEY_D) ? 1.f : 0.f) - (key(GLFW_KEY_A) ? 1.f : 0.f);
        in.jump = key(GLFW_KEY_SPACE);
        in.turn = ((key(GLFW_KEY_LEFT) ? 1.f : 0.f) - (key(GLFW_KEY_RIGHT) ? 1.f : 0.f)) * 2.0f * static_cast<float>(dt);
        engine.update(dt, in);

        CFrame cam = engine.cameraCFrame();
        CFrame orbit = CFrame(cam.p) * CFrame(Vec3(), Mat3::rotY(camYaw) * cam.r * Mat3::rotX(camPitch));
        Vec3 eye = orbit * Vec3(0, 0, camDist);
        CFrame camCF = CFrame::lookAt(eye, cam.p);
        renderer.prepare(engine, cam.p);
        int fw, fh;
        glfwGetFramebufferSize(win, &fw, &fh);
        glViewport(0, 0, fw, fh);
        Mat4 view = Mat4::fromCFrame(camCF.inverse());
        Mat4 proj = Mat4::perspective(70.0f * 3.14159265f / 180.0f, static_cast<float>(fw) / fh, 0.1f, 5000.0f);
        renderer.renderView(view, proj, eye);
        if (!shot.empty() && frame == frames - 1) {
            std::vector<unsigned char> px(static_cast<size_t>(fw) * fh * 4);
            glReadPixels(0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            stbi_flip_vertically_on_write(1);
            stbi_write_png(shot.c_str(), fw, fh, 4, px.data(), fw * 4);
            BB_LOGI("wrote %s", shot.c_str());
        }
        glfwSwapBuffers(win);
    }
    renderer.shutdown();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
