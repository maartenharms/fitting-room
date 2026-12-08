#pragma once

#include "FuckCompat.h"
#include "WeaponSlots.h"

namespace OS::GameIcons {
    // game-icons.net glyphs, from FLICK's game icons font, for the rows Font Awesome has nothing for
    [[nodiscard]] const char* ForWeapon(WeaponClass a_class);
    [[nodiscard]] const char* ForHair();
    [[nodiscard]] const char* ForHairColour();  // a dye bottle, for the Dye page's hair colour
    [[nodiscard]] const char* ForSlotBit(std::uint32_t a_bit);  // by biped bit, slot number less 30

    // One drawn a_size high with its top left at a_pos
    void DrawAt(const char* a_icon, const ImVec2& a_pos, float a_size, ImU32 a_col);

    // Its width a_size high
    [[nodiscard]] float Width(const char* a_icon, float a_size);
}  // namespace OS::GameIcons
