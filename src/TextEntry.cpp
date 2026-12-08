#include "TextEntry.h"

#include "PCH.h"

namespace OS::TextEntry {
    namespace {
        // 0 = not resolved yet, -1 = resolved to "cannot be read".
        std::ptrdiff_t g_countOffset = 0;

        void ResolveOnce(const RE::ControlMap* a_map) {
            if (g_countOffset != 0) {
                return;
            }
            const auto* const bytes = reinterpret_cast<const std::uint8_t*>(a_map);
            const auto        base  = ResolveArrayBase(bytes);
            if (base == 0) {
                g_countOffset = -1;
                spdlog::warn(
                    "TextEntry: couldn't find ControlMap::textEntryCount, so the editor hotkey can open while another "
                    "menu's text field has focus");
                return;
            }
            g_countOffset = base + kCountFromBase;
            const auto raw =
                *reinterpret_cast<const std::int8_t*>(bytes + g_countOffset);
            spdlog::info("TextEntry: ControlMap text-entry counter at +0x{:X} "
                         "(array base +0x{:X}), reading {}.",
                         g_countOffset, base, static_cast<int>(raw));
        }
    }  // namespace

    bool Active() {
        auto* const map = RE::ControlMap::GetSingleton();
        if (!map) {
            return false;
        }
        ResolveOnce(map);
        if (g_countOffset <= 0) {
            return false;
        }
        const auto count = static_cast<std::int32_t>(
            *reinterpret_cast<const std::int8_t*>(
                reinterpret_cast<const std::uint8_t*>(map) + g_countOffset));
        return CountMeansTyping(count);
    }
}  // namespace OS::TextEntry
