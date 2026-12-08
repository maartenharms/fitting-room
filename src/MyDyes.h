#pragma once

#include "DyePalette.h"

#include <json/json.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The player's own dyes: one pack file, Data/FUCKs/Fitting Room/Dyes/custom.json, that DyePalette::Load already merges
// like any pack
namespace OS::MyDyes {
    // The namespace is the collision rule
    inline constexpr std::string_view kIdPrefix = "custom:";

    [[nodiscard]] std::string IdForName(std::string_view a_name);

    // One dye, in exactly the vocabulary DyePalette::DyeFromJson reads: id, name, hex always; hex2, mode, flake, gloss,
    // sheen only when the channel says them
    [[nodiscard]] Json::Value DyeToJson(const Dye& a_dye);

    [[nodiscard]] Json::Value PackToJson(const std::vector<Dye>& a_customs);

    // Replace-on-same-id, append otherwise: the schemes' save rule.
    void UpsertById(std::vector<Dye>& a_into, const Dye& a_dye);

    // Write the pack file whole. False on I/O failure.
    [[nodiscard]] bool WritePack(const std::vector<Dye>& a_customs);

    [[nodiscard]] std::optional<std::vector<Dye>> CustomsFromPackText(
        std::string_view a_text);

    [[nodiscard]] std::optional<std::vector<Dye>> LoadPack();

    // The UI's two verbs
    [[nodiscard]] bool Save(const Dye& a_dye);
    [[nodiscard]] bool Remove(std::string_view a_id);
}  // namespace OS::MyDyes
