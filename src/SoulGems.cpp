#include "SoulGems.h"
#include "FUCK/FUCK_API.h"  // DisplayName's wording

#include <array>

namespace OS::SoulGems {
    namespace {
        constexpr RE::FormID kAzurasStar = 0x00063B27;
        constexpr RE::FormID kBlackStar  = 0x00063B29;

        static_assert(static_cast<int>(RE::SOUL_LEVEL::kNone) ==
                      static_cast<int>(SeamstoneCharge::SoulSize::kNone));
        static_assert(static_cast<int>(RE::SOUL_LEVEL::kPetty) ==
                      static_cast<int>(SeamstoneCharge::SoulSize::kPetty));
        static_assert(static_cast<int>(RE::SOUL_LEVEL::kLesser) ==
                      static_cast<int>(SeamstoneCharge::SoulSize::kLesser));
        static_assert(static_cast<int>(RE::SOUL_LEVEL::kCommon) ==
                      static_cast<int>(SeamstoneCharge::SoulSize::kCommon));
        static_assert(static_cast<int>(RE::SOUL_LEVEL::kGreater) ==
                      static_cast<int>(SeamstoneCharge::SoulSize::kGreater));
        static_assert(static_cast<int>(RE::SOUL_LEVEL::kGrand) ==
                      static_cast<int>(SeamstoneCharge::SoulSize::kGrand));

        [[nodiscard]] SeamstoneCharge::SoulSize Ours(RE::SOUL_LEVEL a_lvl) {
            const auto raw = static_cast<int>(a_lvl);
            if (raw <= static_cast<int>(RE::SOUL_LEVEL::kNone) ||
                raw > static_cast<int>(RE::SOUL_LEVEL::kGrand)) {
                return SeamstoneCharge::SoulSize::kNone;
            }
            return static_cast<SeamstoneCharge::SoulSize>(raw);
        }

        // A gem form we will never touch, whatever it holds.
        [[nodiscard]] bool Excluded(const RE::TESBoundObject* a_obj) {
            const auto id = a_obj->GetFormID();
            return id == kAzurasStar || id == kBlackStar;
        }

        [[nodiscard]] bool QuestHeld(const RE::ExtraDataList* a_list) {
            return a_list && a_list->HasType<RE::ExtraAliasInstanceArray>();
        }

        template <class F>
        void ForEachStack(RE::TESBoundObject* a_obj, std::int32_t a_total,
                          RE::InventoryEntryData* a_entry, F&& a_fn) {
            const auto baseSoul = a_obj->Is(RE::FormType::SoulGem)
                                      ? static_cast<RE::TESSoulGem*>(a_obj)->GetContainedSoul()
                                      : RE::SOUL_LEVEL::kNone;

            std::int32_t accountedFor = 0;
            if (a_entry && a_entry->extraLists) {
                for (auto* xList : *a_entry->extraLists) {
                    if (!xList) {
                        continue;
                    }
                    const auto n = xList->GetCount();
                    accountedFor += n;
                    if (n <= 0 || QuestHeld(xList)) {
                        continue;
                    }
                    const auto lvl = xList->GetSoulLevel() > RE::SOUL_LEVEL::kNone
                                         ? xList->GetSoulLevel()
                                         : baseSoul;
                    a_fn(lvl, static_cast<std::uint32_t>(n), xList);
                }
            }

            const auto remainder = a_total - accountedFor;
            if (remainder > 0 && baseSoul > RE::SOUL_LEVEL::kNone) {
                a_fn(baseSoul, static_cast<std::uint32_t>(remainder),
                     static_cast<RE::ExtraDataList*>(nullptr));
            }
        }
    }  // namespace

    const char* Name(SeamstoneCharge::SoulSize a_size) {
        switch (a_size) {
            case SeamstoneCharge::SoulSize::kNone:
                return "Empty";
            case SeamstoneCharge::SoulSize::kPetty:
                return "Petty";
            case SeamstoneCharge::SoulSize::kLesser:
                return "Lesser";
            case SeamstoneCharge::SoulSize::kCommon:
                return "Common";
            case SeamstoneCharge::SoulSize::kGreater:
                return "Greater";
            case SeamstoneCharge::SoulSize::kGrand:
                return "Grand";
        }
        return "Empty";
    }

    const char* DisplayName(SeamstoneCharge::SoulSize a_size) {
        switch (a_size) {
            case SeamstoneCharge::SoulSize::kPetty:   return "$MFR_SoulPetty"_T;
            case SeamstoneCharge::SoulSize::kLesser:  return "$MFR_SoulLesser"_T;
            case SeamstoneCharge::SoulSize::kCommon:  return "$MFR_SoulCommon"_T;
            case SeamstoneCharge::SoulSize::kGreater: return "$MFR_SoulGreater"_T;
            case SeamstoneCharge::SoulSize::kGrand:   return "$MFR_SoulGrand"_T;
            case SeamstoneCharge::SoulSize::kNone:    break;
        }
        return "$MFR_SoulEmpty"_T;
    }

    std::vector<Held> Available() {
        std::vector<Held> out;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return out;
        }

        std::array<std::uint32_t,
                   static_cast<std::size_t>(SeamstoneCharge::SoulSize::kGrand) + 1>
            counts{};

        const auto inv = player->GetInventory([](RE::TESBoundObject& a_o) {
            return a_o.Is(RE::FormType::SoulGem);
        });
        for (const auto& [obj, data] : inv) {
            if (!obj || data.first <= 0 || Excluded(obj)) {
                continue;
            }
            ForEachStack(obj, data.first, data.second.get(),
                         [&](RE::SOUL_LEVEL a_lvl, std::uint32_t a_n,
                             RE::ExtraDataList*) {
                             const auto size = Ours(a_lvl);
                             if (size == SeamstoneCharge::SoulSize::kNone) {
                                 return;
                             }
                             counts[static_cast<std::size_t>(size)] += a_n;
                         });
        }

        for (auto i = static_cast<int>(SeamstoneCharge::SoulSize::kGrand);
             i >= static_cast<int>(SeamstoneCharge::SoulSize::kPetty); --i) {
            const auto n = counts[static_cast<std::size_t>(i)];
            if (n > 0) {
                out.push_back({ static_cast<SeamstoneCharge::SoulSize>(i), n });
            }
        }
        return out;
    }

    bool ConsumeOne(SeamstoneCharge::SoulSize a_size) {
        if (a_size == SeamstoneCharge::SoulSize::kNone) {
            return false;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return false;
        }

        const auto inv = player->GetInventory([](RE::TESBoundObject& a_o) {
            return a_o.Is(RE::FormType::SoulGem);
        });
        for (const auto& [obj, data] : inv) {
            if (!obj || data.first <= 0 || Excluded(obj)) {
                continue;
            }
            RE::ExtraDataList* target = nullptr;
            bool               found  = false;
            ForEachStack(obj, data.first, data.second.get(),
                         [&](RE::SOUL_LEVEL a_lvl, std::uint32_t, RE::ExtraDataList* a_list) {
                             if (!found && Ours(a_lvl) == a_size) {
                                 target = a_list;
                                 found  = true;
                             }
                         });
            if (!found) {
                continue;
            }
            player->RemoveItem(obj, 1, RE::ITEM_REMOVE_REASON::kRemove, target, nullptr);
            spdlog::info("Seamstone: consumed one {} soul gem.", Name(a_size));
            return true;
        }
        spdlog::warn("Seamstone: asked to consume a {} soul gem and found none.",
                     Name(a_size));
        return false;
    }
}  // namespace OS::SoulGems
