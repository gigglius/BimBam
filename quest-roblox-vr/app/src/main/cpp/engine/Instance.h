#pragma once
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "Math.h"

namespace bb {

class Instance;
using InstanceRef = std::shared_ptr<Instance>;

struct EnumItemDef { const char* name; int value; };
struct EnumType {
    const char* name;
    std::vector<EnumItemDef> items;
    const char* nameOf(int v) const;
    bool valueOf(const std::string& n, int& out) const;
};
const EnumType* findEnumType(const std::string& name);
const std::vector<const EnumType*>& allEnumTypes();
extern const EnumType kPartTypeEnum, kSurfaceTypeEnum, kMaterialEnum, kFormFactorEnum, kNormalIdEnum;

struct EnumValue { const EnumType* type = nullptr; int value = 0; };
struct BrickColorValue { int number = 194; };

using Value = std::variant<std::monostate, bool, double, std::string, Vec3, CFrame, Color3,
                           BrickColorValue, InstanceRef, EnumValue>;
using Args = std::vector<Value>;

struct Connection {
    int luaRef = -2;  // LUA_NOREF
    std::function<void(const Args&)> fn;
    bool connected = true;
};

class Signal {
public:
    Signal() = default;
    Signal(const Signal&) {}
    Signal& operator=(const Signal&) { return *this; }
    ~Signal();
    std::shared_ptr<Connection> connect(std::function<void(const Args&)> fn);
    std::shared_ptr<Connection> connectLua(int ref);
    void fire(const Args& args);
    void disconnectAll();
    bool empty() const { return conns_.empty(); }

    // Set by the scripting layer: runs a Lua connection in a new thread / releases its ref.
    static std::function<void(Connection&, const Args&)> luaDispatcher;
    static std::function<void(Connection&)> luaReleaser;

private:
    std::vector<std::shared_ptr<Connection>> conns_;
};

class DataModel;

bool classIsA(const std::string& className, const std::string& base);
bool classIsKnown(const std::string& className);

class Instance : public std::enable_shared_from_this<Instance> {
public:
    explicit Instance(std::string className);
    Instance(const Instance& o);
    virtual ~Instance();

    std::string className;
    std::string name;
    bool archivable = true;
    bool destroyed = false;
    std::unordered_map<std::string, Value> attrs;  // generic / unknown properties

    Signal changed, childAdded, childRemoved, ancestryChanged, descendantAdded;

    bool isA(const std::string& base) const { return classIsA(className, base); }
    Instance* parent() const { return parent_; }
    const std::vector<InstanceRef>& children() const { return children_; }
    bool setParent(Instance* newParent, std::string* err = nullptr);
    InstanceRef findFirstChild(const std::string& n, bool recursive = false) const;
    InstanceRef findFirstChildOfClass(const std::string& cls) const;
    bool isDescendantOf(const Instance* ancestor) const;
    std::string fullName() const;
    DataModel* dataModel() const;
    void destroy();
    void clearAllChildren();
    InstanceRef clone() const;
    void collectDescendants(std::vector<InstanceRef>& out) const;
    InstanceRef ref() { return shared_from_this(); }

    virtual bool getProperty(const std::string& prop, Value& out) const;
    virtual bool setProperty(const std::string& prop, const Value& v, std::string* err = nullptr);
    virtual Signal* findSignal(const std::string& n);
    void propertyChanged(const std::string& prop);

protected:
    virtual InstanceRef cloneSelf() const { return std::make_shared<Instance>(*this); }

private:
    Instance* parent_ = nullptr;
    std::vector<InstanceRef> children_;
};

enum class PartShape { Ball = 0, Block = 1, Cylinder = 2, Wedge = 100, CornerWedge = 101 };
enum SurfaceType { kSmooth = 0, kGlue = 1, kWeld = 2, kStuds = 3, kInlet = 4, kUniversal = 5 };
// Roblox NormalId order: Right, Top, Back, Left, Bottom, Front.
static const char* const kSurfaceProps[6] = {"RightSurface", "TopSurface", "BackSurface",
                                             "LeftSurface", "BottomSurface", "FrontSurface"};

class BasePart : public Instance {
public:
    explicit BasePart(std::string cls);
    CFrame cframe;
    Vec3 size{4, 1.2f, 2};
    Color3 color;
    int brickColor = 194;
    float transparency = 0, reflectance = 0, elasticity = 0.5f, friction = 0.3f;
    bool anchored = false, canCollide = true, locked = false;
    int shape = 1;
    int surfaces[6] = {kSmooth, kStuds, kSmooth, kSmooth, kInlet, kSmooth};
    int material = 256;
    Vec3 velocity, rotVelocity;
    // Runtime state
    bool sleeping = false;
    bool characterLimb = false;
    bool hiddenLocally = false;
    Signal touched, touchEnded;

    PartShape renderShape() const;
    void setBrickColor(int number);
    bool getProperty(const std::string& prop, Value& out) const override;
    bool setProperty(const std::string& prop, const Value& v, std::string* err = nullptr) override;
    Signal* findSignal(const std::string& n) override;
    void setCFrame(const CFrame& cf) { cframe = cf; sleeping = false; }

protected:
    InstanceRef cloneSelf() const override { return std::make_shared<BasePart>(*this); }
};

class Humanoid : public Instance {
public:
    Humanoid() : Instance("Humanoid") { name = "Humanoid"; }
    float health = 100, maxHealth = 100, walkSpeed = 16, jumpPower = 50;
    bool jump = false, sit = false, dead = false;
    Signal died, healthChanged, jumping, running;
    bool getProperty(const std::string& prop, Value& out) const override;
    bool setProperty(const std::string& prop, const Value& v, std::string* err = nullptr) override;
    Signal* findSignal(const std::string& n) override;
    void setHealth(float h);

protected:
    InstanceRef cloneSelf() const override { return std::make_shared<Humanoid>(*this); }
};

class ScriptInstance : public Instance {
public:
    explicit ScriptInstance(std::string cls) : Instance(std::move(cls)) { name = className; }
    std::string source;
    bool disabled = false;
    bool started = false;
    int moduleResultRef = -2;
    bool getProperty(const std::string& prop, Value& out) const override;
    bool setProperty(const std::string& prop, const Value& v, std::string* err = nullptr) override;

protected:
    InstanceRef cloneSelf() const override {
        auto c = std::make_shared<ScriptInstance>(*this);
        c->started = false;
        c->moduleResultRef = -2;
        return c;
    }
};

class Player : public Instance {
public:
    Player() : Instance("Player") { name = "Player"; }
    std::weak_ptr<Instance> character;
    int userId = 1;
    Signal characterAdded;
    bool getProperty(const std::string& prop, Value& out) const override;
    bool setProperty(const std::string& prop, const Value& v, std::string* err = nullptr) override;
    Signal* findSignal(const std::string& n) override;
};

class Players : public Instance {
public:
    Players() : Instance("Players") { name = "Players"; }
    std::weak_ptr<Player> localPlayer;
    Signal playerAdded, playerRemoving;
    bool getProperty(const std::string& prop, Value& out) const override;
    Signal* findSignal(const std::string& n) override;
};

class RunService : public Instance {
public:
    RunService() : Instance("RunService") { name = "Run Service"; }
    Signal stepped, heartbeat, renderStepped;
    Signal* findSignal(const std::string& n) override;
};

class DataModel : public Instance {
public:
    DataModel();
    InstanceRef workspace;
    std::function<void(Instance*)> onReparented;
    InstanceRef getService(const std::string& cls);  // creates known services on demand
    InstanceRef findService(const std::string& cls) const;
};

InstanceRef createInstance(const std::string& className);
bool isServiceClass(const std::string& className);

}  // namespace bb
