#pragma once

#include <filesystem>
#include <string>

// The runtime half of the sculpt check
namespace OS::SculptWitness {
    // The look a face apply is about to load
    void Expect(const std::string& a_jslot, const std::filesystem::path& a_file);

    // A load brings its own face, which no look here describes.
    void NoteLoadBoundary();

    void ExpectAfterLoad(const std::string& a_jslot);

    // The head as the engine's morph worker left it, before skee's half
    void Snapshot(RE::NiNode* a_faceNode);

    void Report(const char* a_where, bool a_quiet = false);

    // Reports over the 15 s after a load, as skee lays a loaded head's morphs on in place, about 0.4 s after the build
    // and through no hook of ours, so only a check on a timer sees it land
    void ArmAfterLoadChecks();
}  // namespace OS::SculptWitness
