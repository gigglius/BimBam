#pragma once
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Instance.h"
#include "Physics.h"
#include "ScriptContext.h"

namespace bb {

struct InputState {
    Vec2 move;          // x = strafe right, y = forward, in [-1, 1]
    float turn = 0;     // yaw change this frame (radians, + = left)
    bool jump = false;
    bool hasHead = false;
    CFrame headLocal;   // head pose relative to the play-space origin, in studs
};

class Engine : public ScriptHost {
public:
    Engine();
    ~Engine() override;

    bool loadPlaceXml(const std::string& xml, std::string& err, bool disableScripts = true);
    void loadDefaultPlace();
    void start();
    void update(double dt, const InputState& in);

    DataModel& dm() { return *dm_; }
    ScriptContext& scripts() { return *scripts_; }
    const std::vector<BasePart*>& parts() const { return parts_; }
    CFrame cameraCFrame() const { return camera_; }  // eye/camera CFrame in world studs
    CFrame playSpaceCFrame() const { return playSpace_; }
    bool firstPerson = true;

    // ScriptHost
    double gameTime() const override { return time_; }
    RaycastResult raycast(const Vec3& origin, const Vec3& dir, const std::vector<Instance*>& ignore) override;
    void loadCharacter(Player& player) override;
    void addDebris(const InstanceRef& inst, double lifetime) override;

private:
    void collectParts();
    void updateCharacter(float dt, const InputState& in);
    void poseCharacter(float dt);
    void breakApart();

    std::shared_ptr<DataModel> dm_;
    std::unique_ptr<ScriptContext> scripts_;
    PhysicsWorld physics_;
    std::vector<BasePart*> parts_;  // non-owning view into partRefs_
    std::vector<std::shared_ptr<BasePart>> partRefs_;  // pins parts for the whole frame, including Lua callbacks
    std::vector<std::pair<std::weak_ptr<Instance>, double>> debris_;
    std::shared_ptr<Player> player_;
    std::weak_ptr<Instance> character_;
    std::set<BasePart*> touching_;
    double time_ = 0;
    double respawnAt_ = -1;
    bool scriptsDirty_ = true;
    float yaw_ = 0;
    float walkPhase_ = 0;
    float vy_ = 0;
    bool grounded_ = false;
    Vec3 lastMove_;
    CFrame camera_, playSpace_;
};

}  // namespace bb
