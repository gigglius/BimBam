#include <cstdio>
#include <string>

#include "../engine/Engine.h"
#include "../engine/Log.h"

using namespace bb;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static bool hasLine(Engine& e, const std::string& s) {
    for (auto& l : e.scripts().output)
        if (l.find(s) != std::string::npos) return true;
    return false;
}

int main() {
    Engine e;
    const char* xml = R"(<roblox version="4">
<Item class="Workspace" referent="RBX0"><Properties><string name="Name">Workspace</string></Properties>
 <Item class="Part" referent="RBX1"><Properties>
  <string name="Name">KillBrick</string><bool name="Anchored">true</bool>
  <int name="BrickColor">21</int>
  <CoordinateFrame name="CFrame"><X>20</X><Y>0.6</Y><Z>0</Z><R00>1</R00><R01>0</R01><R02>0</R02><R10>0</R10><R11>1</R11><R12>0</R12><R20>0</R20><R21>0</R21><R22>1</R22></CoordinateFrame>
  <Vector3 name="size"><X>4</X><Y>1.2</Y><Z>4</Z></Vector3>
 </Properties>
  <Item class="Script" referent="RBX2"><Properties><string name="Name">Kill</string>
   <ProtectedString name="Source">script.Parent.Touched:connect(function(hit)
  local h = hit.Parent:FindFirstChild("Humanoid")
  if h then print("killed " .. hit.Parent.Name); game.Players.LocalPlayer:LoadCharacter() end
end)</ProtectedString></Properties></Item>
 </Item>
</Item>
<Item class="Lighting" referent="RBX3"><Properties><Color3 name="Ambient">4286545791</Color3><string name="TimeOfDay">14:00:00</string></Properties></Item>
</roblox>)";
    std::string err;
    e.loadDefaultPlace();
    CHECK(e.loadPlaceXml(xml, err, false));
    e.start();
    e.scripts().runString(R"(
local doomed = Instance.new("Part", workspace)
doomed.Name = "Fallen"; doomed.Position = Vector3.new(0, -600, 0)
local p = Instance.new("Part", workspace)
p.Name = "Falling"; p.Position = Vector3.new(-10, 30, 0); p.BrickColor = BrickColor.new("Bright red")
print("brick", p.BrickColor.Name, tostring(p.Position.Y))
local cf = CFrame.new(1,2,3) * CFrame.Angles(0, math.pi/2, 0)
print("cf", math.floor(cf.lookVector.X + 0.5))
spawn(function() wait(0.5) print("waited") end)
game:GetService("RunService").Stepped:connect(function() end)
print("players", #game.Players:GetPlayers(), game.Players.LocalPlayer.Name)
print("sandbox", tostring(debug), tostring(loadstring))
)", "test");
    InputState in;
    for (int i = 0; i < 60; i++) e.update(1 / 60.0, in);
    auto falling = std::dynamic_pointer_cast<BasePart>(e.dm().getService("Workspace")->findFirstChild("Falling"));
    CHECK(falling && falling->cframe.p.y < 2.0f && falling->cframe.p.y > 0.0f);
    CHECK(hasLine(e, "brick Bright red 30"));
    CHECK(hasLine(e, "cf -1"));
    CHECK(hasLine(e, "waited"));
    CHECK(hasLine(e, "players 1 Player1"));
    CHECK(hasLine(e, "sandbox nil nil"));
    CHECK(!e.dm().getService("Workspace")->findFirstChild("Fallen"));
    CHECK(!e.scripts().runString(std::string("\x1bLua", 4), "untrusted-bytecode"));
    auto ch = e.dm().getService("Workspace")->findFirstChild("Player1");
    CHECK(ch);
    auto torso = ch ? std::dynamic_pointer_cast<BasePart>(ch->findFirstChild("Torso")) : nullptr;
    CHECK(torso && std::fabs(torso->cframe.p.y - 4.2f) < 0.4f);
    if (torso) std::printf("torso y %.2f\n", torso->cframe.p.y);
    in.move = {1, 0};  // strafe right toward kill brick at x=20
    for (int i = 0; i < 120; i++) e.update(1 / 60.0, in);
    CHECK(hasLine(e, "killed Player1"));
    in.move = {0, 0};
    for (int i = 0; i < 400; i++) e.update(1 / 60.0, in);
    auto ch2 = e.dm().getService("Workspace")->findFirstChild("Player1");
    CHECK(ch2 && ch2 != ch);
    for (auto& l : e.scripts().output) std::printf("  > %s\n", l.c_str());
    std::printf(failures ? "%d FAILURES\n" : "ALL PASS\n", failures);
    return failures ? 1 : 0;
}
