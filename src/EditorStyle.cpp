#include "EditorStyle.h"

#include <set>

namespace OS::EditorStyle {
    void PlayUISound(const char* a_editorID) noexcept {
        try {
            auto* am = RE::BSAudioManager::GetSingleton();
            if (!am || !a_editorID) {
                return;
            }
            RE::BSSoundHandle handle;
            am->GetSoundHandleByName(handle, a_editorID, 0x10);
            if (handle.IsValid()) {
                handle.Play();
                return;
            }
            static std::set<std::string> s_reported;
            if (s_reported.insert(a_editorID).second) {
                spdlog::warn("sound: no descriptor named '{}' in this load order, so "
                             "that cue is silent.",
                             a_editorID);
            }
        } catch (...) {
        }
    }
}  // namespace OS::EditorStyle
