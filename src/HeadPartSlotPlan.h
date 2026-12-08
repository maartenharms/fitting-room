#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// A head-part slot that Fitting Room did not know about at compile time
namespace OS::HeadPartSlotPlan {
    // One past the engine's last named type
    inline constexpr std::uint32_t kFirstCustomType = 7;

    [[nodiscard]] inline bool IsCustomType(std::uint32_t a_type) {
        return a_type >= kFirstCustomType;
    }

    // What discovery found for one slot
    struct Slot {
        std::uint32_t type{ 0 };
        std::size_t   parts{ 0 };
        std::string   plugin;  // defining plugin of the first non-extra part
        std::string   label;   // resolved by LabelFor, never empty
    };

    // The name shown on the row
    [[nodiscard]] inline std::string LabelFor(std::uint32_t a_type,
                                              std::string_view a_soleTranslationValue,
                                              std::string_view a_pluginName) {
        if (!a_soleTranslationValue.empty()) {
            return std::string{ a_soleTranslationValue };
        }
        if (!a_pluginName.empty()) {
            std::string_view stem = a_pluginName;
            if (const auto dot = stem.find_last_of('.'); dot != std::string_view::npos) {
                stem = stem.substr(0, dot);
            }
            if (!stem.empty()) {
                return std::string{ stem };
            }
        }
        return "Head part type " + std::to_string(a_type);
    }

    // Parse a translation file's text into the sole value the ladder wants
    [[nodiscard]] inline std::string SoleTranslationValue(std::string_view a_text) {
        std::string        found;
        std::size_t        usable = 0;
        std::size_t        pos = 0;
        while (pos <= a_text.size()) {
            const auto nl   = a_text.find('\n', pos);
            auto       line = a_text.substr(pos, nl == std::string_view::npos
                                                     ? std::string_view::npos
                                                     : nl - pos);
            pos = (nl == std::string_view::npos) ? a_text.size() + 1 : nl + 1;
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            const auto tab = line.find('\t');
            if (tab == std::string_view::npos) {
                continue;  // a blank line or a comment, not a pair
            }
            auto value = line.substr(tab + 1);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
                value.remove_prefix(1);
            }
            while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) {
                value.remove_suffix(1);
            }
            if (value.empty()) {
                continue;
            }
            ++usable;
            if (usable > 1) {
                return {};  // two keys cannot say which slot they name
            }
            found = std::string{ value };
        }
        return found;
    }

    // Put the discovered slots in the order the browser shows them
    inline void SortForDisplay(std::vector<Slot>& a_slots) {
        for (std::size_t i = 1; i < a_slots.size(); ++i) {
            auto        held = std::move(a_slots[i]);
            std::size_t j    = i;
            while (j > 0 && a_slots[j - 1].type > held.type) {
                a_slots[j] = std::move(a_slots[j - 1]);
                --j;
            }
            a_slots[j] = std::move(held);
        }
    }
}  // namespace OS::HeadPartSlotPlan
