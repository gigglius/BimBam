#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bb {

// Reads files by path relative to a 2014 client content root ("android/textures/studs.dds", "content/sky/...").
class AssetSource {
public:
    virtual ~AssetSource() = default;
    virtual bool read(const std::string& path, std::vector<uint8_t>& out) = 0;
};

std::unique_ptr<AssetSource> openDirSource(const std::string& dir);
std::unique_ptr<AssetSource> openZipSource(const std::string& zipPath);  // e.g. main.1.com.roblox.client.obb
std::unique_ptr<AssetSource> openMemorySource(std::vector<uint8_t> zipBytes);

struct TextureData {
    enum Format { RGBA8, L8, ETC1 } format = RGBA8;
    int width = 0, height = 0;
    std::vector<std::vector<uint8_t>> mips;  // level 0 first
};

bool decodeDDS(const std::vector<uint8_t>& bytes, TextureData& out);   // L8 and A8R8G8B8 (2014 android textures)
bool decodePVR2(const std::vector<uint8_t>& bytes, TextureData& out);  // legacy PVR v2 header, ETC1 payload
bool decodeImage(const std::vector<uint8_t>& bytes, TextureData& out); // jpg/png via stb_image

class Assets {
public:
    void addSource(std::unique_ptr<AssetSource> s) { if (s) sources_.push_back(std::move(s)); }
    bool empty() const { return sources_.empty(); }
    bool read(const std::string& path, std::vector<uint8_t>& out);
    bool loadTexture(const std::string& path, TextureData& out);

private:
    std::vector<std::unique_ptr<AssetSource>> sources_;
};

}  // namespace bb
