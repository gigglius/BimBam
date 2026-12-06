#pragma once
#include <string>
#include <vector>

#include "Instance.h"

struct lua_State;

namespace bb {

struct RaycastResult {
    InstanceRef part;
    Vec3 position;
    Vec3 normal;
};

class ScriptHost {
public:
    virtual ~ScriptHost() = default;
    virtual double gameTime() const = 0;
    virtual RaycastResult raycast(const Vec3& origin, const Vec3& dir, const std::vector<Instance*>& ignore) = 0;
    virtual void loadCharacter(Player& player) = 0;
    virtual void addDebris(const InstanceRef& inst, double lifetime) = 0;
};

class ScriptContext {
public:
    ScriptContext(DataModel& dm, ScriptHost& host);
    ~ScriptContext();
    ScriptContext(const ScriptContext&) = delete;
    ScriptContext& operator=(const ScriptContext&) = delete;

    void startScript(ScriptInstance& script);
    // Runs every script under `root` that should run and has not started yet.
    void startScriptsIn(Instance& root);
    // Resumes threads whose wait() has elapsed.
    void step();
    bool runString(const std::string& code, const std::string& chunkName);

    lua_State* state() const { return L_; }
    DataModel& dataModel() { return dm_; }
    ScriptHost& host() { return host_; }
    std::vector<std::string> output;  // recent print/warn/error lines

    // Internal (used by the Lua C functions).
    struct Waiting {
        int threadRef;
        lua_State* thread;
        double resumeAt;
        double startedAt;
        int fnRef;  // for spawn/delay: function to call in a fresh thread, else -2
    };
    void scheduleWait(lua_State* co, double seconds);
    void scheduleCall(int fnRef, double seconds);
    void resume(lua_State* co, int nargs, int threadRef);
    void dispatch(int fnRef, const Args& args);
    void emit(int level, const std::string& line);

private:
    lua_State* L_ = nullptr;
    DataModel& dm_;
    ScriptHost& host_;
    std::vector<Waiting> waiting_;
    bool shouldRun(const ScriptInstance& s) const;
};

}  // namespace bb
