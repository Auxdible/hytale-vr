#include "asset_files.h"

#include <windows.h>
#include <objidl.h>

#include <algorithm>
namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

#include <cstring>
#include <filesystem>
#include <mutex>

#include "log.h"

namespace hvr::assets {
namespace {

uint16_t u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t u32(const uint8_t* p) { return u16(p) | (static_cast<uint32_t>(u16(p + 2)) << 16); }
uint64_t u64(const uint8_t* p) { return u32(p) | (static_cast<uint64_t>(u32(p + 4)) << 32); }

}  // namespace

bool Zip::open(const std::wstring& path) {
    file_.open(path, std::ios::binary);
    if (!file_) return false;
    file_.seekg(0, std::ios::end);
    const uint64_t file_size = static_cast<uint64_t>(file_.tellg());
    const uint64_t tail_size = std::min<uint64_t>(file_size, 65536 + 22);
    std::vector<uint8_t> tail(static_cast<size_t>(tail_size));
    if (!read(file_size - tail_size, tail.data(), tail.size())) return false;
    size_t end = std::string::npos;
    for (size_t i = tail.size() - 22 + 1; i-- > 0;)
        if (u32(&tail[i]) == 0x06054b50u) {
            end = i;
            break;
        }
    if (end == std::string::npos) return false;
    uint64_t count = u16(&tail[end + 10]);
    uint64_t directory_size = u32(&tail[end + 12]);
    uint64_t directory = u32(&tail[end + 16]);
    if ((count == 0xffff || directory == 0xffffffffu) && end >= 20 && u32(&tail[end - 20]) == 0x07064b50u) {
        // ZIP64: the real numbers are in a second end record.
        uint8_t record[56];
        if (!read(u64(&tail[end - 20 + 8]), record, sizeof(record)) || u32(record) != 0x06064b50u) return false;
        count = u64(record + 32);
        directory_size = u64(record + 40);
        directory = u64(record + 48);
    }
    std::vector<uint8_t> dir(static_cast<size_t>(directory_size));
    if (!read(directory, dir.data(), dir.size())) return false;
    for (size_t at = 0, n = 0; n < count && at + 46 <= dir.size(); ++n) {
        const uint8_t* p = &dir[at];
        if (u32(p) != 0x02014b50u) return false;
        ZipEntry entry;
        entry.method = u16(p + 10);
        entry.packed = u32(p + 20);
        entry.size = u32(p + 24);
        entry.header = u32(p + 42);
        const size_t name_length = u16(p + 28), extra_length = u16(p + 30), comment_length = u16(p + 32);
        if (at + 46 + name_length + extra_length > dir.size()) return false;
        const uint8_t* extra = p + 46 + name_length;
        for (size_t e = 0; e + 4 <= extra_length;) {
            const uint16_t id = u16(extra + e), length = u16(extra + e + 2);
            if (id == 0x0001) {
                const uint8_t* field = extra + e + 4;
                if (entry.size == 0xffffffffu) entry.size = u64(field), field += 8;
                if (entry.packed == 0xffffffffu) entry.packed = u64(field), field += 8;
                if (entry.header == 0xffffffffu) entry.header = u64(field);
            }
            e += 4u + length;
        }
        std::string name(reinterpret_cast<const char*>(p + 46), name_length);
        std::replace(name.begin(), name.end(), '\\', '/');
        entries_[name] = entry;
        at += 46 + name_length + extra_length + comment_length;
    }
    return !entries_.empty();
}

std::string Zip::find(std::string path) const {
    std::replace(path.begin(), path.end(), '\\', '/');
    while (!path.empty() && path.front() == '/') path.erase(path.begin());
    const std::string suffix = "/" + path;
    std::string best;
    for (const auto& [name, entry] : entries_) {
        const bool match = name == path || (name.size() > suffix.size() &&
                                            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0);
        if (match && (best.empty() || name.size() < best.size())) best = name;
    }
    return best;
}

bool Zip::load(const std::string& path, std::vector<uint8_t>& out) {
    const std::string name = find(path);
    const auto it = entries_.find(name);
    if (name.empty() || it == entries_.end()) {
        logf("Character: %s is not in Assets.zip", path.c_str());
        return false;
    }
    if (it->second.method != 0) {
        logf("Character: %s is compressed (method %u), which isn't supported", name.c_str(), it->second.method);
        return false;
    }
    return load_exact(name, out);
}

bool Zip::load_exact(const std::string& name, std::vector<uint8_t>& out) {
    const auto it = entries_.find(name);
    if (it == entries_.end() || it->second.method != 0) return false;
    const ZipEntry& entry = it->second;
    uint8_t header[30];
    if (!read(entry.header, header, sizeof(header)) || u32(header) != 0x04034b50u) return false;
    out.resize(static_cast<size_t>(entry.size));
    return read(entry.header + 30 + u16(header + 26) + u16(header + 28), out.data(), out.size());
}

bool Zip::read(uint64_t offset, void* out, size_t size) {
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(offset));
    file_.read(static_cast<char*>(out), static_cast<std::streamsize>(size));
    return file_.gcount() == static_cast<std::streamsize>(size);
}

std::wstring find_assets_zip() {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path beside = fs::path(client_dir()).parent_path() / L"Assets.zip";
    if (fs::exists(beside, error)) return beside.wstring();
    wchar_t appdata[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) return {};
    for (const wchar_t* channel : {L"release", L"pre-release"}) {
        const fs::path path = fs::path(appdata) / L"Hytale" / L"install" / channel / L"package" / L"game" / L"latest" /
                              L"Assets.zip";
        if (fs::exists(path, error)) return path.wstring();
    }
    return {};
}

// The character and the held items load on threads of their own.
static bool start_gdiplus() {
    static std::mutex starting;
    static ULONG_PTR token = 0;
    std::lock_guard lock(starting);
    if (token) return true;
    Gdiplus::GdiplusStartupInput input;
    return Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;
}

bool save_png(const std::wstring& path, uint32_t width, uint32_t height, const std::vector<uint8_t>& rgba) {
    if (!start_gdiplus()) return false;
    Gdiplus::Bitmap bitmap(static_cast<INT>(width), static_cast<INT>(height), PixelFormat32bppARGB);
    Gdiplus::BitmapData data{};
    Gdiplus::Rect rect(0, 0, static_cast<INT>(width), static_cast<INT>(height));
    if (bitmap.LockBits(&rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &data) != Gdiplus::Ok) return false;
    for (uint32_t y = 0; y < height; ++y) {
        uint8_t* row = static_cast<uint8_t*>(data.Scan0) + static_cast<ptrdiff_t>(y) * data.Stride;
        for (uint32_t x = 0; x < width; ++x) {
            const uint8_t* in = &rgba[(static_cast<size_t>(y) * width + x) * 4];
            row[x * 4 + 0] = in[2], row[x * 4 + 1] = in[1], row[x * 4 + 2] = in[0], row[x * 4 + 3] = in[3];
        }
    }
    bitmap.UnlockBits(&data);
    const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    return bitmap.Save(path.c_str(), &png, nullptr) == Gdiplus::Ok;
}

bool decode_png(const std::vector<uint8_t>& bytes, Image& image) {
    if (!start_gdiplus()) return false;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
    if (!memory) return false;
    std::memcpy(GlobalLock(memory), bytes.data(), bytes.size());
    GlobalUnlock(memory);
    IStream* stream = nullptr;
    if (CreateStreamOnHGlobal(memory, TRUE, &stream) != S_OK) {
        GlobalFree(memory);
        return false;
    }
    bool ok = false;
    {
        Gdiplus::Bitmap bitmap(stream);
        Gdiplus::BitmapData data{};
        Gdiplus::Rect rect(0, 0, static_cast<INT>(bitmap.GetWidth()), static_cast<INT>(bitmap.GetHeight()));
        if (bitmap.GetLastStatus() == Gdiplus::Ok && rect.Width > 0 && rect.Height > 0 &&
            bitmap.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) == Gdiplus::Ok) {
            image.width = static_cast<uint32_t>(rect.Width);
            image.height = static_cast<uint32_t>(rect.Height);
            image.rgba.resize(static_cast<size_t>(image.width) * image.height * 4);
            for (uint32_t y = 0; y < image.height; ++y) {
                const uint8_t* row = static_cast<const uint8_t*>(data.Scan0) + static_cast<ptrdiff_t>(y) * data.Stride;
                for (uint32_t x = 0; x < image.width; ++x) {
                    uint8_t* out = &image.rgba[(static_cast<size_t>(y) * image.width + x) * 4];
                    out[0] = row[x * 4 + 2], out[1] = row[x * 4 + 1], out[2] = row[x * 4 + 0], out[3] = row[x * 4 + 3];
                }
            }
            bitmap.UnlockBits(&data);
            ok = true;
        }
    }
    stream->Release();
    return ok;
}

}  // namespace hvr::assets
