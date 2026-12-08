#include "NifModelLoader.h"

#include "VersionCheck.h"  // IdOk - membership, not "REL gave me an address"

#include "NifStreamTeardown.h"  // the teardown rule, pinned where tests read it

#include <Windows.h>  // the SEH vocabulary; nothing else here includes it

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <memory>

namespace OS::NifModelLoader {
    namespace {
        constexpr REL::RelocationID kNiStreamCtor{ 68971, 70324 };
        constexpr REL::RelocationID kBSStreamDtor{ 13007, 13169 };

        using NiStreamCtor = RE::NiStream* (*)(RE::NiStream*);
        using BSStreamDtor = void (*)(RE::NiStream*);

        constexpr std::size_t  kStreamStorageSize = 0x638;
        constexpr std::size_t  kGuardSize         = 64;
        constexpr std::uint8_t kGuardByte         = 0xFD;

        std::atomic<bool> g_latched{ false };

        bool IdsOk() {
            static const bool ok = [] {
                const bool ctor = OS::VersionCheck::IdOk(kNiStreamCtor);
                const bool dtor = OS::VersionCheck::IdOk(kBSStreamDtor);
                if (!ctor || !dtor) {
                    spdlog::error(
                        "NifModelLoader: NiStream ctor id ok={} / BSStream dtor id ok={}, so the preview grid renders "
                        "no thumbnails",
                        ctor, dtor);
                }
                return ctor && dtor;
            }();
            return ok;
        }

        // MSVC forbids __try in a function with unwinding, so this holds no
        // C++ objects. A NIF is third-party bytes and Load1 walks them.
        __declspec(noinline) bool SafeLoad(RE::NiStream* a_stream,
                                           RE::NiBinaryStream* a_binary,
                                           std::uint32_t& a_code) {
            a_code = 0;
            __try {
                return a_stream->Load1(a_binary);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                a_code = static_cast<std::uint32_t>(GetExceptionCode());
                return false;
            }
        }

        class StreamHolder {
        public:
            StreamHolder(NiStreamCtor a_ctor, BSStreamDtor a_dtor, std::uintptr_t a_vtable)
                : dtor_(a_dtor) {
                if (!a_ctor || !a_dtor || a_vtable == 0) {
                    return;
                }
                storage_ = std::make_unique<std::uint8_t[]>(kStreamStorageSize + kGuardSize);
                std::memset(storage_.get(), 0, kStreamStorageSize);
                std::memset(storage_.get() + kStreamStorageSize, kGuardByte, kGuardSize);
                stream_ = reinterpret_cast<RE::NiStream*>(storage_.get());
                a_ctor(stream_);
                // The ctor installed NiStream's vtable; this object is a
                // BSStream by size and by contract, so it gets BSStream's.
                *reinterpret_cast<std::uintptr_t*>(storage_.get()) = a_vtable;
                valid_ = true;
            }

            ~StreamHolder() {
                if (!valid_) {
                    return;
                }
                const auto* guard = storage_.get() + kStreamStorageSize;
                for (std::size_t i = 0; i < kGuardSize; ++i) {
                    if (guard[i] != kGuardByte) {
                        g_latched.store(true, std::memory_order_release);
                        spdlog::error(
                            "NifModelLoader: guard byte {} overwritten behind the stream, so previews are off for "
                            "this session",
                            i);
                        break;
                    }
                }
                stream_->iStr = nullptr;
                stream_->oStr = nullptr;
                if (NifStreamTeardown::For(parse_) ==
                    NifStreamTeardown::Teardown::kAbandon) {
                    static_cast<void>(storage_.release());
                    return;
                }
                dtor_(stream_);
            }

            StreamHolder(const StreamHolder&)            = delete;
            StreamHolder& operator=(const StreamHolder&) = delete;

            [[nodiscard]] bool Valid() const { return valid_; }

            [[nodiscard]] bool Load(const std::string& a_path, std::uint32_t& a_code) {
                if (!valid_) {
                    return false;
                }
                RE::BSResourceNiBinaryStream file(a_path.c_str());
                if (!file.good()) {
                    parse_ = NifStreamTeardown::Parse::kRefused;
                    return false;
                }
                const bool ok = SafeLoad(stream_, &file, a_code);
                parse_ = a_code != 0 ? NifStreamTeardown::Parse::kFaulted
                         : ok        ? NifStreamTeardown::Parse::kLoaded
                                     : NifStreamTeardown::Parse::kRefused;
                return ok;
            }

            [[nodiscard]] RE::NiNode* Root() const {
                if (!valid_) {
                    return nullptr;
                }
                for (auto& object : stream_->topObjects) {
                    if (object) {
                        if (auto* node = object->AsNode()) {
                            return node;
                        }
                    }
                }
                return nullptr;
            }

        private:
            std::unique_ptr<std::uint8_t[]> storage_;
            RE::NiStream*                   stream_{ nullptr };
            BSStreamDtor                    dtor_{ nullptr };
            bool                            valid_{ false };
            NifStreamTeardown::Parse        parse_{ NifStreamTeardown::Parse::kNotRun };
        };

        std::string NormalizeDataPath(std::string a_path) {
            std::replace(a_path.begin(), a_path.end(), '/', '\\');
            if (a_path.size() >= 5) {
                std::string prefix = a_path.substr(0, 5);
                std::transform(prefix.begin(), prefix.end(), prefix.begin(),
                               [](unsigned char a_c) {
                                   return static_cast<char>(std::tolower(a_c));
                               });
                if (prefix == "data\\") {
                    a_path = a_path.substr(5);
                }
            }
            return a_path;
        }

        // A form's model path is authored without the meshes prefix and
        // sometimes with a data one; BSResource wants "meshes\\...".
        std::string NormalizeMeshPath(std::string a_path) {
            a_path = NormalizeDataPath(std::move(a_path));
            std::string lowered = a_path;
            std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                           [](unsigned char a_c) {
                               return static_cast<char>(std::tolower(a_c));
                           });
            if (!lowered.empty() && lowered.rfind("meshes\\", 0) != 0) {
                a_path = "meshes\\" + a_path;
            }
            return a_path;
        }
    }  // namespace

    namespace {
        // Both entry points, differing only in how the path was rooted.
        RE::NiPointer<RE::NiNode> LoadNormalized(const std::string& a_modelPath,
                                                 bool a_meshRelative) {
        if (g_latched.load(std::memory_order_acquire) || !IdsOk() ||
            a_modelPath.empty()) {
            return {};
        }

        // Resolved once, after the IdOk gate: .address() on an absent id is
        // exactly the silent-neighbour call the gate exists to prevent.
        static const auto ctor =
            reinterpret_cast<NiStreamCtor>(kNiStreamCtor.address());
        static const auto dtor =
            reinterpret_cast<BSStreamDtor>(kBSStreamDtor.address());
        static const auto vtable = REL::Relocation<std::uintptr_t>{
            RE::VTABLE_BSStream[0]
        }.address();

        const auto path = a_meshRelative ? NormalizeMeshPath(a_modelPath)
                                         : NormalizeDataPath(a_modelPath);

        StreamHolder stream(ctor, dtor, vtable);
        if (!stream.Valid()) {
            return {};
        }
        std::uint32_t code = 0;
        if (!stream.Load(path, code)) {
            if (code != 0) {
                spdlog::warn(
                    "NifModelLoader: SEH 0x{:08X} loading '{}', so the stream is abandoned and the card keeps its "
                    "placeholder",
                             code, path);
            } else {
                spdlog::warn("NifModelLoader: could not load '{}'.", path);
            }
            return {};
        }
        auto* root = stream.Root();
        if (!root) {
            spdlog::warn("NifModelLoader: '{}' loaded without a root node.", path);
            return {};
        }
        // The NiPointer takes its reference before StreamHolder's dtor runs,
        // which is what keeps the tree alive when the stream goes away.
        return RE::NiPointer<RE::NiNode>(root);
        }
    }  // namespace

    RE::NiPointer<RE::NiNode> Load(const std::string& a_modelPath) {
        return LoadNormalized(a_modelPath, true);
    }

    RE::NiPointer<RE::NiNode> LoadDataRelative(const std::string& a_dataPath) {
        return LoadNormalized(a_dataPath, false);
    }

    bool Latched() {
        return g_latched.load(std::memory_order_acquire);
    }
}  // namespace OS::NifModelLoader
