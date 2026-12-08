#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace OS {
    // One character's dye progression: the colours they have earned, the charge in their Seamstone, and the deeds we
    // count ourselves
    class DyeUnlockSet {
    public:
        [[nodiscard]] bool        Add(std::string_view a_id);
        [[nodiscard]] bool        Has(std::string_view a_id) const;
        [[nodiscard]] std::size_t Size() const;

        [[nodiscard]] std::set<std::string> Ids() const;

        [[nodiscard]] std::uint32_t Charge() const;
        void                        SetCharge(std::uint32_t a_charge);
        // Saturates at a_cap rather than wrapping, and never decreases
        [[nodiscard]] std::uint32_t AddCharge(std::uint32_t a_amount,
                                              std::uint32_t a_cap);
        // What that same AddCharge would apply, without applying it
        [[nodiscard]] std::uint32_t ChargeRoomFor(std::uint32_t a_amount,
                                                  std::uint32_t a_cap) const;
        // False and no change when there is not enough. Never underflows.
        [[nodiscard]] bool          SpendCharge(std::uint32_t a_amount);

        [[nodiscard]] std::uint32_t Deed(std::string_view a_name) const;
        void                        BumpDeed(std::string_view a_name,
                                             std::uint32_t    a_by);

        void Clear();

        // Wire: u32 unlock count, each id as u32 length + bytes; u32 charge;
        // u32 deed count, each as u32 name length + bytes + u32 value.
        [[nodiscard]] std::vector<std::byte> Encode() const;
        // All or nothing. On false this object is untouched, so a refused
        // record cannot leave a character holding half of someone else's.
        [[nodiscard]] bool Decode(std::span<const std::byte> a_bytes,
                                  std::uint32_t              a_version);

    private:
        std::set<std::string>                 ids_;
        std::map<std::string, std::uint32_t>  deeds_;
        std::uint32_t                         charge_{ 0 };
    };

    inline constexpr std::uint32_t kDyeUnlockVersion = 1;

    // Whether a record of version a_record may be read by a build whose current version is a_current
    [[nodiscard]] constexpr bool DyeVersionLoadable(std::uint32_t a_record,
                                                    std::uint32_t a_current) {
        return a_record != 0 && a_record <= a_current;
    }

    static_assert(DyeVersionLoadable(1, 2),
                  "a v1 record must still load under a v2 build, or bumping "
                  "the version silently destroys every player's charge and "
                  "deeds");
    static_assert(DyeVersionLoadable(1, 1));
    static_assert(!DyeVersionLoadable(2, 1),
                  "a record from a newer build is refused");
    static_assert(!DyeVersionLoadable(0, 1), "0 was never written");

    inline constexpr const char* kDeedChannelsDyed = "channelsDyed";

    // The live set for the current character, behind a lock
    namespace DyeUnlocks {
        // Main thread only: the co-save callbacks and the promotion pass
        void With(const std::function<void(DyeUnlockSet&)>& a_fn);

        [[nodiscard]] DyeUnlockSet Snapshot();

        [[nodiscard]] std::uint32_t CurrentCharge();

        // ---- which unlocked colours the player has actually looked at ------
        [[nodiscard]] bool Acknowledged(std::string_view a_id);
        void               Acknowledge(std::string_view a_id);

        // The baseline, and without it a save with a hundred earned colours opens with a hundred gold corners
        [[nodiscard]] std::size_t TakeAckBaselineIfOwed();

        [[nodiscard]] std::vector<std::byte> EncodeAcked();
        [[nodiscard]] bool DecodeAcked(std::span<const std::byte> a_bytes,
                                       std::uint32_t              a_version);
        // Per-save, so the revert callback clears it with everything else.
        void ClearAcked();
    }  // namespace DyeUnlocks
}  // namespace OS
