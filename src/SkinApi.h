#pragma once

#include "PersistenceCodec.h"  // SkinRow

#include <cstdint>
#include <string>
#include <vector>

namespace RE {
    class Actor;
}

// The skin changer's engine half: which pack an actor wears, and the skee armour overrides that put it on their skin
namespace OS::SkinApi {
    enum class Status : std::uint8_t {
        kNotRequested,
        kNoMessaging,
        kRaceMenuAbsent,
        kNoOverride,
        kNoUpdateManager,
        kTooOld,
        kReady,
    };

    // Acquire the Override interface and the ActorUpdateManager, and register
    // the attach observer. kPostPostLoad, beside OverlayApi::Request.
    void Request();

    [[nodiscard]] Status GetStatus();
    [[nodiscard]] bool   Available();
    [[nodiscard]] const char* UnavailableKey();

    // The pack this actor wears per this mod's store, empty for the game's own
    // skin. Any thread.
    [[nodiscard]] std::string Current(RE::Actor* a_actor);

    // Put a pack on, or with an empty id take it off
    void Apply(RE::Actor* a_actor, const std::string& a_packId);

    // Put the worn pack's head files back onto a head the engine has just rebuilt
    void ReapplyHead(RE::Actor* a_actor);

    // Put the worn pack back onto the body at a settled point
    void ReapplyBody(RE::Actor* a_actor);

    // Bind one texture file into the player's face tint composite slot, on every face geometry that wears a faceGen
    // material
    bool ApplyFaceTintFile(RE::Actor* a_actor, const std::string& a_path);

    void ClearFaceTintFile(RE::Actor* a_actor);

    struct FitInfo {
        std::vector<std::string> names;
        std::string              defaultName;
        std::string              defaultPath;
        bool                     measured{ false };

        // The paths behind those names, as the slots spell them
        std::vector<std::string> paths;

        bool ownFileUnderneath{ false };
    };

    // Queue the walk for this actor
    void RequestFit(RE::Actor* a_actor);

    [[nodiscard]] FitInfo Fit(RE::Actor* a_actor);

    // ---- persistence: the 'SKIN' record ------------------------------------
    [[nodiscard]] std::vector<SkinRow> Snapshot();
    void                               Restore(std::vector<SkinRow> a_rows);
    void                               Revert();

    [[nodiscard]] std::string OpenablePath(std::string_view a_slotPath);
    [[nodiscard]] std::string RealPathOf(const std::string& a_openable,
                                         bool               a_directory = false);
}  // namespace OS::SkinApi
