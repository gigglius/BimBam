#include "Instance.h"

#include <algorithm>

#include "BrickColor.h"

namespace bb {

// ---------------------------------------------------------------- Enums

const EnumType kPartTypeEnum{"PartType", {{"Ball", 0}, {"Block", 1}, {"Cylinder", 2}}};
const EnumType kSurfaceTypeEnum{"SurfaceType", {{"Smooth", 0}, {"Glue", 1}, {"Weld", 2}, {"Studs", 3}, {"Inlet", 4},
                                                {"Universal", 5}, {"Hinge", 6}, {"Motor", 7}, {"SteppingMotor", 8},
                                                {"Unjoinable", 9}, {"SmoothNoOutlines", 10}}};
const EnumType kMaterialEnum{"Material", {{"Plastic", 256}, {"SmoothPlastic", 272}, {"Neon", 288}, {"Wood", 512},
                                          {"WoodPlanks", 528}, {"Marble", 784}, {"Slate", 800}, {"Concrete", 816},
                                          {"Granite", 832}, {"Brick", 848}, {"Pebble", 864}, {"Cobblestone", 880},
                                          {"CorrodedMetal", 1040}, {"DiamondPlate", 1056}, {"Foil", 1072},
                                          {"Metal", 1088}, {"Grass", 1280}, {"Sand", 1296}, {"Fabric", 1312},
                                          {"Ice", 1536}}};
const EnumType kFormFactorEnum{"FormFactor", {{"Symmetric", 0}, {"Brick", 1}, {"Plate", 2}, {"Custom", 3}}};
const EnumType kNormalIdEnum{"NormalId", {{"Right", 0}, {"Top", 1}, {"Back", 2}, {"Left", 3}, {"Bottom", 4}, {"Front", 5}}};
static const EnumType kHumanoidStateEnum{"HumanoidStateType", {{"FallingDown", 0}, {"Running", 8}, {"Jumping", 3},
                                                               {"Freefall", 5}, {"Dead", 15}, {"Physics", 16}}};
static const EnumType kKeyCodeEnum{"KeyCode", {{"Unknown", 0}, {"Space", 32}, {"W", 119}, {"A", 97}, {"S", 115}, {"D", 100}}};

const std::vector<const EnumType*>& allEnumTypes() {
    static const std::vector<const EnumType*> all = {&kPartTypeEnum, &kSurfaceTypeEnum, &kMaterialEnum, &kFormFactorEnum,
                                                     &kNormalIdEnum, &kHumanoidStateEnum, &kKeyCodeEnum};
    return all;
}

const EnumType* findEnumType(const std::string& name) {
    for (auto* e : allEnumTypes())
        if (name == e->name) return e;
    return nullptr;
}

const char* EnumType::nameOf(int v) const {
    for (auto& i : items)
        if (i.value == v) return i.name;
    return "Unknown";
}

bool EnumType::valueOf(const std::string& n, int& out) const {
    for (auto& i : items)
        if (n == i.name) { out = i.value; return true; }
    return false;
}

// ---------------------------------------------------------------- Signal

std::function<void(Connection&, const Args&)> Signal::luaDispatcher;
std::function<void(Connection&)> Signal::luaReleaser;

Signal::~Signal() { disconnectAll(); }

std::shared_ptr<Connection> Signal::connect(std::function<void(const Args&)> fn) {
    auto c = std::make_shared<Connection>();
    c->fn = std::move(fn);
    conns_.push_back(c);
    return c;
}

std::shared_ptr<Connection> Signal::connectLua(int ref) {
    auto c = std::make_shared<Connection>();
    c->luaRef = ref;
    conns_.push_back(c);
    return c;
}

void Signal::fire(const Args& args) {
    if (conns_.empty()) return;
    auto snapshot = conns_;
    for (auto& c : snapshot) {
        if (!c->connected) continue;
        if (c->fn) c->fn(args);
        else if (luaDispatcher) luaDispatcher(*c, args);
    }
    conns_.erase(std::remove_if(conns_.begin(), conns_.end(), [](const std::shared_ptr<Connection>& c) {
                     if (!c->connected && luaReleaser && c->luaRef >= 0) luaReleaser(*c);
                     return !c->connected;
                 }),
                 conns_.end());
}

void Signal::disconnectAll() {
    for (auto& c : conns_) {
        c->connected = false;
        if (luaReleaser && c->luaRef >= 0) luaReleaser(*c);
    }
    conns_.clear();
}

// ---------------------------------------------------------------- Class table

namespace {
const std::unordered_map<std::string, std::string>& classParents() {
    static const std::unordered_map<std::string, std::string> t = {
        {"Instance", ""},
        {"PVInstance", "Instance"},
        {"BasePart", "PVInstance"},
        {"FormFactorPart", "BasePart"},
        {"Part", "FormFactorPart"},
        {"SpawnLocation", "Part"},
        {"Seat", "Part"},
        {"SkateboardPlatform", "Part"},
        {"WedgePart", "FormFactorPart"},
        {"CornerWedgePart", "BasePart"},
        {"TrussPart", "BasePart"},
        {"Model", "PVInstance"},
        {"Workspace", "Model"},
        {"Folder", "Instance"},
        {"Configuration", "Instance"},
        {"LuaSourceContainer", "Instance"},
        {"BaseScript", "LuaSourceContainer"},
        {"Script", "BaseScript"},
        {"LocalScript", "Script"},
        {"ModuleScript", "LuaSourceContainer"},
        {"Humanoid", "Instance"},
        {"Player", "Instance"},
        {"Players", "Instance"},
        {"DataModel", "Instance"},
        {"Lighting", "Instance"},
        {"RunService", "Instance"},
        {"Debris", "Instance"},
        {"ReplicatedStorage", "Instance"},
        {"ReplicatedFirst", "Instance"},
        {"ServerScriptService", "Instance"},
        {"ServerStorage", "Instance"},
        {"StarterGui", "Instance"},
        {"StarterPack", "Instance"},
        {"StarterPlayer", "Instance"},
        {"SoundService", "Instance"},
        {"Teams", "Instance"},
        {"Chat", "Instance"},
        {"InsertService", "Instance"},
        {"ContentProvider", "Instance"},
        {"UserInputService", "Instance"},
        {"Backpack", "Instance"},
        {"Camera", "Instance"},
        {"Sky", "Instance"},
        {"Sound", "Instance"},
        {"Decal", "Instance"},
        {"Texture", "Decal"},
        {"DataModelMesh", "Instance"},
        {"SpecialMesh", "DataModelMesh"},
        {"BlockMesh", "DataModelMesh"},
        {"CylinderMesh", "DataModelMesh"},
        {"JointInstance", "Instance"},
        {"Weld", "JointInstance"},
        {"Snap", "JointInstance"},
        {"Motor6D", "JointInstance"},
        {"Tool", "Instance"},
        {"HopperBin", "Instance"},
        {"Fire", "Instance"},
        {"Smoke", "Instance"},
        {"Sparkles", "Instance"},
        {"PointLight", "Instance"},
        {"ClickDetector", "Instance"},
        {"ValueBase", "Instance"},
        {"IntValue", "ValueBase"},
        {"NumberValue", "ValueBase"},
        {"StringValue", "ValueBase"},
        {"BoolValue", "ValueBase"},
        {"ObjectValue", "ValueBase"},
        {"Vector3Value", "ValueBase"},
        {"CFrameValue", "ValueBase"},
        {"Color3Value", "ValueBase"},
        {"BrickColorValue", "ValueBase"},
        {"Hint", "Instance"},
        {"Message", "Hint"},
        {"Team", "Instance"},
        {"BodyVelocity", "Instance"},
        {"BodyPosition", "Instance"},
        {"BodyGyro", "Instance"},
        {"BodyForce", "Instance"},
    };
    return t;
}

const char* const kServices[] = {"Workspace", "Players", "Lighting", "ReplicatedStorage", "ReplicatedFirst",
                                 "ServerScriptService", "ServerStorage", "StarterGui", "StarterPack",
                                 "StarterPlayer", "SoundService", "Teams", "Chat", "Debris", "RunService",
                                 "InsertService", "ContentProvider", "UserInputService"};
}  // namespace

bool classIsKnown(const std::string& c) { return classParents().count(c) > 0; }

bool classIsA(const std::string& className, const std::string& base) {
    if (base == "Instance") return true;
    const auto& t = classParents();
    std::string c = className;
    for (int guard = 0; guard < 16 && !c.empty(); guard++) {
        if (c == base) return true;
        auto it = t.find(c);
        if (it == t.end()) return false;
        c = it->second;
    }
    return false;
}

bool isServiceClass(const std::string& c) {
    for (auto* s : kServices)
        if (c == s) return true;
    return false;
}

static Value defaultValueFor(const std::string& cls) {
    if (cls == "IntValue" || cls == "NumberValue") return 0.0;
    if (cls == "StringValue") return std::string();
    if (cls == "BoolValue") return false;
    if (cls == "ObjectValue") return InstanceRef();
    if (cls == "Vector3Value") return Vec3();
    if (cls == "CFrameValue") return CFrame();
    if (cls == "Color3Value") return Color3();
    if (cls == "BrickColorValue") return BrickColorValue{194};
    return {};
}

InstanceRef createInstance(const std::string& cls) {
    InstanceRef inst;
    if (classIsA(cls, "BasePart")) inst = std::make_shared<BasePart>(cls);
    else if (cls == "Humanoid") inst = std::make_shared<Humanoid>();
    else if (classIsA(cls, "LuaSourceContainer")) inst = std::make_shared<ScriptInstance>(cls);
    else if (cls == "Player") inst = std::make_shared<Player>();
    else if (cls == "Players") inst = std::make_shared<Players>();
    else if (cls == "RunService") inst = std::make_shared<RunService>();
    else if (cls == "DataModel") inst = std::make_shared<DataModel>();
    else inst = std::make_shared<Instance>(cls);

    if (cls == "Lighting") {
        inst->attrs["TimeOfDay"] = std::string("14:00:00");
        inst->attrs["Ambient"] = Color3(0, 0, 0);
        inst->attrs["OutdoorAmbient"] = Color3::rgb(127, 127, 127);
        inst->attrs["Brightness"] = 1.0;
        inst->attrs["FogEnd"] = 100000.0;
        inst->attrs["FogStart"] = 0.0;
        inst->attrs["FogColor"] = Color3::rgb(192, 192, 192);
        inst->attrs["ShadowColor"] = Color3::rgb(179, 179, 184);
        inst->attrs["GlobalShadows"] = false;
    } else if (cls == "Workspace") {
        inst->attrs["Gravity"] = 196.2;
        inst->attrs["FallenPartsDestroyHeight"] = -500.0;
    } else if (classIsA(cls, "ValueBase")) {
        inst->attrs["Value"] = defaultValueFor(cls);
    } else if (cls == "Model" || cls == "Folder") {
    }
    if (isServiceClass(cls) && cls != "RunService" && cls != "Players") inst->name = cls;
    return inst;
}

// ---------------------------------------------------------------- Instance

Instance::Instance(std::string cls) : className(std::move(cls)), name(className) {}

Instance::Instance(const Instance& o)
    : std::enable_shared_from_this<Instance>(),
      className(o.className),
      name(o.name),
      archivable(o.archivable),
      attrs(o.attrs) {}

Instance::~Instance() {
    for (auto& c : children_) c->parent_ = nullptr;
}

bool Instance::isDescendantOf(const Instance* a) const {
    for (Instance* p = parent_; p; p = p->parent_)
        if (p == a) return true;
    return false;
}

DataModel* Instance::dataModel() const {
    const Instance* p = this;
    while (p->parent_) p = p->parent_;
    return p->className == "DataModel" ? const_cast<DataModel*>(static_cast<const DataModel*>(p)) : nullptr;
}

bool Instance::setParent(Instance* np, std::string* err) {
    if (np == parent_) return true;
    if (destroyed) {
        if (err) *err = "The Parent property of " + name + " is locked";
        return false;
    }
    if (np == this || (np && np->isDescendantOf(this))) {
        if (err) *err = "Attempt to set parent of " + fullName() + " to " + (np ? np->fullName() : "nil") +
                        " would result in circular reference";
        return false;
    }
    InstanceRef self = shared_from_this();
    Instance* old = parent_;
    if (old) {
        auto& v = old->children_;
        v.erase(std::remove(v.begin(), v.end(), self), v.end());
        parent_ = nullptr;
        old->childRemoved.fire({self});
    }
    if (np) {
        parent_ = np;
        np->children_.push_back(self);
        np->childAdded.fire({self});
        for (Instance* a = np; a; a = a->parent_) a->descendantAdded.fire({self});
    }
    propertyChanged("Parent");
    ancestryChanged.fire({self, np ? Value(np->shared_from_this()) : Value()});
    if (DataModel* dm = dataModel()) {
        if (dm->onReparented) dm->onReparented(this);
    }
    return true;
}

InstanceRef Instance::findFirstChild(const std::string& n, bool recursive) const {
    for (auto& c : children_)
        if (c->name == n) return c;
    if (recursive)
        for (auto& c : children_)
            if (auto r = c->findFirstChild(n, true)) return r;
    return nullptr;
}

InstanceRef Instance::findFirstChildOfClass(const std::string& cls) const {
    for (auto& c : children_)
        if (c->className == cls) return c;
    return nullptr;
}

std::string Instance::fullName() const {
    if (!parent_ || parent_->className == "DataModel") return name;
    return parent_->fullName() + "." + name;
}

void Instance::destroy() {
    // setParent(nullptr) can drop the final tree-owned reference. Pin this
    // instance until recursive destruction and signal cleanup have completed.
    auto keepAlive = weak_from_this().lock();
    if (destroyed) return;
    setParent(nullptr);
    destroyed = true;
    auto kids = children_;
    for (auto& c : kids) c->destroy();
    changed.disconnectAll();
    childAdded.disconnectAll();
    childRemoved.disconnectAll();
    descendantAdded.disconnectAll();
    ancestryChanged.disconnectAll();
}

void Instance::clearAllChildren() {
    auto kids = children_;
    for (auto& c : kids) c->destroy();
}

InstanceRef Instance::clone() const {
    if (!archivable) return nullptr;
    InstanceRef c = cloneSelf();
    c->parent_ = nullptr;
    c->children_.clear();
    c->destroyed = false;
    for (auto& ch : children_) {
        if (auto cc = ch->clone()) {
            cc->parent_ = c.get();
            c->children_.push_back(cc);
        }
    }
    return c;
}

void Instance::collectDescendants(std::vector<InstanceRef>& out) const {
    for (auto& c : children_) {
        out.push_back(c);
        c->collectDescendants(out);
    }
}

void Instance::propertyChanged(const std::string& prop) {
    if (!changed.empty()) {
        if (isA("ValueBase") && prop == "Value") changed.fire({attrs["Value"]});
        else changed.fire({prop});
    }
}

bool Instance::getProperty(const std::string& p, Value& out) const {
    if (p == "Name") { out = name; return true; }
    if (p == "ClassName" || p == "className") { out = className; return true; }
    if (p == "Parent") { out = parent_ ? Value(const_cast<Instance*>(parent_)->shared_from_this()) : Value(); return true; }
    if (p == "Archivable" || p == "archivable") { out = archivable; return true; }
    auto it = attrs.find(p);
    if (it != attrs.end()) { out = it->second; return true; }
    return false;
}

bool Instance::setProperty(const std::string& p, const Value& v, std::string* err) {
    if (p == "Name") {
        if (auto s = std::get_if<std::string>(&v)) name = *s;
        else if (auto d = std::get_if<double>(&v)) name = std::to_string(*d);
        else { if (err) *err = "bad Name"; return false; }
        propertyChanged(p);
        return true;
    }
    if (p == "Parent") {
        if (std::holds_alternative<std::monostate>(v)) return setParent(nullptr, err);
        if (auto r = std::get_if<InstanceRef>(&v)) return setParent(r->get(), err);
        if (err) *err = "Parent must be an Instance";
        return false;
    }
    if (p == "Archivable") {
        if (auto b = std::get_if<bool>(&v)) archivable = *b;
        return true;
    }
    if (p == "ClassName") { if (err) *err = "ClassName is read-only"; return false; }
    auto it = attrs.find(p);
    if (it == attrs.end()) {
        if (err) *err = p + " is not a valid member of " + className;
        return false;
    }
    if (isA("ValueBase") && p == "Value") {
        Value nv = v;
        if (className == "IntValue")
            if (auto d = std::get_if<double>(&v)) nv = static_cast<double>(static_cast<long long>(*d));
        if (className == "StringValue")
            if (auto d = std::get_if<double>(&v)) nv = std::to_string(*d);
        it->second = nv;
    } else {
        it->second = v;
    }
    propertyChanged(p);
    return true;
}

Signal* Instance::findSignal(const std::string& n) {
    if (n == "Changed") return &changed;
    if (n == "ChildAdded") return &childAdded;
    if (n == "ChildRemoved") return &childRemoved;
    if (n == "AncestryChanged") return &ancestryChanged;
    if (n == "DescendantAdded") return &descendantAdded;
    return nullptr;
}

// ---------------------------------------------------------------- Value helpers

static bool asFloat(const Value& v, float& out) {
    if (auto d = std::get_if<double>(&v)) { out = static_cast<float>(*d); return true; }
    return false;
}

static bool asBool(const Value& v, bool& out) {
    if (auto b = std::get_if<bool>(&v)) { out = *b; return true; }
    if (std::holds_alternative<std::monostate>(v)) { out = false; return true; }
    return false;
}

static bool asEnum(const Value& v, const EnumType& t, int& out) {
    if (auto e = std::get_if<EnumValue>(&v)) { out = e->value; return e->type == &t; }
    if (auto d = std::get_if<double>(&v)) { out = static_cast<int>(*d); return true; }
    if (auto s = std::get_if<std::string>(&v)) return t.valueOf(*s, out);
    return false;
}

// ---------------------------------------------------------------- BasePart

BasePart::BasePart(std::string cls) : Instance(std::move(cls)) {
    name = className == "Part" ? "Part" : className;
    color = brickColorToColor3(brickColorByNumber(brickColor));
    if (className == "SpawnLocation") {
        size = {6, 1.2f, 6};
        anchored = true;
    } else if (className == "TrussPart") {
        size = {2, 2, 2};
    }
}

PartShape BasePart::renderShape() const {
    if (className == "WedgePart") return PartShape::Wedge;
    if (className == "CornerWedgePart") return PartShape::CornerWedge;
    return static_cast<PartShape>(shape);
}

void BasePart::setBrickColor(int number) {
    const auto& bc = brickColorByNumber(number);
    brickColor = bc.number;
    color = brickColorToColor3(bc);
}

bool BasePart::getProperty(const std::string& p, Value& out) const {
    if (p == "CFrame") { out = cframe; return true; }
    if (p == "Position" || p == "position") { out = cframe.p; return true; }
    if (p == "Size" || p == "size") { out = size; return true; }
    if (p == "BrickColor" || p == "brickColor") { out = BrickColorValue{brickColor}; return true; }
    if (p == "Color") { out = color; return true; }
    if (p == "Transparency") { out = static_cast<double>(transparency); return true; }
    if (p == "Reflectance") { out = static_cast<double>(reflectance); return true; }
    if (p == "Elasticity") { out = static_cast<double>(elasticity); return true; }
    if (p == "Friction") { out = static_cast<double>(friction); return true; }
    if (p == "Anchored") { out = anchored; return true; }
    if (p == "CanCollide") { out = canCollide; return true; }
    if (p == "Locked") { out = locked; return true; }
    if (p == "Velocity") { out = velocity; return true; }
    if (p == "RotVelocity") { out = rotVelocity; return true; }
    if (p == "Shape" || p == "shape") { out = EnumValue{&kPartTypeEnum, shape}; return true; }
    if (p == "Material") { out = EnumValue{&kMaterialEnum, material}; return true; }
    if (p == "FormFactor" || p == "formFactor") { out = EnumValue{&kFormFactorEnum, 3}; return true; }
    if (p == "Rotation") {
        float rx, ry, rz;
        cframe.r.toEulerXYZ(rx, ry, rz);
        out = Vec3(rx * 180 / kPi, ry * 180 / kPi, rz * 180 / kPi);
        return true;
    }
    for (int i = 0; i < 6; i++)
        if (p == kSurfaceProps[i]) { out = EnumValue{&kSurfaceTypeEnum, surfaces[i]}; return true; }
    return Instance::getProperty(p, out);
}

bool BasePart::setProperty(const std::string& p, const Value& v, std::string* err) {
    auto bad = [&](const char* type) {
        if (err) *err = "bad value for " + p + " (" + type + " expected)";
        return false;
    };
    bool ok = true;
    if (p == "CFrame") {
        if (auto c = std::get_if<CFrame>(&v)) setCFrame(*c); else return bad("CFrame");
    } else if (p == "Position" || p == "position") {
        if (auto c = std::get_if<Vec3>(&v)) { cframe.p = *c; sleeping = false; } else return bad("Vector3");
    } else if (p == "Size" || p == "size") {
        if (auto c = std::get_if<Vec3>(&v)) { size = vmax(*c, Vec3(0.2f, 0.2f, 0.2f)); sleeping = false; } else return bad("Vector3");
    } else if (p == "BrickColor" || p == "brickColor") {
        if (auto b = std::get_if<BrickColorValue>(&v)) setBrickColor(b->number);
        else if (auto d = std::get_if<double>(&v)) setBrickColor(static_cast<int>(*d));
        else return bad("BrickColor");
    } else if (p == "Color") {
        if (auto c = std::get_if<Color3>(&v)) { color = *c; brickColor = brickColorNearest(*c).number; } else return bad("Color3");
    } else if (p == "Transparency") {
        ok = asFloat(v, transparency);
    } else if (p == "Reflectance") {
        ok = asFloat(v, reflectance);
    } else if (p == "Elasticity") {
        ok = asFloat(v, elasticity);
    } else if (p == "Friction") {
        ok = asFloat(v, friction);
    } else if (p == "Anchored") {
        ok = asBool(v, anchored);
        sleeping = false;
        if (anchored) velocity = rotVelocity = Vec3();
    } else if (p == "CanCollide") {
        ok = asBool(v, canCollide);
    } else if (p == "Locked") {
        ok = asBool(v, locked);
    } else if (p == "Velocity") {
        if (auto c = std::get_if<Vec3>(&v)) { velocity = *c; sleeping = false; } else return bad("Vector3");
    } else if (p == "RotVelocity") {
        if (auto c = std::get_if<Vec3>(&v)) rotVelocity = *c; else return bad("Vector3");
    } else if (p == "Shape" || p == "shape") {
        ok = asEnum(v, kPartTypeEnum, shape);
    } else if (p == "Material") {
        ok = asEnum(v, kMaterialEnum, material);
    } else if (p == "FormFactor" || p == "formFactor") {
    } else if (p == "Rotation") {
        if (auto c = std::get_if<Vec3>(&v))
            cframe.r = Mat3::fromEulerXYZ(c->x * kPi / 180, c->y * kPi / 180, c->z * kPi / 180);
        else return bad("Vector3");
    } else {
        bool found = false;
        for (int i = 0; i < 6; i++)
            if (p == kSurfaceProps[i]) { ok = asEnum(v, kSurfaceTypeEnum, surfaces[i]); found = true; }
        if (!found) return Instance::setProperty(p, v, err);
    }
    if (!ok) return bad("valid");
    propertyChanged(p);
    return true;
}

Signal* BasePart::findSignal(const std::string& n) {
    if (n == "Touched") return &touched;
    if (n == "TouchEnded") return &touchEnded;
    return Instance::findSignal(n);
}

// ---------------------------------------------------------------- Humanoid

void Humanoid::setHealth(float h) {
    h = std::clamp(h, 0.0f, maxHealth);
    if (h == health) return;
    health = h;
    healthChanged.fire({static_cast<double>(health)});
    propertyChanged("Health");
    if (health <= 0 && !dead) {
        dead = true;
        died.fire({});
    }
}

bool Humanoid::getProperty(const std::string& p, Value& out) const {
    if (p == "Health") { out = static_cast<double>(health); return true; }
    if (p == "MaxHealth") { out = static_cast<double>(maxHealth); return true; }
    if (p == "WalkSpeed") { out = static_cast<double>(walkSpeed); return true; }
    if (p == "JumpPower") { out = static_cast<double>(jumpPower); return true; }
    if (p == "Jump") { out = jump; return true; }
    if (p == "Sit") { out = sit; return true; }
    return Instance::getProperty(p, out);
}

bool Humanoid::setProperty(const std::string& p, const Value& v, std::string* err) {
    float f;
    if (p == "Health") { if (!asFloat(v, f)) return false; setHealth(f); return true; }
    if (p == "MaxHealth") { if (!asFloat(v, f)) return false; maxHealth = f; health = std::min(health, f); }
    else if (p == "WalkSpeed") { if (!asFloat(v, f)) return false; walkSpeed = f; }
    else if (p == "JumpPower") { if (!asFloat(v, f)) return false; jumpPower = f; }
    else if (p == "Jump") { if (!asBool(v, jump)) return false; }
    else if (p == "Sit") { if (!asBool(v, sit)) return false; }
    else return Instance::setProperty(p, v, err);
    propertyChanged(p);
    return true;
}

Signal* Humanoid::findSignal(const std::string& n) {
    if (n == "Died") return &died;
    if (n == "HealthChanged") return &healthChanged;
    if (n == "Jumping") return &jumping;
    if (n == "Running") return &running;
    return Instance::findSignal(n);
}

// ---------------------------------------------------------------- Scripts / players

bool ScriptInstance::getProperty(const std::string& p, Value& out) const {
    if (p == "Source") { out = source; return true; }
    if (p == "Disabled") { out = disabled; return true; }
    return Instance::getProperty(p, out);
}

bool ScriptInstance::setProperty(const std::string& p, const Value& v, std::string* err) {
    if (p == "Source") { if (auto s = std::get_if<std::string>(&v)) source = *s; else return false; }
    else if (p == "Disabled") { if (!asBool(v, disabled)) return false; }
    else return Instance::setProperty(p, v, err);
    propertyChanged(p);
    return true;
}

bool Player::getProperty(const std::string& p, Value& out) const {
    if (p == "Character") { out = character.lock(); return true; }
    if (p == "UserId" || p == "userId") { out = static_cast<double>(userId); return true; }
    if (p == "DisplayName") { out = name; return true; }
    return Instance::getProperty(p, out);
}

bool Player::setProperty(const std::string& p, const Value& v, std::string* err) {
    if (p == "Character") {
        if (auto r = std::get_if<InstanceRef>(&v)) character = *r; else character.reset();
        propertyChanged(p);
        return true;
    }
    return Instance::setProperty(p, v, err);
}

Signal* Player::findSignal(const std::string& n) {
    if (n == "CharacterAdded") return &characterAdded;
    return Instance::findSignal(n);
}

bool Players::getProperty(const std::string& p, Value& out) const {
    if (p == "LocalPlayer" || p == "localPlayer") { out = InstanceRef(localPlayer.lock()); return true; }
    if (p == "NumPlayers" || p == "numPlayers") { out = static_cast<double>(localPlayer.lock() ? 1 : 0); return true; }
    if (p == "MaxPlayers") { out = 1.0; return true; }
    return Instance::getProperty(p, out);
}

Signal* Players::findSignal(const std::string& n) {
    if (n == "PlayerAdded" || n == "ChildAdded") return n == "PlayerAdded" ? &playerAdded : &childAdded;
    if (n == "PlayerRemoving") return &playerRemoving;
    return Instance::findSignal(n);
}

Signal* RunService::findSignal(const std::string& n) {
    if (n == "Stepped") return &stepped;
    if (n == "Heartbeat") return &heartbeat;
    if (n == "RenderStepped") return &renderStepped;
    return Instance::findSignal(n);
}

// ---------------------------------------------------------------- DataModel

DataModel::DataModel() : Instance("DataModel") { name = "Place1"; }

InstanceRef DataModel::findService(const std::string& cls) const {
    for (auto& c : children())
        if (c->className == cls) return c;
    return nullptr;
}

InstanceRef DataModel::getService(const std::string& cls) {
    if (auto s = findService(cls)) return s;
    if (!isServiceClass(cls)) return nullptr;
    auto s = createInstance(cls);
    s->setParent(this);
    if (cls == "Workspace") workspace = s;
    return s;
}

}  // namespace bb
