#include "GameIcons.h"

#include "FUCK/IconsGameIcons.h"

namespace OS::GameIcons {
    namespace {
        constexpr const char* kWeapon[] = {
            ICON_GI_BROADSWORD,    // Sword
            ICON_GI_PLAIN_DAGGER,  // Dagger
            ICON_GI_WAR_AXE,       // WarAxe
            ICON_GI_FLANGED_MACE,  // Mace
            ICON_GI_RELIC_BLADE,   // Greatsword
            ICON_GI_WARHAMMER,     // BattleaxeWarhammer
            ICON_GI_BOW_ARROW,     // Bow
            ICON_GI_CROSSBOW,      // Crossbow
            ICON_GI_WIZARD_STAFF,  // Staff
            ICON_GI_QUIVER,        // Arrows
            ICON_GI_DART,          // Bolts
        };
        static_assert(std::size(kWeapon) == kWeaponClassCount, "one icon per WeaponClass");

        struct Slot {
            std::uint32_t bit;
            const char*   icon;
        };

        // Outer and under share one, as the row's name tells them apart
        constexpr Slot kSlots[] = {
            { 19, ICON_GI_BELT_ARMOR },     { 22, ICON_GI_BELT_ARMOR },
            { 23, ICON_GI_ARMOR_CUISSES },  { 24, ICON_GI_ARMOR_CUISSES },
            { 27, ICON_GI_PAULDRONS },
            { 28, ICON_GI_BICEPS },         { 29, ICON_GI_BICEPS },
        };

        ImFont* Font() { return FUCK::GetFont(FUCK::Font::kGameIcons); }
    }  // namespace

    const char* ForWeapon(WeaponClass a_class) {
        const auto i = static_cast<std::size_t>(a_class);
        return i < kWeaponClassCount && Font() ? kWeapon[i] : nullptr;
    }

    const char* ForHair() { return Font() ? ICON_GI_HAIR_STRANDS : nullptr; }
    const char* ForHairColour() { return Font() ? ICON_GI_SQUARE_BOTTLE : nullptr; }

    const char* ForSlotBit(std::uint32_t a_bit) {
        if (!Font()) {
            return nullptr;
        }
        for (const auto& slot : kSlots) {
            if (slot.bit == a_bit) {
                return slot.icon;
            }
        }
        return nullptr;
    }

    void DrawAt(const char* a_icon, const ImVec2& a_pos, float a_size, ImU32 a_col) {
        auto* font = Font();
        if (!a_icon || !font) {
            return;
        }
        FUCK::PushFont(font, a_size);
        ui::TextAt(a_pos, a_col, a_icon);
        FUCK::PopFont();
    }

    float Width(const char* a_icon, float a_size) {
        auto* font = Font();
        if (!a_icon || !font) {
            return 0.0f;
        }
        FUCK::PushFont(font, a_size);
        const float w = FUCK::CalcTextSize(a_icon).x;
        FUCK::PopFont();
        return w;
    }
}  // namespace OS::GameIcons
