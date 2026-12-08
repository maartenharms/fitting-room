#pragma once

#include "HeadPart.h"  // Kind, Slot

#include <optional>
#include <string>

namespace OS::HeadShotPlan {
    // Where the camera turns and how close it comes
    struct Shot {
        const char* node{ nullptr };
        float       closeness{ 0.0f };

        [[nodiscard]] bool Valid() const { return node && node[0] != 0; }

        [[nodiscard]] bool operator==(const Shot& a_rhs) const {
            const bool sameNode = (node == nullptr && a_rhs.node == nullptr) ||
                                  (node && a_rhs.node && std::string(node) == a_rhs.node);
            return sameNode && closeness == a_rhs.closeness;
        }
    };

    struct Selection {
        std::optional<HeadPart::Kind> kind{};
        std::optional<HeadPart::Slot> slot{};

        [[nodiscard]] bool Any() const { return kind.has_value() || slot.has_value(); }
    };

    [[nodiscard]] inline Shot ShotFor(const Selection& a_sel) {
        if (a_sel.kind) {
            switch (*a_sel.kind) {
                case HeadPart::Kind::kHair:
                    return { "NPC Head [Head]", 0.72f };
                case HeadPart::Kind::kEyes:
                case HeadPart::Kind::kBrows:
                case HeadPart::Kind::kFacialHair:
                    return { "NPC Head [Head]", 0.86f };
            }
        }
        if (a_sel.slot) {
            // Hair distance, not face distance, and it is not a taste call
            return { "NPC Head [Head]", 0.72f };
        }
        return {};
    }

    // The string the shot driver compares frame to frame
    [[nodiscard]] inline std::string KeyFor(const Selection& a_sel) {
        if (a_sel.kind) {
            switch (*a_sel.kind) {
                case HeadPart::Kind::kHair:       return "hair";
                case HeadPart::Kind::kEyes:       return "eyes";
                case HeadPart::Kind::kBrows:      return "brows";
                case HeadPart::Kind::kFacialHair: return "facialhair";
            }
        }
        if (a_sel.slot) {
            return "headslot:" + std::to_string(*a_sel.slot);
        }
        return {};
    }
}  // namespace OS::HeadShotPlan
