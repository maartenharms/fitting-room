#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

// Pure label-disambiguation logic for the editor's "Editing:" target selector
namespace OS {
    struct TargetLabelInput {
        std::string name;    // the actor/base display name
        std::string plugin;  // the base NPC's source plugin filename
    };

    // One label per input, index-aligned
    [[nodiscard]] inline std::vector<std::string> BuildDisambiguatedLabels(
        const std::vector<TargetLabelInput>& a_inputs) {
        std::unordered_map<std::string, int> nameCount;
        for (const auto& in : a_inputs) {
            ++nameCount[in.name];
        }
        std::vector<std::string> out;
        out.reserve(a_inputs.size());
        for (const auto& in : a_inputs) {
            if (in.name.empty()) {
                out.push_back(in.plugin.empty() ? std::string{ "?" } : in.plugin);
                continue;
            }
            if (nameCount[in.name] > 1 && !in.plugin.empty()) {
                out.push_back(in.name + " (" + in.plugin + ")");
            } else {
                out.push_back(in.name);
            }
        }
        return out;
    }

    // The roster walk hands people back in process-list order, which is nobody's order (Trello: "make sure npcs that
    // are closest to you appear first in the order of npcs to edit dropdown")
    [[nodiscard]] inline std::vector<std::size_t> NearestFirstOrder(
        const std::vector<float>& a_distances) {
        std::vector<std::size_t> order(a_distances.size());
        for (std::size_t i = 0; i < order.size(); ++i) {
            order[i] = i;
        }
        std::stable_sort(order.begin(), order.end(),
                         [&](std::size_t a_lhs, std::size_t a_rhs) {
                             return a_distances[a_lhs] < a_distances[a_rhs];
                         });
        return order;
    }
}  // namespace OS
