#include "Engine.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "Log.h"
#include "PlaceLoader.h"

namespace bb {
namespace {

constexpr float kGravity = 196.2f;
const Vec3 kCharHalf{0.9f, 2.5f, 0.9f};  // collider around torso, extends to feet

BasePart* asPart(const InstanceRef& i) { return dynamic_cast<BasePart*>(i.get()); }

std::shared_ptr<BasePart> makePart(const std::string& name, const Vec3& size, int brickColor) {
    auto p = std::static_pointer_cast<BasePart>(createInstance("Part"));
    p->name = name;
    p->size = size;
    p->setBrickColor(brickColor);
    return p;
}

}  // namespace

Engine::Engine() {
    BB_LOGI("crashstage: Engine ctor DataModel allocation begin");
    dm_ = std::make_shared<DataModel>();
    BB_LOGI("crashstage: Engine ctor DataModel allocation complete");
    BB_LOGI("crashstage: Engine ctor ScriptContext allocation begin");
    scripts_ = std::make_unique<ScriptContext>(*dm_, *this);
    BB_LOGI("crashstage: Engine ctor ScriptContext allocation complete");
    BB_LOGI("crashstage: Engine ctor callback registration begin");
    dm_->onReparented = [this](Instance* i) {
        if (dynamic_cast<ScriptInstance*>(i) || !i->children().empty()) scriptsDirty_ = true;
    };
    BB_LOGI("crashstage: Engine ctor callback registration complete");
}

Engine::~Engine() {
    scripts_.reset();
}

bool Engine::loadPlaceXml(const std::string& xml, std::string& err, bool disableScripts) { return bb::loadPlaceXml(*dm_, xml, err, disableScripts); }

void Engine::loadDefaultPlace() {
    auto ws = dm_->getService("Workspace");
    auto base = makePart("Baseplate", {512, 1.2f, 512}, 28);  // Dark green, classic baseplate
    base->anchored = true;
    base->locked = true;
    base->setCFrame(CFrame(Vec3(0, -0.6f, 0)));
    base->setParent(ws.get());
    auto spawn = std::static_pointer_cast<BasePart>(createInstance("SpawnLocation"));
    spawn->size = {6, 1.2f, 6};
    spawn->anchored = true;
    spawn->setBrickColor(194);
    spawn->setCFrame(CFrame(Vec3(0, 0.6f, 0)));
    spawn->setParent(ws.get());
}

void Engine::start() {
    BB_LOGI("crashstage: Engine::start create Player begin");
    auto players = std::static_pointer_cast<Players>(dm_->getService("Players"));
    player_ = std::static_pointer_cast<Player>(createInstance("Player"));
    player_->name = "Player1";
    player_->setParent(players.get());
    players->localPlayer = player_;
    players->playerAdded.fire({InstanceRef(player_)});
    BB_LOGI("crashstage: Player created; initial script scan begin");
    scripts_->startScriptsIn(*dm_);
    scriptsDirty_ = false;
    BB_LOGI("crashstage: initial script scan complete; character creation begin");
    loadCharacter(*player_);
    BB_LOGI("crashstage: initial character creation complete");
}

void Engine::loadCharacter(Player& player) {
    BB_LOGI("crashstage: character load begin player=%s", player.name.c_str());
    if (auto old = player.character.lock()) old->destroy();
    auto ws = dm_->getService("Workspace");
    auto model = createInstance("Model");
    model->name = player.name;

    Vec3 spawnPos{0, 0, 0};
    std::vector<InstanceRef> all;
    ws->collectDescendants(all);
    for (auto& i : all)
        if (i->className == "SpawnLocation")
            if (auto* sp = asPart(i)) { spawnPos = sp->cframe.p + Vec3(0, sp->size.y / 2, 0); break; }

    Vec3 torsoPos = spawnPos + Vec3(0, 3.0f + 0.05f, 0);
    struct L { const char* name; Vec3 size; int color; Vec3 off; };
    const L limbs[] = {
        {"Head", {2, 1, 1}, 24, {0, 1.5f, 0}},
        {"Torso", {2, 2, 1}, 23, {0, 0, 0}},
        {"Left Arm", {1, 2, 1}, 24, {-1.5f, 0, 0}},
        {"Right Arm", {1, 2, 1}, 24, {1.5f, 0, 0}},
        {"Left Leg", {1, 2, 1}, 37, {-0.5f, -2, 0}},
        {"Right Leg", {1, 2, 1}, 37, {0.5f, -2, 0}},
    };
    BB_LOGI("crashstage: character spawn position=(%.2f, %.2f, %.2f)", spawnPos.x, spawnPos.y, spawnPos.z);
    for (auto& l : limbs) {
        auto p = makePart(l.name, l.size, l.color);
        p->characterLimb = true;
        p->anchored = true;  // driven kinematically by the character controller
        p->canCollide = false;
        for (int& s : p->surfaces) s = kSmooth;
        if (std::string(l.name) == "Torso") { p->surfaces[3] = kInlet; p->surfaces[0] = kInlet; }
        p->setCFrame(CFrame(torsoPos + l.off, Mat3::rotY(yaw_)));
        p->setParent(model.get());
    }
    auto hum = createInstance("Humanoid");
    hum->setParent(model.get());
    model->attrs["PrimaryPart"] = model->findFirstChild("Head");
    model->setParent(ws.get());
    player.character = model;
    character_ = model;
    vy_ = 0;
    respawnAt_ = -1;
    touching_.clear();
    player.characterAdded.fire({model});
    scriptsDirty_ = true;
    BB_LOGI("crashstage: character load complete limbs=%zu", sizeof(limbs) / sizeof(limbs[0]));
}

void Engine::addDebris(const InstanceRef& inst, double lifetime) { debris_.push_back({inst, time_ + lifetime}); }

RaycastResult Engine::raycast(const Vec3& origin, const Vec3& dir, const std::vector<Instance*>& ignore) {
    RaycastResult best;
    float bestT = 2;
    for (auto* p : parts_) {
        bool skip = false;
        for (auto* ig : ignore)
            if (p == ig || p->isDescendantOf(ig)) { skip = true; break; }
        if (skip) continue;
        float t;
        Vec3 n;
        if (rayOBB(origin, dir, partOBB(*p), t, n) && t < bestT) {
            bestT = t;
            best.part = p->ref();
            best.position = origin + dir * t;
            best.normal = n;
        }
    }
    return best;
}

void Engine::collectParts() {
    parts_.clear();
    partRefs_.clear();
    std::vector<Instance*> stack{dm_->getService("Workspace").get()};
    while (!stack.empty()) {
        Instance* i = stack.back();
        stack.pop_back();
        if (auto* p = dynamic_cast<BasePart*>(i)) {
            auto keepAlive = std::dynamic_pointer_cast<BasePart>(i->ref());
            if (keepAlive) {
                partRefs_.push_back(std::move(keepAlive));
                parts_.push_back(p);
            }
        }
        for (auto& c : i->children()) stack.push_back(c.get());
    }
}

void Engine::update(double dtIn, const InputState& in) {
    float dt = static_cast<float>(std::min(dtIn, 0.1));
    time_ += dt;
    auto rs = std::static_pointer_cast<RunService>(dm_->getService("RunService"));
    if (scriptsDirty_) {
        scriptsDirty_ = false;
        scripts_->startScriptsIn(*dm_);
    }
    rs->stepped.fire({time_, static_cast<double>(dt)});
    scripts_->step();

    for (size_t i = 0; i < debris_.size();) {
        auto inst = debris_[i].first.lock();
        if (!inst || debris_[i].second <= time_) {
            if (inst) inst->destroy();
            debris_[i] = debris_.back();
            debris_.pop_back();
        } else {
            i++;
        }
    }

    collectParts();
    physics_.step(parts_, dt, kGravity);

    // Do not destroy an instance while iterating the raw collision snapshot. Keep
    // strong references to every fallen part until cleanup has completed, then
    // rebuild the snapshot before character collision processing.
    std::vector<std::shared_ptr<BasePart>> fallen;
    for (const auto& p : partRefs_)
        if (!p->anchored && p->cframe.p.y < -500) fallen.push_back(p);
    for (const auto& p : fallen) p->destroy();
    collectParts();
    for (auto it = touching_.begin(); it != touching_.end();) {
        if (std::find(parts_.begin(), parts_.end(), *it) == parts_.end()) it = touching_.erase(it);
        else ++it;
    }
    updateCharacter(dt, in);
    collectParts();
    rs->heartbeat.fire({static_cast<double>(dt)});
    rs->renderStepped.fire({static_cast<double>(dt)});
}

void Engine::breakApart() {
    auto model = character_.lock();
    if (!model) return;
    for (auto& c : model->children())
        if (auto* p = asPart(c)) {
            p->characterLimb = false;
            p->anchored = false;
            p->canCollide = true;
            p->sleeping = false;
            float a = static_cast<float>(std::rand() % 628) / 100.0f;
            p->velocity = Vec3(std::cos(a) * 8, 15, std::sin(a) * 8);
        }
    respawnAt_ = time_ + 5;
}

void Engine::updateCharacter(float dt, const InputState& in) {
    yaw_ += in.turn;
    auto model = character_.lock();
    if (respawnAt_ >= 0) {
        if (time_ >= respawnAt_ && player_) loadCharacter(*player_);
        model = character_.lock();
    }
    // Keep the active character and its critical children alive across synchronous
    // Lua callbacks. A Touched handler may call LoadCharacter and destroy this model.
    auto torsoRef = model ? std::dynamic_pointer_cast<BasePart>(model->findFirstChild("Torso")) : nullptr;
    auto humRef = model ? std::dynamic_pointer_cast<Humanoid>(model->findFirstChildOfClass("Humanoid")) : nullptr;
    BasePart* torso = torsoRef.get();
    Humanoid* hum = humRef.get();
    if (!torso || !hum) {
        if (model && respawnAt_ < 0) respawnAt_ = time_ + 5;
        return;
    }
    if (hum->dead) {
        if (respawnAt_ < 0) breakApart();
        camera_ = CFrame(torso->cframe.p + Vec3(0, 1.5f, 0), Mat3::rotY(yaw_));
        playSpace_ = CFrame(torso->cframe.p - Vec3(0, 3, 0), Mat3::rotY(yaw_));
        return;
    }

    // Locomotion relative to view yaw (head yaw in VR).
    float viewYaw = yaw_;
    if (in.hasHead) {
        Vec3 f = in.headLocal.look();
        viewYaw += std::atan2(-f.x, -f.z);
    }
    Vec3 fwd{-std::sin(viewYaw), 0, -std::cos(viewYaw)};
    Vec3 right{std::cos(viewYaw), 0, -std::sin(viewYaw)};
    Vec3 wish = right * in.move.x + fwd * in.move.y;
    float wl = length(wish);
    if (wl > 1) wish = wish / wl;
    Vec3 horiz = wish * hum->walkSpeed;
    if ((in.jump || hum->jump) && grounded_) {
        vy_ = hum->jumpPower;
        hum->jump = false;
        hum->jumping.fire({true});
    }
    vy_ -= kGravity * dt;

    Vec3 center = torso->cframe.p + Vec3(0, -0.5f, 0);
    Vec3 delta = horiz * dt + Vec3(0, vy_ * dt, 0);
    int steps = std::max(1, static_cast<int>(length(delta) / 0.4f) + 1);
    grounded_ = false;
    std::set<BasePart*> nowTouching;
    for (int s = 0; s < steps; s++) {
        center += delta / static_cast<float>(steps);
        for (auto* p : parts_) {
            if (p->characterLimb) continue;
            OBB me = aabbOBB(center - kCharHalf, center + kCharHalf);
            OBB other = partOBB(*p);
            Vec3 lo, hi;
            obbBounds(other, lo, hi);
            Vec3 clo = center - kCharHalf, chi = center + kCharHalf;
            if (lo.x > chi.x || hi.x < clo.x || lo.y > chi.y + 0.1f || hi.y < clo.y - 0.1f || lo.z > chi.z || hi.z < clo.z)
                continue;
            Vec3 mtv;
            OBB probe = me;
            probe.h = probe.h + Vec3(0.05f, 0.1f, 0.05f);
            if (obbOverlap(probe, other, nullptr)) nowTouching.insert(p);
            if (!p->canCollide || !obbOverlap(me, other, &mtv)) continue;
            // Auto step-up for small ledges (2014 humanoids climb ~1 stud steps).
            if (mtv.y <= 0.0f && hi.y - clo.y < 1.1f && hi.y - clo.y > 0) mtv = Vec3(0, hi.y - clo.y + 0.01f, 0);
            center += mtv;
            Vec3 n = normalize(mtv);
            if (n.y > 0.6f) { grounded_ = true; if (vy_ < 0) vy_ = 0; }
            if (n.y < -0.6f && vy_ > 0) vy_ = 0;
        }
    }
    for (auto* p : nowTouching)
        if (!touching_.count(p)) {
            auto leg = model->findFirstChild("Left Leg");
            p->touched.fire({leg ? leg : torsoRef});
            if (character_.lock() != model || model->destroyed || torsoRef->destroyed || humRef->destroyed) return;
        }
    for (auto* p : touching_)
        if (!nowTouching.count(p) && std::find(parts_.begin(), parts_.end(), p) != parts_.end()) {
            auto keepAlive = p->ref();
            p->touchEnded.fire({torsoRef});
            if (character_.lock() != model || model->destroyed || torsoRef->destroyed || humRef->destroyed) return;
        }
    touching_ = nowTouching;
    if (hum->dead) return;  // a Touched handler may have killed us
    if (center.y < -500) hum->setHealth(0);

    float faceYaw = yaw_;
    if (wl > 0.1f) faceYaw = std::atan2(-wish.x, -wish.z);
    else if (in.hasHead) faceYaw = viewYaw;
    lastMove_ = horiz;
    torso->setCFrame(CFrame(center + Vec3(0, 0.5f, 0), Mat3::rotY(faceYaw)));
    walkPhase_ += (grounded_ ? length(horiz) : 0) * dt * 0.6f;
    poseCharacter(dt);

    playSpace_ = CFrame(center - Vec3(0, kCharHalf.y, 0), Mat3::rotY(yaw_));
    if (in.hasHead) {
        // Keep the eye at head height regardless of the player's real height.
        CFrame head = in.headLocal;
        head.p = Vec3(head.p.x, 0, head.p.z);
        camera_ = playSpace_ * head;
        camera_.p.y = torso->cframe.p.y + 1.5f;
    } else {
        camera_ = CFrame(torso->cframe.p + Vec3(0, 1.5f, 0), Mat3::rotY(yaw_));
    }
    if (auto head = asPart(model->findFirstChild("Head"))) head->hiddenLocally = firstPerson;
}

void Engine::poseCharacter(float) {
    auto model = character_.lock();
    BasePart* torso = asPart(model->findFirstChild("Torso"));
    float swing = grounded_ ? std::sin(walkPhase_) * std::min(1.0f, length(lastMove_) / 8.0f) * 0.9f : 0.0f;
    float armUp = grounded_ ? 0 : 3.14159f;  // classic arms-up pose while airborne
    struct J { const char* name; Vec3 pivot; Vec3 limbOff; float angle; };
    const J joints[] = {
        {"Head", {0, 1, 0}, {0, 0.5f, 0}, 0},
        {"Left Arm", {-1.5f, 0.5f, 0}, {0, -0.5f, 0}, armUp ? armUp : -swing},
        {"Right Arm", {1.5f, 0.5f, 0}, {0, -0.5f, 0}, armUp ? armUp : swing},
        {"Left Leg", {-0.5f, -1, 0}, {0, -1, 0}, swing},
        {"Right Leg", {0.5f, -1, 0}, {0, -1, 0}, -swing},
    };
    for (auto& j : joints) {
        BasePart* p = asPart(model->findFirstChild(j.name));
        if (!p) continue;
        CFrame local = CFrame(j.pivot) * CFrame(Vec3(), Mat3::rotX(j.angle)) * CFrame(j.limbOff);
        p->setCFrame(torso->cframe * local);
    }
}

}  // namespace bb
