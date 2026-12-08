#pragma once

#include "ProfileCodec.h"

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace OS {
    // The profile library: one JSON file per named look under Data/FUCKs/Fitting Room/Profiles (through
    // BuildChannel::DataPath, so dev and release channels split exactly as BodyPresets do)
    class ProfileStore {
    public:
        static ProfileStore& GetSingleton();

        explicit ProfileStore(std::filesystem::path a_root);

        // One loaded file: the profile, where it lives, whether a rewrite is allowed, and the block drops its parse
        // produced (the caller logs them once; the store stays silent like BodyPresetStore)
        struct Entry {
            ProfileCodec::Profile    profile;
            std::filesystem::path    file;
            bool                     rewritable{ true };
            std::vector<std::string> dropped;
        };

        void Load();
        [[nodiscard]] std::vector<Entry> Snapshot() const;
        [[nodiscard]] std::optional<Entry> Find(std::string_view a_name) const;
        [[nodiscard]] std::size_t RejectedCount() const;
        [[nodiscard]] bool NameAvailable(std::string_view a_name,
                                         std::string_view a_exceptName = {}) const;

        // Save writes a new file for a new name and atomically replaces the existing file for a known one
        [[nodiscard]] bool Save(const ProfileCodec::Profile& a_profile,
                                std::string& a_error);

        // A rename rewrites the file under the new name and removes the old one
        [[nodiscard]] bool Rename(std::string_view a_name,
                                  std::string_view a_newName,
                                  std::string& a_error);

        [[nodiscard]] bool Delete(std::string_view a_name, std::string& a_error,
                                  std::string* a_capturedJslot = nullptr);

    private:
        [[nodiscard]] std::filesystem::path NewPathFor(
            const std::string& a_name) const;

        std::filesystem::path root_;
        mutable std::mutex    lock_;
        std::vector<Entry>    entries_;
        std::size_t           rejected_{ 0 };
    };
}  // namespace OS
