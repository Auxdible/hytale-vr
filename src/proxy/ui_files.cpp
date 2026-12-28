#include "ui_files.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

#include "../core/ui_skin.h"
#include "asset_files.h"
#include "log.h"

namespace hvr::ui {
namespace {

std::vector<uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

}  // namespace

void load_files() {
    const std::filesystem::path data = std::filesystem::path(client_dir()) / L"Data";
    Skin skin;
    int fonts = 0, pictures = 0;
    for (int f = 0; f < kFonts; ++f) {
        skin.fonts[f] = read_file(data / L"Shared" / L"UI" / L"Fonts" / kFontFiles[f]);
        if (skin.fonts[f].empty()) logf("Interface: Hytale has no font %s any more; using plain letters", kFontFiles[f]);
        else ++fonts;
    }
    for (const char* name : kPictures) {
        const std::vector<uint8_t> bytes = read_file(data / L"Game" / L"Interface" / (std::string(name) + "@2x.png"));
        assets::Image image;
        if (bytes.empty() || !assets::decode_png(bytes, image)) {
            logf("Interface: Hytale has no picture %s any more; using a plain shape", name);
            continue;
        }
        skin.pictures[name] = {static_cast<int>(image.width), static_cast<int>(image.height), std::move(image.rgba)};
        ++pictures;
    }
    logf("Interface: %d of Hytale's fonts and %d of its pictures", fonts, pictures);
    set_skin(std::move(skin));
}

}  // namespace hvr::ui
