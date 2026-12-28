#include "item_models.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>

#include "asset_files.h"
#include "log.h"

namespace hvr::items {
namespace {

using Bytes = std::vector<uint8_t>;

constexpr size_t kKept = 160;                // items kept loaded, for switching between them: a full backpack's
constexpr size_t kMostBytes = 8u << 20;      // of one file from the plugin
constexpr auto kPatience = std::chrono::seconds(6);  // for the plugin to send a file

struct Slot {
    std::string json;
    Ready state = Ready::Nothing;
    std::shared_ptr<const Loaded> item;
    uint64_t since = 0;
};

struct Download {
    Bytes bytes;
    size_t total = 0;
    bool done = false, failed = false;
};

std::mutex g_lock;
std::condition_variable g_wake;
Slot g_slots[2];
std::vector<std::string> g_requests;
std::map<std::string, Download> g_downloads;  // by path
std::map<std::string, std::shared_ptr<const Loaded>> g_kept;  // by json; null when it can't be loaded
std::vector<std::string> g_kept_order;
std::vector<std::string> g_loose;  // json of loose items to load, after what's in the hands
bool g_thread_started = false;
uint64_t g_next_serial = 1;

// Only the loading thread uses these.
assets::Zip g_zip;
bool g_zip_open = false;
std::unordered_map<std::string, std::string> g_zip_hashes;     // Hytale's own files, by path
std::unordered_map<std::string, std::shared_ptr<Bytes>> g_files;  // from the plugin, by hash

void read_hashes() {
    Bytes text;
    const std::string name = g_zip.find("CommonAssetsIndex.hashes");
    if (name.empty() || !g_zip.load_exact(name, text)) return;
    // "sha256 path" on each line, after a header or two.
    for (size_t at = 0; at < text.size();) {
        size_t end = at;
        while (end < text.size() && text[end] != '\n') ++end;
        std::string line(text.begin() + static_cast<ptrdiff_t>(at), text.begin() + static_cast<ptrdiff_t>(end));
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 66 || line[64] != ' ') continue;
        std::string path = line.substr(65);
        if (path.rfind("Common/", 0) == 0) path.erase(0, 7);
        g_zip_hashes[path] = line.substr(0, 64);
    }
}

bool from_plugin(const std::string& path, Bytes& out) {
    std::unique_lock lock(g_lock);
    g_downloads[path] = Download{};
    g_requests.push_back("FILE " + path + "\n");
    g_wake.wait_for(lock, kPatience, [&] {
        const auto it = g_downloads.find(path);
        return it == g_downloads.end() || it->second.done || it->second.failed;
    });
    const auto it = g_downloads.find(path);
    const bool ok = it != g_downloads.end() && it->second.done;
    if (ok) out = std::move(it->second.bytes);
    if (it != g_downloads.end()) g_downloads.erase(it);
    return ok;
}

// A file as the server has it: from Hytale's own files when they're the same,
// else (a mod's, or one a mod changed) from the plugin.
bool fetch(const held::ItemInfo& info, const std::string& path, Bytes& out) {
    if (path.empty()) return false;
    const auto wanted = info.hashes.find(path);
    if (wanted == info.hashes.end()) return g_zip_open && g_zip.load_exact("Common/" + path, out);
    const auto own = g_zip_hashes.find(path);
    if (g_zip_open && own != g_zip_hashes.end() && own->second == wanted->second && g_zip.load_exact("Common/" + path, out))
        return true;
    if (const auto it = g_files.find(wanted->second); it != g_files.end()) {
        out = *it->second;
        return true;
    }
    if (!from_plugin(path, out)) {
        logf("Items: couldn't get %s from the server", path.c_str());
        return false;
    }
    if (g_files.size() > 256) g_files.clear();
    g_files[wanted->second] = std::make_shared<Bytes>(out);
    return true;
}

const char* chars(const Bytes& bytes) { return reinterpret_cast<const char*>(bytes.data()); }

bool load_clip(const held::ItemInfo& info, const std::string& path, float speed, bool loop, const blocky::Model& model,
               held::Clip& out) {
    Bytes bytes;
    held::Clip clip;
    if (!fetch(info, path, bytes) || !clip.animation.parse(chars(bytes), bytes.size()) || !clip.animation.moves(model))
        return false;
    clip.speed = speed, clip.loop = loop;
    out = std::move(clip);
    return true;
}

void load_named_clip(const held::ItemInfo& info, const char* which, const blocky::Model& model, bool loop,
                     held::Clip& out) {
    int tried = 0;
    for (const std::string& name : held::clip_names(info, which)) {
        if (++tried > 6) return;
        const held::AnimationRef& ref = info.animations.at(name);
        for (const std::string* path : {&ref.first_person, &ref.third_person})
            if (load_clip(info, *path, ref.speed, loop || ref.loop, model, out)) return;
    }
}

void tint(uint8_t* pixel, const float (&color)[3]) {
    for (int c = 0; c < 3; ++c) pixel[c] = static_cast<uint8_t>(std::clamp(static_cast<float>(pixel[c]) * color[c], 0.0f, 255.0f));
}

// A block's six faces side by side, all as big as the biggest.
bool load_cube(held::HeldItem& item) {
    assets::Image faces[6];
    uint32_t size = 1;
    for (int f = 0; f < 6; ++f) {
        const std::string& path = item.info.cube[f];
        if (path.empty()) continue;
        Bytes png;
        if (!fetch(item.info, path, png) || !assets::decode_png(png, faces[f])) return false;
        size = std::max(size, faces[f].width);
    }
    size = std::min(size, 512u);
    item.width = static_cast<int>(size * 6), item.height = static_cast<int>(size);
    item.rgba.assign(static_cast<size_t>(size) * size * 6 * 4, 0);
    for (uint32_t f = 0; f < 6; ++f) {
        const assets::Image& face = faces[f];
        if (!face.width || !face.height) continue;
        // Animated textures are a strip of frames, the first on top.
        const uint32_t shown = std::min(face.height, face.width);
        for (uint32_t y = 0; y < size; ++y) {
            for (uint32_t x = 0; x < size; ++x) {
                uint8_t* out = &item.rgba[(static_cast<size_t>(y) * size * 6 + f * size + x) * 4];
                std::copy_n(face.at(x * face.width / size, y * shown / size), 4, out);
                // Hytale tints grass on top; its sides' green is a layer of its own.
                if (item.info.has_tint && f == blocky::Part::Top) tint(out, item.info.tint);
            }
        }
    }
    return true;
}

std::shared_ptr<const Loaded> load(const std::string& json) {
    auto loaded = std::make_shared<Loaded>();
    held::HeldItem& item = loaded->item;
    if (!item.info.parse(json) || !item.info.drawable()) return nullptr;
    const held::ItemInfo& info = item.info;
    if (info.has_cube) {
        if (!load_cube(item)) return nullptr;
    } else {
        Bytes bytes, png;
        assets::Image texture;
        if (!fetch(info, info.model, bytes) || !item.model.parse(chars(bytes), bytes.size())) {
            logf("Items: couldn't read %s; Hytale draws %s", info.model.c_str(), info.id.c_str());
            return nullptr;
        }
        if (!fetch(info, info.texture, png) || !assets::decode_png(png, texture)) {
            logf("Items: couldn't read %s; Hytale draws %s", info.texture.c_str(), info.id.c_str());
            return nullptr;
        }
        item.width = static_cast<int>(texture.width), item.height = static_cast<int>(texture.height);
        item.rgba = std::move(texture.rgba);
        if (info.has_tint)
            for (size_t i = 0; i + 3 < item.rgba.size(); i += 4) tint(&item.rgba[i], info.tint);
        if (!info.animation.empty()) load_clip(info, info.animation, 1, true, item.model, item.always);
        load_named_clip(info, "idle", item.model, true, item.idle);
        load_named_clip(info, "charging", item.model, false, item.charging);
        load_named_clip(info, "shoot", item.model, false, item.shoot);
        load_named_clip(info, "eat", item.model, false, item.eat);
        if (info.kind == "crossbow")
            load_clip(info, "Items/Weapons/Crossbow/Loaded.blockyanim", 1, false, item.model, item.cocked);
    }
    return loaded;
}

void run() {
    if (const std::wstring path = assets::find_assets_zip(); !path.empty()) g_zip_open = g_zip.open(path);
    if (g_zip_open) read_hashes();
    logf("Items: %s, %zu of Hytale's own files known", g_zip_open ? "Assets.zip open" : "couldn't open Assets.zip",
         g_zip_hashes.size());
    for (;;) {
        std::string json;
        {
            std::unique_lock lock(g_lock);
            const auto next = [&]() -> const std::string* {
                for (const Slot& slot : g_slots)
                    if (slot.state == Ready::Loading) return &slot.json;
                return g_loose.empty() ? nullptr : &g_loose.front();
            };
            g_wake.wait(lock, [&] { return next() != nullptr; });
            json = *next();
        }
        std::shared_ptr<const Loaded> made;
        try {
            made = load(json);
        } catch (const std::exception& e) {
            logf("Items: loading failed: %s", e.what());
        }
        std::lock_guard lock(g_lock);
        g_loose.erase(std::remove(g_loose.begin(), g_loose.end(), json), g_loose.end());
        if (g_kept_order.size() >= kKept) {
            g_kept.erase(g_kept_order.front());
            g_kept_order.erase(g_kept_order.begin());
        }
        if (g_kept.emplace(json, made).second) g_kept_order.push_back(json);
        for (Slot& slot : g_slots) {
            if (slot.json != json || slot.state != Ready::Loading) continue;
            slot.item = made;
            slot.state = made ? Ready::Yes : Ready::Failed;
        }
    }
}

int digit(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

void append_base64(const std::string& text, size_t from, size_t to, Bytes& out) {
    uint32_t bits = 0;
    int count = 0;
    for (size_t i = from; i < to; ++i) {
        const int value = digit(text[i]);
        if (value < 0) break;
        bits = bits << 6 | static_cast<uint32_t>(value);
        count += 6;
        if (count >= 8) count -= 8, out.push_back(static_cast<uint8_t>(bits >> count));
    }
}

void wake_loader() {
    if (!g_thread_started) {
        g_thread_started = true;
        std::thread(run).detach();
    }
    g_wake.notify_all();
}

// The same item, sized for the hands as they are now.
std::shared_ptr<const Loaded> settled_for(const std::shared_ptr<const Loaded>& item, float fist_unit) {
    if (std::fabs(item->fist_unit - fist_unit) <= 0.01f * fist_unit) return item;
    auto settled = std::make_shared<Loaded>(*item);
    settled->item.settle(fist_unit);
    settled->fist_unit = fist_unit;
    settled->serial = g_next_serial++;
    return settled;
}

}  // namespace

void set_held(int slot, const std::string& json) {
    if (slot < 0 || slot > 1) return;
    std::lock_guard lock(g_lock);
    Slot& at = g_slots[slot];
    if (at.json == json) return;
    at = Slot{};
    at.json = json;
    at.since = GetTickCount64();
    if (json.empty() || json == "{}") return;
    if (const auto kept = g_kept.find(json); kept != g_kept.end()) {
        at.item = kept->second;
        at.state = at.item ? Ready::Yes : Ready::Failed;
        return;
    }
    at.state = Ready::Loading;
    wake_loader();
}

void forget() {
    std::lock_guard lock(g_lock);
    for (Slot& slot : g_slots) slot = Slot{};
    g_loose.clear();
    g_requests.clear();
    for (auto& [path, download] : g_downloads) download.failed = true;
    // What couldn't be loaded may load next time.
    for (auto it = g_kept.begin(); it != g_kept.end();) {
        if (it->second) {
            ++it;
            continue;
        }
        g_kept_order.erase(std::remove(g_kept_order.begin(), g_kept_order.end(), it->first), g_kept_order.end());
        it = g_kept.erase(it);
    }
    g_wake.notify_all();
}

void take_file(const std::string& line) {
    // The path comes last and can have spaces.
    size_t starts[4] = {}, at = 0;
    for (size_t& start : starts) {
        at = line.find(' ', at);
        if (at == std::string::npos) return;
        start = ++at;
    }
    const long long offset = std::strtoll(line.c_str() + starts[0], nullptr, 10);
    const long long total = std::strtoll(line.c_str() + starts[1], nullptr, 10);
    std::lock_guard lock(g_lock);
    const auto it = g_downloads.find(line.substr(starts[3]));
    if (it == g_downloads.end() || it->second.done || it->second.failed) return;
    Download& file = it->second;
    if (total < 0 || total > static_cast<long long>(kMostBytes) || offset != static_cast<long long>(file.bytes.size())) {
        file.failed = true;
    } else {
        file.total = static_cast<size_t>(total);
        append_base64(line, starts[2], starts[3] - 1, file.bytes);
        file.done = file.bytes.size() >= file.total;
    }
    if (file.done || file.failed) g_wake.notify_all();
}

std::vector<std::string> take_requests() {
    std::lock_guard lock(g_lock);
    return std::exchange(g_requests, {});
}

Ready state(int slot) {
    std::lock_guard lock(g_lock);
    const Slot& at = g_slots[slot & 1];
    // Loading takes a moment; longer (a big mod file) and Hytale's own drawing fills in.
    if (at.state == Ready::Loading && GetTickCount64() - at.since > 400) return Ready::Failed;
    return at.state;
}

std::shared_ptr<const Loaded> held(int slot, float fist_unit) {
    std::lock_guard lock(g_lock);
    Slot& at = g_slots[slot & 1];
    if (at.state != Ready::Yes || !at.item) return nullptr;
    if (auto settled = settled_for(at.item, fist_unit); settled != at.item) {
        // First time in this hand, or the size of the hands was changed.
        const held::HeldItem& i = settled->item;
        logf("Items: %s (%s) from %s, %s, %.0f units ahead of the hand and %.0f behind%s", i.info.id.c_str(),
             i.info.kind.c_str(), i.info.has_cube ? "its block's textures" : i.info.model.c_str(),
             i.rests ? "resting on the hand" : "in the fist", i.reach, i.tail, i.info.vr.has_grip ? ", its mod's grip" : "");
        at.item = settled;
        g_kept[at.json] = settled;
    }
    return at.item;
}

std::shared_ptr<const Loaded> loose(const std::string& json, float fist_unit) {
    if (json.empty()) return nullptr;
    std::lock_guard lock(g_lock);
    const auto kept = g_kept.find(json);
    if (kept == g_kept.end()) {
        if (std::find(g_loose.begin(), g_loose.end(), json) == g_loose.end()) {
            g_loose.push_back(json);
            wake_loader();
        }
        return nullptr;
    }
    if (kept->second) kept->second = settled_for(kept->second, fist_unit);
    return kept->second;
}

}  // namespace hvr::items
