// Reads Hytale's own files: Assets.zip (stored, not compressed) and its PNGs.
#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace hvr::assets {

struct ZipEntry {
    uint64_t header = 0, size = 0, packed = 0;
    uint16_t method = 0;
};

class Zip {
public:
    bool open(const std::wstring& path);
    // The shortest entry whose path is `path` or ends with "/" + path.
    std::string find(std::string path) const;
    bool load(const std::string& path, std::vector<uint8_t>& out);
    // The entry with exactly this path; quietly false when there's none.
    bool load_exact(const std::string& name, std::vector<uint8_t>& out);

private:
    bool read(uint64_t offset, void* out, size_t size);

    std::ifstream file_;
    std::unordered_map<std::string, ZipEntry> entries_;
};

std::wstring find_assets_zip();  // empty when there's none

struct Image {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;  // top row first
    const uint8_t* at(uint32_t x, uint32_t y) const { return &rgba[(static_cast<size_t>(y) * width + x) * 4]; }
};

bool decode_png(const std::vector<uint8_t>& bytes, Image& image);
bool save_png(const std::wstring& path, uint32_t width, uint32_t height, const std::vector<uint8_t>& rgba);

}  // namespace hvr::assets
