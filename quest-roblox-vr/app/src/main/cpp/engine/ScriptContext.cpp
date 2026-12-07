#include "ScriptContext.h"

#include <chrono>
#include <ctime>
#include <cstring>
#include <new>
#include <stdexcept>

#include "../third_party/lua51/lauxlib.h"
#include "../third_party/lua51/lua.h"
#include "../third_party/lua51/lualib.h"
#include "BrickColor.h"
#include "Log.h"

namespace bb {
namespace {

ScriptContext* g_ctx = nullptr;

const char* const MT_INSTANCE = "bb.Instance";
const char* const MT_VECTOR3 = "bb.Vector3";
const char* const MT_CFRAME = "bb.CFrame";
const char* const MT_COLOR3 = "bb.Color3";
const char* const MT_BRICKCOLOR = "bb.BrickColor";
const char* const MT_ENUMITEM = "bb.EnumItem";
const char* const MT_SIGNAL = "bb.Signal";
const char* const MT_CONNECTION = "bb.Connection";
const char* const MT_RAY = "bb.Ray";
const char* const CACHE_KEY = "bb.instcache";
const char* const METHODS_KEY = "bb.methods";
const char* const SIGMETHODS_KEY = "bb.sigmethods";

bool isBinaryLuaChunk(const std::string& source) {
    return !source.empty() && static_cast<unsigned char>(source.front()) == 0x1b;
}

struct SignalUD {
    InstanceRef owner;
    Signal* sig;
};
struct RayUD {
    Vec3 origin, dir;
};

template <class T>
T* pushUD(lua_State* L, const char* mt, const T& v) {
    void* p = lua_newuserdata(L, sizeof(T));
    new (p) T(v);
    luaL_getmetatable(L, mt);
    lua_setmetatable(L, -2);
    return static_cast<T*>(p);
}

template <class T>
T* testUD(lua_State* L, int idx, const char* mt) {
    void* p = lua_touserdata(L, idx);
    if (!p || !lua_getmetatable(L, idx)) return nullptr;
    luaL_getmetatable(L, mt);
    bool eq = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    return eq ? static_cast<T*>(p) : nullptr;
}

template <class T>
T* checkUD(lua_State* L, int idx, const char* mt, const char* tname) {
    T* p = testUD<T>(L, idx, mt);
    if (!p) luaL_error(L, "bad argument #%d (%s expected, got %s)", idx, tname, luaL_typename(L, idx));
    return p;
}

template <class T>
int gcUD(lua_State* L) {
    static_cast<T*>(lua_touserdata(L, 1))->~T();
    return 0;
}

void pushInstance(lua_State* L, const InstanceRef& inst) {
    if (!inst) { lua_pushnil(L); return; }
    lua_getfield(L, LUA_REGISTRYINDEX, CACHE_KEY);
    lua_pushlightuserdata(L, inst.get());
    lua_rawget(L, -2);
    if (!lua_isnil(L, -1)) { lua_remove(L, -2); return; }
    lua_pop(L, 1);
    pushUD<InstanceRef>(L, MT_INSTANCE, inst);
    lua_pushlightuserdata(L, inst.get());
    lua_pushvalue(L, -2);
    lua_rawset(L, -4);
    lua_remove(L, -2);
}

InstanceRef toInstance(lua_State* L, int idx) {
    auto* p = testUD<InstanceRef>(L, idx, MT_INSTANCE);
    return p ? *p : nullptr;
}

Instance& checkInstance(lua_State* L, int idx) {
    auto* p = checkUD<InstanceRef>(L, idx, MT_INSTANCE, "Instance");
    return **p;
}

Vec3 checkVec3(lua_State* L, int idx) { return *checkUD<Vec3>(L, idx, MT_VECTOR3, "Vector3"); }
CFrame checkCFrame(lua_State* L, int idx) { return *checkUD<CFrame>(L, idx, MT_CFRAME, "CFrame"); }

void pushValue(lua_State* L, const Value& v) {
    struct V {
        lua_State* L;
        void operator()(std::monostate) const { lua_pushnil(L); }
        void operator()(bool b) const { lua_pushboolean(L, b); }
        void operator()(double d) const { lua_pushnumber(L, d); }
        void operator()(const std::string& s) const { lua_pushlstring(L, s.data(), s.size()); }
        void operator()(const Vec3& x) const { pushUD(L, MT_VECTOR3, x); }
        void operator()(const CFrame& x) const { pushUD(L, MT_CFRAME, x); }
        void operator()(const Color3& x) const { pushUD(L, MT_COLOR3, x); }
        void operator()(const BrickColorValue& x) const { pushUD(L, MT_BRICKCOLOR, x); }
        void operator()(const InstanceRef& x) const { pushInstance(L, x); }
        void operator()(const EnumValue& x) const { pushUD(L, MT_ENUMITEM, x); }
    };
    std::visit(V{L}, v);
}

Value toValue(lua_State* L, int idx) {
    switch (lua_type(L, idx)) {
        case LUA_TNIL: return {};
        case LUA_TBOOLEAN: return lua_toboolean(L, idx) != 0;
        case LUA_TNUMBER: return static_cast<double>(lua_tonumber(L, idx));
        case LUA_TSTRING: { size_t n; const char* s = lua_tolstring(L, idx, &n); return std::string(s, n); }
        case LUA_TUSERDATA:
            if (auto p = testUD<InstanceRef>(L, idx, MT_INSTANCE)) return *p;
            if (auto p = testUD<Vec3>(L, idx, MT_VECTOR3)) return *p;
            if (auto p = testUD<CFrame>(L, idx, MT_CFRAME)) return *p;
            if (auto p = testUD<Color3>(L, idx, MT_COLOR3)) return *p;
            if (auto p = testUD<BrickColorValue>(L, idx, MT_BRICKCOLOR)) return *p;
            if (auto p = testUD<EnumValue>(L, idx, MT_ENUMITEM)) return *p;
            return {};
        default: return {};
    }
}

std::string keyString(lua_State* L, int idx) {
    size_t n;
    const char* s = lua_tolstring(L, idx, &n);
    return s ? std::string(s, n) : std::string();
}

// ------------------------------------------------------------- Instance metatable

int inst_index(lua_State* L) {
    Instance& self = checkInstance(L, 1);
    if (lua_type(L, 2) != LUA_TSTRING) return luaL_error(L, "invalid member access on %s", self.name.c_str());
    std::string key = keyString(L, 2);
    Value v;
    if (self.getProperty(key, v)) { pushValue(L, v); return 1; }
    lua_getfield(L, LUA_REGISTRYINDEX, METHODS_KEY);
    lua_getfield(L, -1, key.c_str());
    if (!lua_isnil(L, -1)) return 1;
    lua_pop(L, 2);
    if (Signal* s = self.findSignal(key)) { pushUD(L, MT_SIGNAL, SignalUD{self.ref(), s}); return 1; }
    if (auto c = self.findFirstChild(key)) { pushInstance(L, c); return 1; }
    return luaL_error(L, "%s is not a valid member of %s", key.c_str(), self.className.c_str());
}

int inst_newindex(lua_State* L) {
    Instance& self = checkInstance(L, 1);
    std::string key = keyString(L, 2);
    Value v = toValue(L, 3);
    std::string err;
    if (!self.setProperty(key, v, &err)) {
        lua_pushstring(L, err.empty() ? (key + " is not a valid member of " + self.className).c_str() : err.c_str());
        return lua_error(L);
    }
    return 0;
}

int inst_tostring(lua_State* L) { lua_pushstring(L, checkInstance(L, 1).name.c_str()); return 1; }

int inst_eq(lua_State* L) {
    lua_pushboolean(L, toInstance(L, 1) == toInstance(L, 2));
    return 1;
}

// Methods
int m_FindFirstChild(lua_State* L) {
    Instance& s = checkInstance(L, 1);
    pushInstance(L, s.findFirstChild(luaL_checkstring(L, 2), lua_toboolean(L, 3) != 0));
    return 1;
}
int m_GetChildren(lua_State* L) {
    Instance& s = checkInstance(L, 1);
    lua_newtable(L);
    int i = 1;
    for (auto& c : s.children()) { pushInstance(L, c); lua_rawseti(L, -2, i++); }
    return 1;
}
int m_GetDescendants(lua_State* L) {
    Instance& s = checkInstance(L, 1);
    std::vector<InstanceRef> d;
    s.collectDescendants(d);
    lua_newtable(L);
    for (size_t i = 0; i < d.size(); i++) { pushInstance(L, d[i]); lua_rawseti(L, -2, static_cast<int>(i + 1)); }
    return 1;
}
int m_Destroy(lua_State* L) { checkInstance(L, 1).destroy(); return 0; }
int m_Remove(lua_State* L) { checkInstance(L, 1).setParent(nullptr); return 0; }
int m_Clone(lua_State* L) { pushInstance(L, checkInstance(L, 1).clone()); return 1; }
int m_IsA(lua_State* L) { lua_pushboolean(L, checkInstance(L, 1).isA(luaL_checkstring(L, 2))); return 1; }
int m_ClearAllChildren(lua_State* L) { checkInstance(L, 1).clearAllChildren(); return 0; }
int m_GetFullName(lua_State* L) { lua_pushstring(L, checkInstance(L, 1).fullName().c_str()); return 1; }
int m_IsDescendantOf(lua_State* L) {
    lua_pushboolean(L, checkInstance(L, 1).isDescendantOf(&checkInstance(L, 2)));
    return 1;
}
int m_IsAncestorOf(lua_State* L) {
    lua_pushboolean(L, checkInstance(L, 2).isDescendantOf(&checkInstance(L, 1)));
    return 1;
}
int m_FindFirstChildOfClass(lua_State* L) {
    pushInstance(L, checkInstance(L, 1).findFirstChildOfClass(luaL_checkstring(L, 2)));
    return 1;
}
int m_GetService(lua_State* L) {
    Instance& s = checkInstance(L, 1);
    auto* dm = dynamic_cast<DataModel*>(&s);
    if (!dm) return luaL_error(L, "GetService is not a valid member of %s", s.className.c_str());
    std::string cls = luaL_checkstring(L, 2);
    auto svc = dm->getService(cls);
    if (!svc) return luaL_error(L, "'%s' is not a valid Service name", cls.c_str());
    pushInstance(L, svc);
    return 1;
}
int m_FindService(lua_State* L) {
    auto* dm = dynamic_cast<DataModel*>(&checkInstance(L, 1));
    pushInstance(L, dm ? dm->findService(luaL_checkstring(L, 2)) : nullptr);
    return 1;
}

void forEachPart(Instance& root, const std::function<void(BasePart&)>& fn) {
    if (auto* p = dynamic_cast<BasePart*>(&root)) fn(*p);
    for (auto& c : root.children()) forEachPart(*c, fn);
}

bool modelBounds(Instance& m, Vec3& lo, Vec3& hi) {
    bool any = false;
    forEachPart(m, [&](BasePart& p) {
        Vec3 e = vabs(p.cframe.r.col(0)) * (p.size.x / 2) + vabs(p.cframe.r.col(1)) * (p.size.y / 2) +
                 vabs(p.cframe.r.col(2)) * (p.size.z / 2);
        lo = any ? vmin(lo, p.cframe.p - e) : p.cframe.p - e;
        hi = any ? vmax(hi, p.cframe.p + e) : p.cframe.p + e;
        any = true;
    });
    return any;
}

BasePart* primaryPart(Instance& m) {
    auto it = m.attrs.find("PrimaryPart");
    if (it != m.attrs.end())
        if (auto r = std::get_if<InstanceRef>(&it->second))
            if (auto* p = dynamic_cast<BasePart*>(r->get())) return p;
    return nullptr;
}

CFrame modelCFrame(Instance& m) {
    if (auto* pp = primaryPart(m)) return pp->cframe;
    Vec3 lo, hi;
    if (modelBounds(m, lo, hi)) return CFrame((lo + hi) * 0.5f);
    return CFrame();
}

void translateModel(Instance& m, const Vec3& delta) {
    forEachPart(m, [&](BasePart& p) { p.setCFrame(CFrame(p.cframe.p + delta, p.cframe.r)); });
}

int m_MoveTo(lua_State* L) {
    Instance& m = checkInstance(L, 1);
    if (auto* h = dynamic_cast<Humanoid*>(&m)) { (void)h; return 0; }
    Vec3 target = checkVec3(L, 2);
    Vec3 lo, hi;
    if (!modelBounds(m, lo, hi)) return 0;
    Vec3 center = (lo + hi) * 0.5f;
    Vec3 delta = target - Vec3(center.x, lo.y, center.z);
    translateModel(m, delta);
    return 0;
}
int m_TranslateBy(lua_State* L) { translateModel(checkInstance(L, 1), checkVec3(L, 2)); return 0; }
int m_GetModelCFrame(lua_State* L) { pushUD(L, MT_CFRAME, modelCFrame(checkInstance(L, 1))); return 1; }
int m_GetModelSize(lua_State* L) {
    Vec3 lo, hi;
    pushUD(L, MT_VECTOR3, modelBounds(checkInstance(L, 1), lo, hi) ? hi - lo : Vec3());
    return 1;
}
int m_SetPrimaryPartCFrame(lua_State* L) {
    Instance& m = checkInstance(L, 1);
    CFrame target = checkCFrame(L, 2);
    BasePart* pp = primaryPart(m);
    if (!pp) return luaL_error(L, "Model:SetPrimaryPartCFrame() failed because no PrimaryPart has been set");
    CFrame delta = target * pp->cframe.inverse();
    forEachPart(m, [&](BasePart& p) { p.setCFrame(delta * p.cframe); });
    return 0;
}
int m_Noop(lua_State*) { return 0; }
int m_GetMass(lua_State* L) {
    auto* p = dynamic_cast<BasePart*>(&checkInstance(L, 1));
    lua_pushnumber(L, p ? p->size.x * p->size.y * p->size.z * 0.7 : 0);
    return 1;
}
int m_TakeDamage(lua_State* L) {
    auto* h = dynamic_cast<Humanoid*>(&checkInstance(L, 1));
    if (h) h->setHealth(h->health - static_cast<float>(luaL_checknumber(L, 2)));
    return 0;
}
int m_GetPlayers(lua_State* L) {
    Instance& s = checkInstance(L, 1);
    lua_newtable(L);
    int i = 1;
    for (auto& c : s.children())
        if (c->className == "Player") { pushInstance(L, c); lua_rawseti(L, -2, i++); }
    return 1;
}
int m_GetPlayerFromCharacter(lua_State* L) {
    Instance& s = checkInstance(L, 1);
    InstanceRef ch = toInstance(L, 2);
    for (auto& c : s.children())
        if (auto* p = dynamic_cast<Player*>(c.get()))
            if (ch && p->character.lock() == ch) { pushInstance(L, c); return 1; }
    lua_pushnil(L);
    return 1;
}
int m_LoadCharacter(lua_State* L) {
    auto* p = dynamic_cast<Player*>(&checkInstance(L, 1));
    if (p) g_ctx->host().loadCharacter(*p);
    return 0;
}
int m_AddItem(lua_State* L) {
    checkInstance(L, 1);
    InstanceRef item = toInstance(L, 2);
    if (item) g_ctx->host().addDebris(item, luaL_optnumber(L, 3, 10));
    return 0;
}

std::vector<Instance*> ignoreList(lua_State* L, int idx) {
    std::vector<Instance*> out;
    if (auto i = toInstance(L, idx)) out.push_back(i.get());
    else if (lua_istable(L, idx)) {
        int n = static_cast<int>(lua_objlen(L, idx));
        for (int k = 1; k <= n; k++) {
            lua_rawgeti(L, idx, k);
            if (auto i2 = toInstance(L, -1)) out.push_back(i2.get());
            lua_pop(L, 1);
        }
    }
    return out;
}

int m_FindPartOnRay(lua_State* L) {
    checkInstance(L, 1);
    auto* ray = checkUD<RayUD>(L, 2, MT_RAY, "Ray");
    auto res = g_ctx->host().raycast(ray->origin, ray->dir, ignoreList(L, 3));
    pushInstance(L, res.part);
    pushUD(L, MT_VECTOR3, res.part ? res.position : ray->origin + ray->dir);
    pushUD(L, MT_VECTOR3, res.normal);
    return 3;
}

// ------------------------------------------------------------- Signals

int sig_connect(lua_State* L) {
    auto* s = checkUD<SignalUD>(L, 1, MT_SIGNAL, "RBXScriptSignal");
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    pushUD(L, MT_CONNECTION, s->sig->connectLua(ref));
    return 1;
}
int sig_index(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, SIGMETHODS_KEY);
    lua_pushvalue(L, 2);
    lua_rawget(L, -2);
    return 1;
}
int sig_tostring(lua_State* L) { lua_pushstring(L, "Signal"); return 1; }
int conn_disconnect(lua_State* L) {
    auto* cc = checkUD<std::shared_ptr<Connection>>(L, 1, MT_CONNECTION, "RBXScriptConnection");
    (*cc)->connected = false;
    return 0;
}
int conn_index(lua_State* L) {
    auto* c = checkUD<std::shared_ptr<Connection>>(L, 1, MT_CONNECTION, "RBXScriptConnection");
    std::string k = keyString(L, 2);
    if (k == "connected" || k == "Connected") { lua_pushboolean(L, (*c)->connected); return 1; }
    if (k == "disconnect" || k == "Disconnect") {
        lua_pushcfunction(L, conn_disconnect);
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

// ------------------------------------------------------------- Vector3

int v3_new(lua_State* L) {
    pushUD(L, MT_VECTOR3, Vec3(static_cast<float>(luaL_optnumber(L, 1, 0)), static_cast<float>(luaL_optnumber(L, 2, 0)),
                               static_cast<float>(luaL_optnumber(L, 3, 0))));
    return 1;
}
int v3_index(lua_State* L) {
    Vec3 v = checkVec3(L, 1);
    std::string k = keyString(L, 2);
    if (k == "X" || k == "x") lua_pushnumber(L, v.x);
    else if (k == "Y" || k == "y") lua_pushnumber(L, v.y);
    else if (k == "Z" || k == "z") lua_pushnumber(L, v.z);
    else if (k == "magnitude" || k == "Magnitude") lua_pushnumber(L, length(v));
    else if (k == "unit" || k == "Unit") pushUD(L, MT_VECTOR3, normalize(v));
    else if (k == "Lerp" || k == "lerp")
        lua_pushcfunction(L, [](lua_State* L2) -> int {
            pushUD(L2, MT_VECTOR3, lerp(checkVec3(L2, 1), checkVec3(L2, 2), static_cast<float>(luaL_checknumber(L2, 3))));
            return 1;
        });
    else if (k == "Dot" || k == "dot")
        lua_pushcfunction(L, [](lua_State* L2) -> int { lua_pushnumber(L2, dot(checkVec3(L2, 1), checkVec3(L2, 2))); return 1; });
    else if (k == "Cross" || k == "cross")
        lua_pushcfunction(L, [](lua_State* L2) -> int { pushUD(L2, MT_VECTOR3, cross(checkVec3(L2, 1), checkVec3(L2, 2))); return 1; });
    else if (k == "isClose")
        lua_pushcfunction(L, [](lua_State* L2) -> int {
            lua_pushboolean(L2, length(checkVec3(L2, 1) - checkVec3(L2, 2)) <= luaL_optnumber(L2, 3, 1e-5));
            return 1;
        });
    else return luaL_error(L, "%s is not a valid member of Vector3", k.c_str());
    return 1;
}
int v3_add(lua_State* L) { pushUD(L, MT_VECTOR3, checkVec3(L, 1) + checkVec3(L, 2)); return 1; }
int v3_sub(lua_State* L) { pushUD(L, MT_VECTOR3, checkVec3(L, 1) - checkVec3(L, 2)); return 1; }
int v3_mul(lua_State* L) {
    if (lua_isnumber(L, 1)) pushUD(L, MT_VECTOR3, checkVec3(L, 2) * static_cast<float>(lua_tonumber(L, 1)));
    else if (lua_isnumber(L, 2)) pushUD(L, MT_VECTOR3, checkVec3(L, 1) * static_cast<float>(lua_tonumber(L, 2)));
    else pushUD(L, MT_VECTOR3, checkVec3(L, 1) * checkVec3(L, 2));
    return 1;
}
int v3_div(lua_State* L) {
    if (lua_isnumber(L, 2)) pushUD(L, MT_VECTOR3, checkVec3(L, 1) / static_cast<float>(lua_tonumber(L, 2)));
    else pushUD(L, MT_VECTOR3, checkVec3(L, 1) / checkVec3(L, 2));
    return 1;
}
int v3_unm(lua_State* L) { pushUD(L, MT_VECTOR3, -checkVec3(L, 1)); return 1; }
int v3_eq(lua_State* L) { lua_pushboolean(L, checkVec3(L, 1) == checkVec3(L, 2)); return 1; }
int v3_tostring(lua_State* L) {
    Vec3 v = checkVec3(L, 1);
    lua_pushfstring(L, "%f, %f, %f", v.x, v.y, v.z);
    return 1;
}

// ------------------------------------------------------------- CFrame

int cf_new(lua_State* L) {
    int n = lua_gettop(L);
    CFrame cf;
    if (n == 0) {
    } else if (n == 1) {
        cf.p = checkVec3(L, 1);
    } else if (n == 2) {
        cf = CFrame::lookAt(checkVec3(L, 1), checkVec3(L, 2));
    } else if (n == 3) {
        cf.p = Vec3(luaL_checknumber(L, 1), luaL_checknumber(L, 2), luaL_checknumber(L, 3));
    } else if (n == 7) {
        cf.p = Vec3(luaL_checknumber(L, 1), luaL_checknumber(L, 2), luaL_checknumber(L, 3));
        Quat q{static_cast<float>(luaL_checknumber(L, 4)), static_cast<float>(luaL_checknumber(L, 5)),
               static_cast<float>(luaL_checknumber(L, 6)), static_cast<float>(luaL_checknumber(L, 7))};
        cf.r = Mat3::fromQuat(q);
    } else if (n >= 12) {
        cf.p = Vec3(luaL_checknumber(L, 1), luaL_checknumber(L, 2), luaL_checknumber(L, 3));
        for (int i = 0; i < 9; i++) cf.r.m[i / 3][i % 3] = static_cast<float>(luaL_checknumber(L, 4 + i));
    } else {
        return luaL_error(L, "Invalid number of arguments to CFrame.new: %d", n);
    }
    pushUD(L, MT_CFRAME, cf);
    return 1;
}
int cf_angles(lua_State* L) {
    pushUD(L, MT_CFRAME, CFrame(Vec3(), Mat3::fromEulerXYZ(luaL_optnumber(L, 1, 0), luaL_optnumber(L, 2, 0), luaL_optnumber(L, 3, 0))));
    return 1;
}
int cf_fromAxisAngle(lua_State* L) {
    Vec3 a = normalize(checkVec3(L, 1));
    float th = static_cast<float>(luaL_checknumber(L, 2));
    float s = std::sin(th / 2);
    pushUD(L, MT_CFRAME, CFrame(Vec3(), Mat3::fromQuat({a.x * s, a.y * s, a.z * s, std::cos(th / 2)})));
    return 1;
}
int cf_mul(lua_State* L) {
    CFrame a = checkCFrame(L, 1);
    if (auto* v = testUD<Vec3>(L, 2, MT_VECTOR3)) pushUD(L, MT_VECTOR3, a * *v);
    else pushUD(L, MT_CFRAME, a * checkCFrame(L, 2));
    return 1;
}
int cf_add(lua_State* L) { CFrame a = checkCFrame(L, 1); a.p += checkVec3(L, 2); pushUD(L, MT_CFRAME, a); return 1; }
int cf_sub(lua_State* L) { CFrame a = checkCFrame(L, 1); a.p -= checkVec3(L, 2); pushUD(L, MT_CFRAME, a); return 1; }
int cf_eq(lua_State* L) {
    CFrame a = checkCFrame(L, 1), b = checkCFrame(L, 2);
    lua_pushboolean(L, a.p == b.p && std::memcmp(&a.r, &b.r, sizeof(Mat3)) == 0);
    return 1;
}
int cf_tostring(lua_State* L) {
    CFrame c = checkCFrame(L, 1);
    char buf[512];
    std::snprintf(buf, sizeof buf, "%g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g", c.p.x, c.p.y, c.p.z, c.r.m[0][0],
                  c.r.m[0][1], c.r.m[0][2], c.r.m[1][0], c.r.m[1][1], c.r.m[1][2], c.r.m[2][0], c.r.m[2][1], c.r.m[2][2]);
    lua_pushstring(L, buf);
    return 1;
}
int cf_index(lua_State* L) {
    CFrame c = checkCFrame(L, 1);
    std::string k = keyString(L, 2);
    if (k == "p" || k == "Position" || k == "position") { pushUD(L, MT_VECTOR3, c.p); return 1; }
    if (k == "X" || k == "x") { lua_pushnumber(L, c.p.x); return 1; }
    if (k == "Y" || k == "y") { lua_pushnumber(L, c.p.y); return 1; }
    if (k == "Z" || k == "z") { lua_pushnumber(L, c.p.z); return 1; }
    if (k == "lookVector" || k == "LookVector") { pushUD(L, MT_VECTOR3, c.look()); return 1; }
    if (k == "rightVector" || k == "RightVector") { pushUD(L, MT_VECTOR3, c.right()); return 1; }
    if (k == "upVector" || k == "UpVector") { pushUD(L, MT_VECTOR3, c.up()); return 1; }
    static const struct { const char* name; lua_CFunction fn; } methods[] = {
        {"inverse", [](lua_State* L2) -> int { pushUD(L2, MT_CFRAME, checkCFrame(L2, 1).inverse()); return 1; }},
        {"toWorldSpace", [](lua_State* L2) -> int { pushUD(L2, MT_CFRAME, checkCFrame(L2, 1) * checkCFrame(L2, 2)); return 1; }},
        {"toObjectSpace", [](lua_State* L2) -> int { pushUD(L2, MT_CFRAME, checkCFrame(L2, 1).inverse() * checkCFrame(L2, 2)); return 1; }},
        {"pointToWorldSpace", [](lua_State* L2) -> int { pushUD(L2, MT_VECTOR3, checkCFrame(L2, 1) * checkVec3(L2, 2)); return 1; }},
        {"pointToObjectSpace", [](lua_State* L2) -> int { pushUD(L2, MT_VECTOR3, checkCFrame(L2, 1).inverse() * checkVec3(L2, 2)); return 1; }},
        {"vectorToWorldSpace", [](lua_State* L2) -> int { pushUD(L2, MT_VECTOR3, checkCFrame(L2, 1).vectorToWorld(checkVec3(L2, 2))); return 1; }},
        {"vectorToObjectSpace", [](lua_State* L2) -> int { pushUD(L2, MT_VECTOR3, checkCFrame(L2, 1).vectorToObject(checkVec3(L2, 2))); return 1; }},
        {"components", [](lua_State* L2) -> int {
             CFrame c2 = checkCFrame(L2, 1);
             lua_pushnumber(L2, c2.p.x); lua_pushnumber(L2, c2.p.y); lua_pushnumber(L2, c2.p.z);
             for (int i = 0; i < 9; i++) lua_pushnumber(L2, c2.r.m[i / 3][i % 3]);
             return 12; }},
        {"toEulerAnglesXYZ", [](lua_State* L2) -> int {
             float x, y, z; checkCFrame(L2, 1).r.toEulerXYZ(x, y, z);
             lua_pushnumber(L2, x); lua_pushnumber(L2, y); lua_pushnumber(L2, z); return 3; }},
        {"lerp", [](lua_State* L2) -> int {
             CFrame a = checkCFrame(L2, 1), b = checkCFrame(L2, 2);
             float t = static_cast<float>(luaL_checknumber(L2, 3));
             CFrame r = t < 0.5f ? a : b;
             r.p = lerp(a.p, b.p, t);
             pushUD(L2, MT_CFRAME, r); return 1; }},
    };
    for (auto& m : methods) {
        if (k == m.name || (k.size() && std::tolower(k[0]) == m.name[0] && k.substr(1) == std::string(m.name).substr(1))) {
            lua_pushcfunction(L, m.fn);
            return 1;
        }
    }
    return luaL_error(L, "%s is not a valid member of CFrame", k.c_str());
}

// ------------------------------------------------------------- Color3 / BrickColor / Enum / Ray

int c3_new(lua_State* L) {
    pushUD(L, MT_COLOR3, Color3(luaL_optnumber(L, 1, 0), luaL_optnumber(L, 2, 0), luaL_optnumber(L, 3, 0)));
    return 1;
}
int c3_fromRGB(lua_State* L) {
    pushUD(L, MT_COLOR3, Color3(luaL_optnumber(L, 1, 0) / 255, luaL_optnumber(L, 2, 0) / 255, luaL_optnumber(L, 3, 0) / 255));
    return 1;
}
int c3_lerp(lua_State* L2) {
    Color3 a = *checkUD<Color3>(L2, 1, MT_COLOR3, "Color3");
    Color3 b = *checkUD<Color3>(L2, 2, MT_COLOR3, "Color3");
    float t = static_cast<float>(luaL_checknumber(L2, 3));
    pushUD(L2, MT_COLOR3, Color3(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t));
    return 1;
}
int c3_index(lua_State* L) {
    Color3 c = *checkUD<Color3>(L, 1, MT_COLOR3, "Color3");
    std::string k = keyString(L, 2);
    if (k == "r" || k == "R") lua_pushnumber(L, c.r);
    else if (k == "g" || k == "G") lua_pushnumber(L, c.g);
    else if (k == "b" || k == "B") lua_pushnumber(L, c.b);
    else if (k == "lerp" || k == "Lerp")
        lua_pushcfunction(L, c3_lerp);
    else return luaL_error(L, "%s is not a valid member of Color3", k.c_str());
    return 1;
}
int c3_tostring(lua_State* L) {
    Color3 c = *checkUD<Color3>(L, 1, MT_COLOR3, "Color3");
    lua_pushfstring(L, "%f, %f, %f", c.r, c.g, c.b);
    return 1;
}
int c3_eq(lua_State* L) {
    lua_pushboolean(L, *checkUD<Color3>(L, 1, MT_COLOR3, "Color3") == *checkUD<Color3>(L, 2, MT_COLOR3, "Color3"));
    return 1;
}

int bc_new(lua_State* L) {
    int num = 194;
    if (lua_type(L, 1) == LUA_TNUMBER && lua_gettop(L) >= 3)
        num = brickColorNearest(Color3(lua_tonumber(L, 1), lua_tonumber(L, 2), lua_tonumber(L, 3))).number;
    else if (lua_type(L, 1) == LUA_TNUMBER) num = brickColorByNumber(static_cast<int>(lua_tonumber(L, 1))).number;
    else if (lua_type(L, 1) == LUA_TSTRING) {
        auto* b = brickColorByName(lua_tostring(L, 1));
        num = b ? b->number : 194;
    } else if (auto* c = testUD<Color3>(L, 1, MT_COLOR3)) num = brickColorNearest(*c).number;
    pushUD(L, MT_BRICKCOLOR, BrickColorValue{num});
    return 1;
}
int bc_random(lua_State* L) { pushUD(L, MT_BRICKCOLOR, BrickColorValue{brickColorRandom().number}); return 1; }
int bc_index(lua_State* L) {
    auto bc = *checkUD<BrickColorValue>(L, 1, MT_BRICKCOLOR, "BrickColor");
    const auto& info = brickColorByNumber(bc.number);
    std::string k = keyString(L, 2);
    if (k == "Number" || k == "number") lua_pushnumber(L, info.number);
    else if (k == "Name" || k == "name") lua_pushstring(L, info.name);
    else if (k == "Color" || k == "color") pushUD(L, MT_COLOR3, brickColorToColor3(info));
    else if (k == "r") lua_pushnumber(L, info.r / 255.0);
    else if (k == "g") lua_pushnumber(L, info.g / 255.0);
    else if (k == "b") lua_pushnumber(L, info.b / 255.0);
    else return luaL_error(L, "%s is not a valid member of BrickColor", k.c_str());
    return 1;
}
int bc_tostring(lua_State* L) {
    lua_pushstring(L, brickColorByNumber(checkUD<BrickColorValue>(L, 1, MT_BRICKCOLOR, "BrickColor")->number).name);
    return 1;
}
int bc_eq(lua_State* L) {
    lua_pushboolean(L, checkUD<BrickColorValue>(L, 1, MT_BRICKCOLOR, "BrickColor")->number ==
                           checkUD<BrickColorValue>(L, 2, MT_BRICKCOLOR, "BrickColor")->number);
    return 1;
}

int enum_index(lua_State* L) {
    auto e = *checkUD<EnumValue>(L, 1, MT_ENUMITEM, "EnumItem");
    std::string k = keyString(L, 2);
    if (k == "Name") lua_pushstring(L, e.type->nameOf(e.value));
    else if (k == "Value") lua_pushnumber(L, e.value);
    else if (k == "EnumType") lua_pushstring(L, e.type->name);
    else return luaL_error(L, "%s is not a valid member of EnumItem", k.c_str());
    return 1;
}
int enum_tostring(lua_State* L) {
    auto e = *checkUD<EnumValue>(L, 1, MT_ENUMITEM, "EnumItem");
    lua_pushfstring(L, "Enum.%s.%s", e.type->name, e.type->nameOf(e.value));
    return 1;
}
int enum_eq(lua_State* L) {
    auto a = *checkUD<EnumValue>(L, 1, MT_ENUMITEM, "EnumItem"), b = *checkUD<EnumValue>(L, 2, MT_ENUMITEM, "EnumItem");
    lua_pushboolean(L, a.type == b.type && a.value == b.value);
    return 1;
}

int ray_new(lua_State* L) { pushUD(L, MT_RAY, RayUD{checkVec3(L, 1), checkVec3(L, 2)}); return 1; }
int ray_index(lua_State* L) {
    auto* r = checkUD<RayUD>(L, 1, MT_RAY, "Ray");
    std::string k = keyString(L, 2);
    if (k == "Origin") pushUD(L, MT_VECTOR3, r->origin);
    else if (k == "Direction") pushUD(L, MT_VECTOR3, r->dir);
    else if (k == "Unit" || k == "unit") pushUD(L, MT_RAY, RayUD{r->origin, normalize(r->dir)});
    else return luaL_error(L, "%s is not a valid member of Ray", k.c_str());
    return 1;
}

// ------------------------------------------------------------- Globals

int g_InstanceNew(lua_State* L) {
    std::string cls = luaL_checkstring(L, 1);
    if (!classIsKnown(cls) || isServiceClass(cls) || cls == "DataModel")
        return luaL_error(L, "Unable to create an Instance of type \"%s\"", cls.c_str());
    auto inst = createInstance(cls);
    if (auto parent = toInstance(L, 2)) inst->setParent(parent.get());
    pushInstance(L, inst);
    return 1;
}
int g_wait(lua_State* L) {
    double t = luaL_optnumber(L, 1, 0.03);
    g_ctx->scheduleWait(L, t < 0.03 ? 0.03 : t);
    return lua_yield(L, 0);
}
int g_spawn(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    g_ctx->scheduleCall(luaL_ref(L, LUA_REGISTRYINDEX), 0);
    return 0;
}
int g_delay(lua_State* L) {
    double t = luaL_checknumber(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    g_ctx->scheduleCall(luaL_ref(L, LUA_REGISTRYINDEX), t);
    return 0;
}
int os_time(lua_State* L) {
    lua_pushnumber(L, static_cast<lua_Number>(std::time(nullptr)));
    return 1;
}
int os_clock(lua_State* L) {
    lua_pushnumber(L, static_cast<lua_Number>(std::clock()) / CLOCKS_PER_SEC);
    return 1;
}
int os_difftime(lua_State* L) {
    lua_pushnumber(L, std::difftime(static_cast<std::time_t>(luaL_checknumber(L, 1)),
                                    static_cast<std::time_t>(luaL_checknumber(L, 2))));
    return 1;
}
int os_date(lua_State* L) {
    const char* format = luaL_optstring(L, 1, "%c");
    std::time_t value = static_cast<std::time_t>(luaL_optnumber(L, 2, std::time(nullptr)));
    std::tm tmValue{};
#if defined(_WIN32)
    localtime_s(&tmValue, &value);
#else
    localtime_r(&value, &tmValue);
#endif
    char buffer[256];
    size_t length = std::strftime(buffer, sizeof(buffer), format, &tmValue);
    if (length == 0) return luaL_error(L, "os.date format is invalid or too long");
    lua_pushlstring(L, buffer, length);
    return 1;
}

int g_tick(lua_State* L) {
    using namespace std::chrono;
    lua_pushnumber(L, duration_cast<microseconds>(system_clock::now().time_since_epoch()).count() / 1e6);
    return 1;
}
int g_time(lua_State* L) { lua_pushnumber(L, g_ctx->host().gameTime()); return 1; }

std::string joinArgs(lua_State* L) {
    std::string s;
    int n = lua_gettop(L);
    lua_getglobal(L, "tostring");
    for (int i = 1; i <= n; i++) {
        lua_pushvalue(L, -1);
        lua_pushvalue(L, i);
        lua_call(L, 1, 1);
        if (i > 1) s += ' ';
        const char* p = lua_tostring(L, -1);
        s += p ? p : "";
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return s;
}
int g_print(lua_State* L) { g_ctx->emit(0, joinArgs(L)); return 0; }
int g_warn(lua_State* L) { g_ctx->emit(1, joinArgs(L)); return 0; }

int g_require(lua_State* L) {
    auto inst = toInstance(L, 1);
    auto* ms = dynamic_cast<ScriptInstance*>(inst.get());
    if (!ms || ms->className != "ModuleScript") return luaL_error(L, "Attempted to call require with invalid argument(s).");
    if (ms->moduleResultRef >= 0) { lua_rawgeti(L, LUA_REGISTRYINDEX, ms->moduleResultRef); return 1; }
    std::string chunk = "=" + ms->fullName();
    if (luaL_loadbuffer(L, ms->source.data(), ms->source.size(), chunk.c_str()) != 0) return lua_error(L);
    lua_newtable(L);
    pushInstance(L, inst);
    lua_setfield(L, -2, "script");
    lua_newtable(L);
    lua_pushvalue(L, LUA_GLOBALSINDEX);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    lua_setfenv(L, -2);
    lua_call(L, 0, 1);
    lua_pushvalue(L, -1);
    ms->moduleResultRef = luaL_ref(L, LUA_REGISTRYINDEX);
    return 1;
}

void newMeta(lua_State* L, const char* name, lua_CFunction index, lua_CFunction tostring, lua_CFunction eq, lua_CFunction gc) {
    luaL_newmetatable(L, name);
    if (index) { lua_pushcfunction(L, index); lua_setfield(L, -2, "__index"); }
    if (tostring) { lua_pushcfunction(L, tostring); lua_setfield(L, -2, "__tostring"); }
    if (eq) { lua_pushcfunction(L, eq); lua_setfield(L, -2, "__eq"); }
    if (gc) { lua_pushcfunction(L, gc); lua_setfield(L, -2, "__gc"); }
    lua_pushstring(L, "The metatable is locked");
    lua_setfield(L, -2, "__metatable");
}

void setfn(lua_State* L, const char* name, lua_CFunction fn) {
    lua_pushcfunction(L, fn);
    lua_setfield(L, -2, name);
}

const char* const kPrelude = R"LUA(
local methods, sigmethods = ...
local function sigwait(sig)
  local fired, res = false, nil
  local conn
  conn = sig:connect(function(...) if not fired then fired = true; res = {...}; conn:disconnect() end end)
  while not fired do wait() end
  return unpack(res)
end
sigmethods.wait = sigwait
sigmethods.Wait = sigwait
local function waitForChild(self, name)
  local c = self:FindFirstChild(name)
  while not c do wait(); c = self:FindFirstChild(name) end
  return c
end
methods.WaitForChild = waitForChild
methods.waitForChild = waitForChild
)LUA";

}  // namespace

// ------------------------------------------------------------- ScriptContext

ScriptContext::ScriptContext(DataModel& dm, ScriptHost& host) : dm_(dm), host_(host) {
    BB_LOGI("crashstage: ScriptContext Lua state allocation begin");
    L_ = luaL_newstate();
    if (!L_) {
        BB_LOGE("crashstage: ScriptContext Lua state allocation failed (out of memory)");
        throw std::runtime_error("Lua state allocation failed");
    }
    g_ctx = this;
    BB_LOGI("crashstage: ScriptContext Lua state allocation complete");
    lua_State* L = L_;
    luaopen_base(L);
    luaopen_table(L);
    luaopen_string(L);
    luaopen_math(L);
    BB_LOGI("crashstage: ScriptContext standard Lua libraries registered");
    // Do not call luaopen_os here: Lua 5.1's full OS library exposes process,
    // filesystem and locale functions and is not safe/portable for Quest. Build
    // the tiny allow-listed subset directly instead.
    lua_settop(L, 0);
    lua_newtable(L);
    setfn(L, "time", os_time);
    setfn(L, "clock", os_clock);
    setfn(L, "date", os_date);
    setfn(L, "difftime", os_difftime);
    lua_setglobal(L, "os");
    BB_LOGI("crashstage: ScriptContext restricted os table registered (native safe wrappers)");
    // Scripts are source-only and cannot introspect/change their environments or
    // load arbitrary chunks. The host uses the C API directly for trusted chunks.
    for (const char* name : {"debug", "dofile", "loadfile", "load", "loadstring", "getfenv", "setfenv"}) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }

    lua_newtable(L);
    lua_newtable(L);
    lua_pushstring(L, "v");
    lua_setfield(L, -2, "__mode");
    lua_setmetatable(L, -2);
    lua_setfield(L, LUA_REGISTRYINDEX, CACHE_KEY);
    BB_LOGI("crashstage: ScriptContext instance cache registered");

    newMeta(L, MT_INSTANCE, inst_index, inst_tostring, inst_eq, gcUD<InstanceRef>);
    lua_pushcfunction(L, inst_newindex); lua_setfield(L, -2, "__newindex");
    lua_pop(L, 1);
    newMeta(L, MT_VECTOR3, v3_index, v3_tostring, v3_eq, nullptr);
    setfn(L, "__add", v3_add); setfn(L, "__sub", v3_sub); setfn(L, "__mul", v3_mul);
    setfn(L, "__div", v3_div); setfn(L, "__unm", v3_unm);
    lua_pop(L, 1);
    newMeta(L, MT_CFRAME, cf_index, cf_tostring, cf_eq, nullptr);
    setfn(L, "__mul", cf_mul); setfn(L, "__add", cf_add); setfn(L, "__sub", cf_sub);
    lua_pop(L, 1);
    newMeta(L, MT_COLOR3, c3_index, c3_tostring, c3_eq, nullptr); lua_pop(L, 1);
    newMeta(L, MT_BRICKCOLOR, bc_index, bc_tostring, bc_eq, nullptr); lua_pop(L, 1);
    newMeta(L, MT_ENUMITEM, enum_index, enum_tostring, enum_eq, nullptr); lua_pop(L, 1);
    newMeta(L, MT_SIGNAL, sig_index, sig_tostring, nullptr, gcUD<SignalUD>); lua_pop(L, 1);
    newMeta(L, MT_CONNECTION, conn_index, nullptr, nullptr, gcUD<std::shared_ptr<Connection>>); lua_pop(L, 1);
    newMeta(L, MT_RAY, ray_index, nullptr, nullptr, nullptr); lua_pop(L, 1);
    BB_LOGI("crashstage: ScriptContext userdata metatables registered");

    // Instance methods (with 2014-era lowercase aliases).
    lua_newtable(L);
    struct { const char* names; lua_CFunction fn; } methods[] = {
        {"FindFirstChild findFirstChild", m_FindFirstChild},
        {"GetChildren getChildren children", m_GetChildren},
        {"GetDescendants", m_GetDescendants},
        {"Destroy destroy", m_Destroy},
        {"Remove remove", m_Remove},
        {"Clone clone", m_Clone},
        {"IsA isA", m_IsA},
        {"ClearAllChildren clearAllChildren", m_ClearAllChildren},
        {"GetFullName", m_GetFullName},
        {"IsDescendantOf isDescendantOf", m_IsDescendantOf},
        {"IsAncestorOf", m_IsAncestorOf},
        {"FindFirstChildOfClass", m_FindFirstChildOfClass},
        {"GetService getService service", m_GetService},
        {"FindService", m_FindService},
        {"MoveTo moveTo", m_MoveTo},
        {"TranslateBy", m_TranslateBy},
        {"GetModelCFrame GetPrimaryPartCFrame", m_GetModelCFrame},
        {"GetModelSize GetExtentsSize", m_GetModelSize},
        {"SetPrimaryPartCFrame", m_SetPrimaryPartCFrame},
        {"BreakJoints breakJoints MakeJoints makeJoints", m_Noop},
        {"GetMass getMass", m_GetMass},
        {"TakeDamage takeDamage", m_TakeDamage},
        {"GetPlayers getPlayers players", m_GetPlayers},
        {"GetPlayerFromCharacter getPlayerFromCharacter playerFromCharacter", m_GetPlayerFromCharacter},
        {"LoadCharacter", m_LoadCharacter},
        {"AddItem addItem", m_AddItem},
        {"FindPartOnRay findPartOnRay FindPartOnRayWithIgnoreList", m_FindPartOnRay},
    };
    for (auto& m : methods) {
        std::string names = m.names;
        size_t pos = 0;
        while (pos < names.size()) {
            size_t sp = names.find(' ', pos);
            if (sp == std::string::npos) sp = names.size();
            lua_pushcfunction(L, m.fn);
            lua_setfield(L, -2, names.substr(pos, sp - pos).c_str());
            pos = sp + 1;
        }
    }
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, METHODS_KEY);
    lua_newtable(L);
    setfn(L, "connect", sig_connect);
    setfn(L, "Connect", sig_connect);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, SIGMETHODS_KEY);
    BB_LOGI("crashstage: ScriptContext Instance methods and signal methods registered");

    // Globals
    lua_pushcfunction(L, g_wait); lua_setglobal(L, "wait");
    lua_pushcfunction(L, g_wait); lua_setglobal(L, "Wait");
    lua_pushcfunction(L, g_spawn); lua_setglobal(L, "spawn");
    lua_pushcfunction(L, g_spawn); lua_setglobal(L, "Spawn");
    lua_pushcfunction(L, g_delay); lua_setglobal(L, "delay");
    lua_pushcfunction(L, g_delay); lua_setglobal(L, "Delay");
    lua_pushcfunction(L, g_tick); lua_setglobal(L, "tick");
    lua_pushcfunction(L, g_time); lua_setglobal(L, "time");
    lua_pushcfunction(L, g_time); lua_setglobal(L, "elapsedTime");
    lua_pushcfunction(L, g_print); lua_setglobal(L, "print");
    lua_pushcfunction(L, g_warn); lua_setglobal(L, "warn");
    lua_pushcfunction(L, g_require); lua_setglobal(L, "require");
    lua_newtable(L); lua_setglobal(L, "shared");
    lua_newtable(L); setfn(L, "new", g_InstanceNew); lua_setglobal(L, "Instance");
    lua_newtable(L); setfn(L, "new", v3_new); lua_setglobal(L, "Vector3");
    lua_newtable(L); setfn(L, "new", cf_new); setfn(L, "Angles", cf_angles); setfn(L, "fromEulerAnglesXYZ", cf_angles);
    setfn(L, "fromAxisAngle", cf_fromAxisAngle); lua_setglobal(L, "CFrame");
    lua_newtable(L); setfn(L, "new", c3_new); setfn(L, "fromRGB", c3_fromRGB); lua_setglobal(L, "Color3");
    lua_newtable(L); setfn(L, "new", bc_new); setfn(L, "Random", bc_random); setfn(L, "random", bc_random);
    lua_setglobal(L, "BrickColor");
    lua_newtable(L); setfn(L, "new", ray_new); lua_setglobal(L, "Ray");
    lua_newtable(L);
    for (const EnumType* et : allEnumTypes()) {
        lua_newtable(L);
        for (auto& item : et->items) {
            pushUD(L, MT_ENUMITEM, EnumValue{et, item.value});
            lua_setfield(L, -2, item.name);
        }
        lua_setfield(L, -2, et->name);
    }
    lua_setglobal(L, "Enum");
    pushInstance(L, dm_.ref()); lua_setglobal(L, "game");
    pushInstance(L, dm_.ref()); lua_setglobal(L, "Game");
    auto ws = dm_.getService("Workspace");
    pushInstance(L, ws); lua_setglobal(L, "workspace");
    pushInstance(L, ws); lua_setglobal(L, "Workspace");
    BB_LOGI("crashstage: ScriptContext Roblox globals registered");

    if (luaL_loadbuffer(L, kPrelude, std::strlen(kPrelude), "=prelude") != 0) {
        BB_LOGE("prelude: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
    } else {
        lua_pushvalue(L, -3);
        lua_pushvalue(L, -3);
        if (lua_pcall(L, 2, 0, 0) != 0) { BB_LOGE("prelude: %s", lua_tostring(L, -1)); lua_pop(L, 1); }
    }
    lua_settop(L, 0);
    BB_LOGI("crashstage: ScriptContext prelude complete");

    Signal::luaDispatcher = [this](Connection& c, const Args& args) { dispatch(c.luaRef, args); };
    Signal::luaReleaser = [this](Connection& c) {
        luaL_unref(L_, LUA_REGISTRYINDEX, c.luaRef);
        c.luaRef = -2;
    };
    BB_LOGI("crashstage: ScriptContext signal callbacks registered");
}

ScriptContext::~ScriptContext() {
    Signal::luaDispatcher = nullptr;
    Signal::luaReleaser = nullptr;
    lua_close(L_);
    if (g_ctx == this) g_ctx = nullptr;
}

void ScriptContext::emit(int level, const std::string& line) {
    logMessage(level == 0 ? LogLevel::Info : level == 1 ? LogLevel::Warn : LogLevel::Error, line);
    output.push_back(line);
    if (output.size() > 200) output.erase(output.begin());
}

bool ScriptContext::shouldRun(const ScriptInstance& s) const {
    if (s.started || s.disabled || s.className == "ModuleScript") return false;
    auto ws = dm_.findService("Workspace");
    auto sss = dm_.findService("ServerScriptService");
    return (ws && s.isDescendantOf(ws.get())) || (sss && s.isDescendantOf(sss.get()));
}

void ScriptContext::startScriptsIn(Instance& root) {
    BB_LOGI("crashstage: Lua script scan begin root=%s", root.fullName().c_str());
    std::vector<InstanceRef> all{root.ref()};
    root.collectDescendants(all);
    size_t eligible = 0;
    for (auto& i : all)
        if (auto* s = dynamic_cast<ScriptInstance*>(i.get()))
            if (shouldRun(*s)) { ++eligible; startScript(*s); }
    BB_LOGI("crashstage: Lua script scan complete descendants=%zu eligible=%zu", all.size(), eligible);
}

void ScriptContext::startScript(ScriptInstance& script) {
    BB_LOGI("crashstage: Lua script begin name=%s bytes=%zu", script.fullName().c_str(), script.source.size());
    script.started = true;
    if (isBinaryLuaChunk(script.source)) {
        emit(2, "binary Lua bytecode is disabled for place scripts: " + script.fullName());
        return;
    }
    lua_State* L = L_;
    lua_State* co = lua_newthread(L);
    int threadRef = luaL_ref(L, LUA_REGISTRYINDEX);
    std::string chunk = "=" + script.fullName();
    if (luaL_loadbuffer(co, script.source.data(), script.source.size(), chunk.c_str()) != 0) {
        BB_LOGE("crashstage: Lua compile failed script=%s error=%s", script.fullName().c_str(), lua_tostring(co, -1) ? lua_tostring(co, -1) : "unknown");
        emit(2, lua_tostring(co, -1));
        luaL_unref(L, LUA_REGISTRYINDEX, threadRef);
        return;
    }
    lua_newtable(co);
    pushInstance(co, script.ref());
    lua_setfield(co, -2, "script");
    lua_newtable(co);
    lua_pushvalue(co, LUA_GLOBALSINDEX);
    lua_setfield(co, -2, "__index");
    lua_setmetatable(co, -2);
    lua_setfenv(co, -2);
    BB_LOGI("crashstage: Lua script execute begin name=%s", script.fullName().c_str());
    resume(co, 0, threadRef);
    BB_LOGI("crashstage: Lua script initial resume returned name=%s", script.fullName().c_str());
}

void ScriptContext::resume(lua_State* co, int nargs, int threadRef) {
    int status = lua_resume(co, nargs);
    if (status != 0 && status != LUA_YIELD) {
        std::string msg = lua_tostring(co, -1) ? lua_tostring(co, -1) : "error";
        BB_LOGE("crashstage: Lua coroutine failed status=%d error=%s", status, msg.c_str());
        // The debug library is deliberately unavailable to untrusted place code.
        emit(2, msg);
    }
    luaL_unref(L_, LUA_REGISTRYINDEX, threadRef);
}

void ScriptContext::scheduleWait(lua_State* co, double seconds) {
    lua_pushthread(co);
    lua_xmove(co, L_, 1);
    int ref = luaL_ref(L_, LUA_REGISTRYINDEX);
    double now = host_.gameTime();
    waiting_.push_back({ref, co, now + seconds, now, -2});
}

void ScriptContext::scheduleCall(int fnRef, double seconds) {
    double now = host_.gameTime();
    waiting_.push_back({-2, nullptr, now + seconds, now, fnRef});
}

void ScriptContext::dispatch(int fnRef, const Args& args) {
    lua_State* co = lua_newthread(L_);
    int threadRef = luaL_ref(L_, LUA_REGISTRYINDEX);
    lua_rawgeti(co, LUA_REGISTRYINDEX, fnRef);
    for (auto& a : args) pushValue(co, a);
    resume(co, static_cast<int>(args.size()), threadRef);
}

void ScriptContext::step() {
    double now = host_.gameTime();
    std::vector<Waiting> ready;
    for (size_t i = 0; i < waiting_.size();) {
        if (waiting_[i].resumeAt <= now) {
            ready.push_back(waiting_[i]);
            waiting_[i] = waiting_.back();
            waiting_.pop_back();
        } else {
            i++;
        }
    }
    for (auto& w : ready) {
        if (w.fnRef >= 0) {
            lua_State* co = lua_newthread(L_);
            int threadRef = luaL_ref(L_, LUA_REGISTRYINDEX);
            lua_rawgeti(co, LUA_REGISTRYINDEX, w.fnRef);
            luaL_unref(L_, LUA_REGISTRYINDEX, w.fnRef);
            lua_pushnumber(co, now - w.startedAt);
            lua_pushnumber(co, now);
            resume(co, 2, threadRef);
        } else {
            lua_pushnumber(w.thread, now - w.startedAt);
            lua_pushnumber(w.thread, now);
            resume(w.thread, 2, w.threadRef);
        }
    }
}

bool ScriptContext::runString(const std::string& code, const std::string& chunkName) {
    BB_LOGI("crashstage: Lua runString begin chunk=%s bytes=%zu", chunkName.c_str(), code.size());
    if (isBinaryLuaChunk(code)) {
        emit(2, "binary Lua bytecode is disabled");
        return false;
    }
    lua_State* co = lua_newthread(L_);
    int threadRef = luaL_ref(L_, LUA_REGISTRYINDEX);
    if (luaL_loadbuffer(co, code.data(), code.size(), ("=" + chunkName).c_str()) != 0) {
        BB_LOGE("crashstage: Lua runString compile failed chunk=%s error=%s", chunkName.c_str(), lua_tostring(co, -1) ? lua_tostring(co, -1) : "unknown");
        emit(2, lua_tostring(co, -1));
        luaL_unref(L_, LUA_REGISTRYINDEX, threadRef);
        return false;
    }
    resume(co, 0, threadRef);
    BB_LOGI("crashstage: Lua runString returned chunk=%s", chunkName.c_str());
    return true;}

}  // namespace bb
