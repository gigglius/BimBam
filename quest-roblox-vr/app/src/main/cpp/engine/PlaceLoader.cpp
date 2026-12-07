#include "PlaceLoader.h"

#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "../third_party/pugixml/pugixml.hpp"
#include "BrickColor.h"
#include "Log.h"

namespace bb {
namespace {

float childFloat(const pugi::xml_node& n, const char* name, float def = 0) {
    auto c = n.child(name);
    return c ? c.text().as_float(def) : def;
}

std::string lower(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

struct PendingRef {
    InstanceRef target;
    std::string prop;
    std::string referent;
};

struct Loader {
    std::unordered_map<std::string, InstanceRef> byRef;
    std::vector<PendingRef> refs;

    void applyProperty(Instance& inst, const pugi::xml_node& p) {
        std::string type = p.name();
        std::string pname = p.attribute("name").as_string();
        std::string lname = lower(pname);
        auto* part = dynamic_cast<BasePart*>(&inst);

        if (type == "CoordinateFrame" || type == "CFrame") {
            CFrame cf;
            cf.p = {childFloat(p, "X"), childFloat(p, "Y"), childFloat(p, "Z")};
            const char* rn[9] = {"R00", "R01", "R02", "R10", "R11", "R12", "R20", "R21", "R22"};
            for (int i = 0; i < 9; i++) cf.r.m[i / 3][i % 3] = childFloat(p, rn[i], (i % 4 == 0) ? 1.0f : 0.0f);
            if (part && (lname == "cframe")) part->cframe = cf;
            else inst.setProperty(pname, cf);
            return;
        }
        if (type == "Vector3") {
            Vec3 v{childFloat(p, "X"), childFloat(p, "Y"), childFloat(p, "Z")};
            if (part && lname == "size") part->size = vmax(v, Vec3(0.2f, 0.2f, 0.2f));
            else if (part && lname == "velocity") part->velocity = v;
            else inst.setProperty(pname, v);
            return;
        }
        if (type == "Color3") {
            Color3 c;
            if (p.child("R")) c = {childFloat(p, "R"), childFloat(p, "G"), childFloat(p, "B")};
            else {
                unsigned v = static_cast<unsigned>(std::strtoul(p.text().as_string("0"), nullptr, 10));
                c = Color3::rgb((v >> 16) & 255, (v >> 8) & 255, v & 255);
            }
            if (part && (lname == "color" || lname == "color3")) part->color = c;
            else setGeneric(inst, pname, c);
            return;
        }
        if (type == "Color3uint8") {
            unsigned v = static_cast<unsigned>(std::strtoul(p.text().as_string("0"), nullptr, 10));
            Color3 c = Color3::rgb((v >> 16) & 255, (v >> 8) & 255, v & 255);
            if (part) {
                part->color = c;
                part->brickColor = brickColorNearest(c).number;
            } else {
                setGeneric(inst, pname == "Color3uint8" ? "Color" : pname, c);
            }
            return;
        }
        if (type == "string" || type == "ProtectedString" || type == "Content" || type == "BinaryString") {
            std::string s = type == "Content" ? p.child_value("url") : p.text().as_string();
            if (lname == "name") inst.name = s;
            else if (lname == "source") inst.setProperty("Source", s);
            else setGeneric(inst, pname, s);
            return;
        }
        if (type == "bool") {
            bool b = p.text().as_bool();
            if (!inst.setProperty(pname, b)) setGeneric(inst, pname, b);
            return;
        }
        if (type == "int" || type == "float" || type == "double" || type == "int64") {
            double d = p.text().as_double();
            if (part && lname == "brickcolor") { part->setBrickColor(static_cast<int>(d)); return; }
            if (!inst.setProperty(pname, d)) setGeneric(inst, pname, d);
            return;
        }
        if (type == "BrickColor") {
            int n = p.text().as_int(194);
            if (part) part->setBrickColor(n);
            else setGeneric(inst, pname, BrickColorValue{n});
            return;
        }
        if (type == "token") {
            int v = p.text().as_int();
            if (part) {
                if (lname == "shape") { part->shape = v; return; }
                if (lname == "material") { part->material = v; return; }
                for (int i = 0; i < 6; i++)
                    if (lower(kSurfaceProps[i]) == lname) { part->surfaces[i] = v; return; }
                if (lname == "formfactor" || lname == "formfactorraw") return;
            }
            setGeneric(inst, pname, static_cast<double>(v));
            return;
        }
        if (type == "Ref") {
            std::string r = p.text().as_string();
            if (!r.empty() && r != "null") refs.push_back({inst.ref(), pname, r});
            return;
        }
        // Unsupported property types (UDim2, PhysicalProperties, SharedString, ...) are ignored.
    }

    static void setGeneric(Instance& inst, const std::string& pname, const Value& v) {
        if (!inst.setProperty(pname, v)) inst.attrs[pname] = v;
    }

    InstanceRef loadItem(const pugi::xml_node& item, DataModel& dm, Instance* parent, bool topLevel) {
        std::string cls = item.attribute("class").as_string();
        InstanceRef inst;
        if (topLevel && isServiceClass(cls)) {
            inst = dm.getService(cls);
        } else {
            inst = createInstance(cls);
        }
        if (!inst) return nullptr;
        if (auto r = item.attribute("referent")) byRef[r.as_string()] = inst;
        if (auto props = item.child("Properties"))
            for (auto p : props.children()) applyProperty(*inst, p);
        if (!inst->parent()) {
            Instance* target = parent;
            if (topLevel && !isServiceClass(cls)) target = dm.getService("Workspace").get();
            if (target) inst->setParent(target);
        }
        for (auto c : item.children("Item")) loadItem(c, dm, inst.get(), false);
        return inst;
    }
};

}  // namespace

bool loadPlaceXml(DataModel& dm, const std::string& xml, std::string& error, bool disableScripts) {
    BB_LOGI("crashstage: PlaceLoader XML parse begin bytes=%zu", xml.size());
    pugi::xml_document doc;
    auto res = doc.load_buffer(xml.data(), xml.size());
    if (!res) {
        error = std::string("XML parse error: ") + res.description();
        BB_LOGE("crashstage: PlaceLoader XML parse failed: %s", error.c_str());
        return false;
    }
    auto root = doc.child("roblox");
    if (!root) {
        error = "Not a Roblox XML file (binary .rbxl is not supported yet; re-save as .rbxlx)";
        BB_LOGE("crashstage: PlaceLoader root missing");
        return false;
    }
    Loader loader;
    size_t topLevelCount = 0;
    for (auto item : root.children("Item")) {
        ++topLevelCount;
        BB_LOGI("crashstage: PlaceLoader top-level item=%zu class=%s", topLevelCount, item.attribute("class").as_string("unknown"));
        loader.loadItem(item, dm, nullptr, true);
    }
    BB_LOGI("crashstage: PlaceLoader object tree built topLevel=%zu references=%zu", topLevelCount, loader.refs.size());
    if (disableScripts) {
        // Legacy place scripts are untrusted. Keep every imported Script/LocalScript
        // disabled during compatibility testing, regardless of its serialized Disabled flag.
        std::vector<InstanceRef> imported;
        dm.collectDescendants(imported);
        size_t disabledCount = 0;
        for (const auto& node : imported) {
            if (auto* script = dynamic_cast<ScriptInstance*>(node.get())) {
                script->disabled = true;
                ++disabledCount;
            }
        }
        BB_LOGI("crashstage: PlaceLoader scripts disabled for safe import count=%zu", disabledCount);
    }
    for (auto& r : loader.refs) {
        auto it = loader.byRef.find(r.referent);
        if (it == loader.byRef.end()) continue;
        if (r.prop == "PrimaryPart") r.target->attrs["PrimaryPart"] = it->second;
        else if (!r.target->setProperty(r.prop, it->second)) r.target->attrs[r.prop] = it->second;
    }
    dm.workspace = dm.getService("Workspace");
    BB_LOGI("crashstage: PlaceLoader complete topLevel=%zu", topLevelCount);
    return true;
}

}  // namespace bb
