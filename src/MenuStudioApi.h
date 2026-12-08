#pragma once

namespace RE {
    class Actor;
}

namespace OS::MenuStudioApi {
    // Thin client for Menu Studio's public C ABI (MenuStudio_* exports, API version 1)

    // Is Menu Studio present and answering at a version we understand?
    [[nodiscard]] bool Available();

    // Ask Menu Studio to keep this actor in the shot
    bool SetFramedCompanion(RE::Actor* a_actor);

    void SetFramedCompanionDeferred(RE::ActorHandle a_actor);

    // Has a declutter sweep run since the last successful set?
    [[nodiscard]] bool TookEffect();

    [[nodiscard]] bool CanBeFramed(RE::Actor* a_actor);

    // ---- Menu Studio's appearance button ---------------------------------
    void SetActionVisible(const char* a_id, bool a_visible);

    // Where a strip button was last drawn, false when Menu Studio hasn't drawn it lately
    // min x, min y, max x, max y
    [[nodiscard]] bool ActionRect(const char* a_id, float (&a_out)[4]);

    // Fill a button's background to show how full a resource is, 0 to 1
    bool SetActionMeter(const char* a_id, float a_fraction);

    // The character editor through Menu Studio, which closes the menus first and keeps it to the face unless the player
    // set the full editor
    bool OpenCharacterEditor();

    // Leave a button on the strip but refuse it, with a_reason shown on hover in place of its label
    void SetActionEnabled(const char* a_id, bool a_enabled, const char* a_reason);

    // Ask Menu Studio's owner-scoped ledger to keep the floating inventory item preview hidden
    [[nodiscard]] bool SetItemPreviewSuppressed(bool a_suppressed);
}  // namespace OS::MenuStudioApi
