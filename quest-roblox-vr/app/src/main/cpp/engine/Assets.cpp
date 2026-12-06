#include "Assets.h"

#include <cstring>
#include <fstream>

#include "../third_party/miniz/miniz.h"
#include "Log.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "../third_party/stb/stb_image.h"

namespace bb {
namespace {

bool readFile(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    out.resize(static_cast<size_t>(f.tellg()));
    f.seekg(0);
    f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(f);
}

class DirSource : public AssetSource {
public:
    explicit DirSource(std::string d) : dir_(std::move(d)) {}
    bool read(const std::string& path, std::vector<uint8_t>& out) override { return readFile(dir_ + "/" + path, out); }

private:
    std::string dir_;
};

class ZipSource : public AssetSource {
public:
    ZipSource() { std::memset(&zip_, 0, sizeof zip_); }
    ~ZipSource() override { if (open_) mz_zip_reader_end(&zip_); }
    bool openFile(const std::string& p) { return open_ = mz_zip_reader_init_file(&zip_, p.c_str(), 0); }
    bool openMem(std::vector<uint8_t> b) {
        mem_ = std::move(b);
        return open_ = mz_zip_reader_init_mem(&zip_, mem_.data(), mem_.size(), 0);
    }
    bool read(const std::string& path, std::vector<uint8_t>& out) override {
        int idx = mz_zip_reader_locate_file(&zip_, path.c_str(), nullptr, 0);
        if (idx < 0) return false;
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip_, static_cast<mz_uint>(idx), &st)) return false;
        out.resize(static_cast<size_t>(st.m_uncomp_size));
        return mz_zip_reader_extract_to_mem(&zip_, static_cast<mz_uint>(idx), out.data(), out.size(), 0);
    }

private:
    mz_zip_archive zip_;
    std::vector<uint8_t> mem_;
    bool open_ = false;
};

uint32_t rd32(const std::vector<uint8_t>& b, size_t o) {
    return b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (static_cast<uint32_t>(b[o + 3]) << 24);
}

}  // namespace

std::unique_ptr<AssetSource> openDirSource(const std::string& dir) { return std::make_unique<DirSource>(dir); }

std::unique_ptr<AssetSource> openZipSource(const std::string& zipPath) {
    auto z = std::make_unique<ZipSource>();
    if (!z->openFile(zipPath)) return nullptr;
    BB_LOGI("assets: opened %s", zipPath.c_str());
    return z;
}

std::unique_ptr<AssetSource> openMemorySource(std::vector<uint8_t> zipBytes) {
    auto z = std::make_unique<ZipSource>();
    if (!z->openMem(std::move(zipBytes))) return nullptr;
    return z;
}

bool decodeDDS(const std::vector<uint8_t>& b, TextureData& out) {
    if (b.size() < 128 || std::memcmp(b.data(), "DDS ", 4) != 0) return false;
    int h = static_cast<int>(rd32(b, 12)), w = static_cast<int>(rd32(b, 16));
    int mips = std::max(1, static_cast<int>(rd32(b, 28)));
    uint32_t pfFlags = rd32(b, 80), bits = rd32(b, 88);
    int bpp;
    if ((pfFlags & 0x20000) && bits == 8) { out.format = TextureData::L8; bpp = 1; }
    else if ((pfFlags & 0x40) && bits == 32) { out.format = TextureData::RGBA8; bpp = 4; }
    else return false;
    out.width = w;
    out.height = h;
    out.mips.clear();
    size_t off = 128;
    for (int i = 0; i < mips && w > 0 && h > 0; i++) {
        size_t n = static_cast<size_t>(w) * h * bpp;
        if (off + n > b.size()) break;
        std::vector<uint8_t> level(b.begin() + off, b.begin() + off + n);
        if (bpp == 4)
            for (size_t p = 0; p < n; p += 4) std::swap(level[p], level[p + 2]);  // BGRA -> RGBA
        out.mips.push_back(std::move(level));
        off += n;
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
    }
    return !out.mips.empty();
}

bool decodePVR2(const std::vector<uint8_t>& b, TextureData& out) {
    if (b.size() < 52 || rd32(b, 0) != 52 || std::memcmp(b.data() + 44, "PVR!", 4) != 0) return false;
    int h = static_cast<int>(rd32(b, 4)), w = static_cast<int>(rd32(b, 8));
    int mips = static_cast<int>(rd32(b, 12)) + 1;
    uint32_t flags = rd32(b, 16);
    if ((flags & 0xff) != 0x36) return false;  // OGL_ETC_RGB_4BPP
    out.format = TextureData::ETC1;
    out.width = w;
    out.height = h;
    out.mips.clear();
    size_t off = 52;
    for (int i = 0; i < mips; i++) {
        size_t n = static_cast<size_t>(std::max(1, (w + 3) / 4)) * std::max(1, (h + 3) / 4) * 8;
        if (off + n > b.size()) break;
        out.mips.emplace_back(b.begin() + off, b.begin() + off + n);
        off += n;
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
    }
    return !out.mips.empty();
}

bool decodeImage(const std::vector<uint8_t>& b, TextureData& out) {
    int w, h, n;
    unsigned char* px = stbi_load_from_memory(b.data(), static_cast<int>(b.size()), &w, &h, &n, 4);
    if (!px) return false;
    out.format = TextureData::RGBA8;
    out.width = w;
    out.height = h;
    out.mips.assign(1, std::vector<uint8_t>(px, px + static_cast<size_t>(w) * h * 4));
    stbi_image_free(px);
    return true;
}

bool Assets::read(const std::string& path, std::vector<uint8_t>& out) {
    for (auto& s : sources_)
        if (s->read(path, out)) return true;
    return false;
}

bool Assets::loadTexture(const std::string& path, TextureData& out) {
    std::vector<uint8_t> bytes;
    if (!read(path, bytes)) return false;
    bool ok = decodeDDS(bytes, out) || decodePVR2(bytes, out) || decodeImage(bytes, out);
    if (!ok) BB_LOGW("assets: could not decode %s", path.c_str());
    return ok;
}

}  // namespace bb
