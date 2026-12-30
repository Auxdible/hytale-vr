// Draws the mod's panels, signs and labels the way Hytale draws its own: with
// Hytale's fonts, frames and colors. The files are read from the player's own
// Hytale (see proxy/ui_files.cpp) and never shipped; without them the same
// layouts come out in plain shapes and blocky letters. Platform-free.
//
// Everything is laid out in Hytale's own interface units, where a button is 44 high.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hvr {

// A picture for a label in the world.
struct AmmoPicture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;  // premultiplied, bottom row first
};

namespace ui {

enum class Font { Body, Bold, Title };
constexpr int kFonts = 3;
// Under Client/Data/Shared/UI/Fonts, by Font.
constexpr const char* kFontFiles[kFonts] = {"NunitoSans-SemiBold.ttf", "NunitoSans-ExtraBold.ttf", "Lexend-Bold.ttf"};

// Under Client/Data/Game/Interface, each with "@2x.png" after it: two pixels a unit.
constexpr const char* kPictures[] = {
    "Common/Buttons/Primary",
    "Common/Buttons/Primary_Hovered",
    "Common/Buttons/Secondary",
    "Common/Buttons/Tertiary_Active",
    "Common/BackButton",
    "Common/BackButtonHovered",
    "Common/ContainerHeader",
    "Common/ContainerPatch",
    "Common/ContainerFullPatch",
    "Common/ContainerDecorationTop",
    "Common/ContainerDecorationBottom",
    "Common/ContainerCloseButton",
    "Common/SliderHandle",
    "InGame/Hud/Health/HealthIcon",
    "InGame/Hud/Health/HealthBackground",
    "InGame/Hud/Health/HealthBarFill",
    "InGame/Hud/Mana/ManaIcon",
    "InGame/Hud/Mana/ManaBackground",
    "InGame/Hud/Mana/ManaFill",
    "InGame/Hud/Stamina/StaminaBackground",
    "InGame/Hud/Stamina/StaminaBar",
    "InGame/Pages/Inventory/CharacterPanelStatIconStamina",
    "InGame/Hud/ActiveSlot",
    "InGame/Hud/HotbarDivider",
    "InGame/Pages/Inventory/Slot",
    "InGame/Pages/Inventory/SlotDefault",
    "InGame/Pages/Inventory/ArmorSlotIconHead",
    "InGame/Pages/Inventory/ArmorSlotIconChest",
    "InGame/Pages/Inventory/ArmorSlotIconHands",
    "InGame/Pages/Inventory/ArmorSlotIconLegs",
    "InGame/Pages/Inventory/UtilitySlotIcon",
};

struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;  // not premultiplied, top row first
};

struct Skin {
    std::vector<uint8_t> fonts[kFonts];
    std::map<std::string, Picture> pictures;
};

// Once, before anything is drawn with it.
void set_skin(Skin skin);
const Skin& skin();
const Picture* picture(const std::string& name);  // null without Hytale's file

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
};

// Hytale's own, from Common.ui, Container.ui and Colors.xaml.
constexpr Color kText{209, 218, 230}, kDimText{150, 169, 190}, kTitleText{180, 200, 201}, kButtonText{189, 203, 211},
    kGoldText{240, 222, 123}, kWhite{255, 255, 255}, kGood{72, 209, 133}, kBad{235, 84, 84}, kPanel{22, 33, 47},
    kPanelEdge{45, 57, 73}, kHeader{32, 53, 82}, kDark{12, 21, 30}, kGold{218, 164, 68}, kBronze{189, 144, 80},
    kButton{39, 51, 73}, kButtonEdge{67, 78, 101}, kPrimary{74, 93, 158}, kPrimaryEdge{88, 138, 194};

// size is the letters' em, as in CSS. Text is UTF-8.
float text_width(const std::string& text, Font font, float size);

class Canvas {
public:
    // Its size in units, and how many pixels go into one.
    Canvas(float width, float height, float scale);

    // x and y are from the top left. Edges are smooth.
    void fill(float x, float y, float w, float h, Color color, float round = 0);
    void frame(float x, float y, float w, float h, Color inside, Color edge, float thick, float round);
    void disc(float x, float y, float radius, Color color);
    void moon(float x, float y, float radius, Color color);  // a crescent, open to the top right
    // One of Hytale's pictures stretched there, its corners kept as they are:
    // border_x and border_y units of it on each side. False without the file.
    bool patch(const std::string& name, float x, float y, float w, float h, float border_x = 0, float border_y = 0);
    // The left part of a bar's picture, cut off at w of all, its ends kept as border_x says.
    bool bar(const std::string& name, float x, float y, float w, float h, float all, float border_x = 0);
    // Only the shape of a picture, in one color.
    bool shape(const std::string& name, float x, float y, float w, float h, Color color);
    // y is the middle of its capital letters. outline: how far a dark edge reaches around them.
    void text(const std::string& text, float x, float y, Font font, float size, Color color, float outline = 0);

    AmmoPicture label() const;           // for the world
    std::vector<uint8_t> tile() const;   // not premultiplied, top row first
    int pixels_wide() const { return width_; }
    int pixels_high() const { return height_; }

private:
    void over(int x, int y, Color color, float cover);
    void rounded(float x, float y, float w, float h, Color color, float round);
    bool stretch(const std::string& name, float x, float y, float w, float h, float border_x, float border_y, float all, const Color* tint = nullptr);

    int width_, height_;
    float scale_;
    std::vector<float> rgba_;  // premultiplied, 0..1, top row first
};

}  // namespace ui
}  // namespace hvr
