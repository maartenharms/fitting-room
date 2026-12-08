#include "LookFaceTint.h"

#include "PCH.h"
#include "SkinApi.h"  // the node-override write; the pooled material is not ours to touch

#include <filesystem>
#include <string>
#include <system_error>

namespace OS::LookFaceTint {
    namespace {
        std::string g_jslot;
    }  // namespace

    void Hold(std::string a_jslot) { g_jslot = std::move(a_jslot); }

    bool Held(std::string& a_jslot) {
        if (g_jslot.empty()) {
            return false;
        }
        a_jslot = g_jslot;
        return true;
    }

    void Clear() { g_jslot.clear(); }

    std::string PathFor(const std::string& a_jslot) {
        if (a_jslot.empty()) {
            return {};
        }
        return "Textures\\CharGen\\Exported\\" + a_jslot + ".dds";
    }

    namespace {
        std::string ExportOnDisk(const std::string& a_path) {
            std::error_code ec;
            const auto      full = std::filesystem::path("Data") / a_path;
            const bool      there = std::filesystem::is_regular_file(full, ec);
            if (ec) {
                return "could not ask (" + ec.message() + ")";
            }
            if (!there) {
                return "not under Data either";
            }
            const auto size = std::filesystem::file_size(full, ec);
            return "PRESENT under Data, " + std::to_string(ec ? 0 : size) +
                   " B, so the resource system refused a file that exists";
        }
    }  // namespace

    bool Apply(RE::Actor* a_actor) {
        if (!a_actor || g_jslot.empty()) {
            return false;
        }
        const auto path = PathFor(g_jslot);
        if (path.empty()) {
            return false;
        }
        {
            RE::BSResourceNiBinaryStream stream{ path.c_str() };
            if (!stream.good()) {
                static bool s_said = false;
                if (!s_said) {
                    s_said = true;
                    spdlog::info(
                        "LookFaceTint: '{}' names no readable file, so the face is rebaked from this save's tints. "
                        "ExportOnDisk: {}",
                                 path, ExportOnDisk(path));
                }
                return false;
            }
        }
        return SkinApi::ApplyFaceTintFile(a_actor, path);
    }
}  // namespace OS::LookFaceTint
