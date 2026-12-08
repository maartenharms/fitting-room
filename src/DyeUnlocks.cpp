#include "DyeUnlocks.h"

#include "Persistence.h"

#include <algorithm>
#include <limits>
#include <mutex>
#include <utility>

namespace OS {
    namespace {
        constexpr std::uint32_t kMaxUnlocks = 2048;
        constexpr std::uint32_t kMaxDeeds   = 64;     // one today
        constexpr std::uint32_t kMaxStrLen  = 256;    // ids run about 28

        static_assert(4ull + std::uint64_t{ kMaxUnlocks } * (4ull + kMaxStrLen) + 4ull +
                              4ull + std::uint64_t{ kMaxDeeds } * (8ull + kMaxStrLen) <=
                          Persistence::kMaxRecordBytes,
                      "DyeUnlockSet's caps let it encode more bytes than one co-save "
                      "record may carry, so WriteRecord would refuse the record and SKSE "
                      "would rebuild the co-save without it: the charge and the deeds "
                      "have no second source and would be gone. Lower a cap here. Do NOT "
                      "raise kMaxRecordBytes, which guards every other record too.");

        void AppendU32(std::vector<std::byte>& a_out, std::uint32_t a_v) {
            for (int i = 0; i < 4; ++i) {
                a_out.push_back(static_cast<std::byte>((a_v >> (i * 8)) & 0xFF));
            }
        }

        void AppendString(std::vector<std::byte>& a_out, const std::string& a_s) {
            AppendU32(a_out, static_cast<std::uint32_t>(a_s.size()));
            for (const char c : a_s) {
                a_out.push_back(static_cast<std::byte>(c));
            }
        }

        bool ReadU32(std::span<const std::byte>& a_in, std::uint32_t& a_out) {
            if (a_in.size() < 4) {
                return false;
            }
            a_out = 0;
            for (int i = 0; i < 4; ++i) {
                a_out |= static_cast<std::uint32_t>(a_in[i]) << (i * 8);
            }
            a_in = a_in.subspan(4);
            return true;
        }

        bool ReadString(std::span<const std::byte>& a_in, std::string& a_out) {
            std::uint32_t len = 0;
            if (!ReadU32(a_in, len) || len == 0 || len > kMaxStrLen ||
                a_in.size() < len) {
                return false;
            }
            a_out.assign(reinterpret_cast<const char*>(a_in.data()), len);
            a_in = a_in.subspan(len);
            return true;
        }
    }  // namespace

    bool DyeUnlockSet::Add(std::string_view a_id) {
        if (a_id.empty() || a_id.size() > kMaxStrLen) {
            return false;
        }
        if (!ids_.contains(std::string(a_id)) && ids_.size() >= kMaxUnlocks) {
            return false;
        }
        ids_.emplace(a_id);
        return true;
    }

    bool DyeUnlockSet::Has(std::string_view a_id) const {
        return ids_.find(std::string(a_id)) != ids_.end();
    }

    std::size_t DyeUnlockSet::Size() const { return ids_.size(); }

    std::set<std::string> DyeUnlockSet::Ids() const { return ids_; }

    std::uint32_t DyeUnlockSet::Charge() const { return charge_; }

    void DyeUnlockSet::SetCharge(std::uint32_t a_charge) { charge_ = a_charge; }

    std::uint32_t DyeUnlockSet::ChargeRoomFor(std::uint32_t a_amount,
                                              std::uint32_t a_cap) const {
        if (charge_ >= a_cap) {
            return 0;
        }
        // Saturating, and the clamp is on the sum computed in 64 bits so a
        // charge already near the top of a u32 cannot wrap before it is capped.
        const auto sum = static_cast<std::uint64_t>(charge_) + a_amount;
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(sum, a_cap)) - charge_;
    }

    std::uint32_t DyeUnlockSet::AddCharge(std::uint32_t a_amount,
                                          std::uint32_t a_cap) {
        // The whole rule lives in ChargeRoomFor so the preview a recharge shows
        // and the write it then performs cannot disagree.
        const auto applied = ChargeRoomFor(a_amount, a_cap);
        charge_ += applied;
        return applied;
    }

    bool DyeUnlockSet::SpendCharge(std::uint32_t a_amount) {
        if (charge_ < a_amount) {
            return false;
        }
        charge_ -= a_amount;
        return true;
    }

    std::uint32_t DyeUnlockSet::Deed(std::string_view a_name) const {
        const auto it = deeds_.find(std::string(a_name));
        return it == deeds_.end() ? 0u : it->second;
    }

    void DyeUnlockSet::BumpDeed(std::string_view a_name, std::uint32_t a_by) {
        if (a_name.empty() || a_name.size() > kMaxStrLen) {
            return;
        }
        if (!deeds_.contains(std::string(a_name)) && deeds_.size() >= kMaxDeeds) {
            return;
        }
        auto&      slot = deeds_[std::string(a_name)];
        const auto sum  = static_cast<std::uint64_t>(slot) + a_by;
        slot            = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(sum, std::numeric_limits<std::uint32_t>::max()));
    }

    void DyeUnlockSet::Clear() {
        ids_.clear();
        deeds_.clear();
        charge_ = 0;
    }

    std::vector<std::byte> DyeUnlockSet::Encode() const {
        std::vector<std::byte> out;
        AppendU32(out, static_cast<std::uint32_t>(ids_.size()));
        for (const auto& id : ids_) {
            AppendString(out, id);
        }
        AppendU32(out, charge_);
        AppendU32(out, static_cast<std::uint32_t>(deeds_.size()));
        for (const auto& [name, value] : deeds_) {
            AppendString(out, name);
            AppendU32(out, value);
        }
        return out;
    }

    bool DyeUnlockSet::Decode(std::span<const std::byte> a_bytes,
                              std::uint32_t              a_version) {
        if (!DyeVersionLoadable(a_version, kDyeUnlockVersion)) {
            return false;
        }
        std::uint32_t count = 0;
        if (!ReadU32(a_bytes, count) || count > kMaxUnlocks) {
            return false;
        }
        std::set<std::string> loadedIds;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::string id;
            if (!ReadString(a_bytes, id)) {
                return false;
            }
            // Kept whether or not any installed dye claims this id.
            loadedIds.insert(std::move(id));
        }

        std::uint32_t loadedCharge = 0;
        if (!ReadU32(a_bytes, loadedCharge)) {
            return false;
        }

        std::uint32_t deedCount = 0;
        if (!ReadU32(a_bytes, deedCount) || deedCount > kMaxDeeds) {
            return false;
        }
        std::map<std::string, std::uint32_t> loadedDeeds;
        for (std::uint32_t i = 0; i < deedCount; ++i) {
            std::string   name;
            std::uint32_t value = 0;
            if (!ReadString(a_bytes, name) || !ReadU32(a_bytes, value)) {
                return false;
            }
            // A name twice is a corrupt record, not a merge. emplace would keep
            // the first silently and leave deedCount disagreeing with the map.
            if (!loadedDeeds.emplace(std::move(name), value).second) {
                return false;
            }
        }

        if (!a_bytes.empty()) {
            return false;
        }

        ids_    = std::move(loadedIds);
        deeds_  = std::move(loadedDeeds);
        charge_ = loadedCharge;
        return true;
    }

    namespace DyeUnlocks {
        namespace {
            std::mutex   g_lock;
            DyeUnlockSet g_set;
            std::set<std::string> g_acked;
            bool                  g_ackBaselineOwed = true;
        }  // namespace

        void With(const std::function<void(DyeUnlockSet&)>& a_fn) {
            if (!a_fn) {
                return;
            }
            std::scoped_lock l(g_lock);
            a_fn(g_set);
        }

        DyeUnlockSet Snapshot() {
            std::scoped_lock l(g_lock);
            return g_set;
        }

        std::uint32_t CurrentCharge() {
            std::scoped_lock l(g_lock);
            return g_set.Charge();
        }

        bool Acknowledged(std::string_view a_id) {
            std::scoped_lock l(g_lock);
            return g_acked.contains(std::string(a_id));
        }

        void Acknowledge(std::string_view a_id) {
            if (a_id.empty() || a_id.size() > kMaxStrLen) {
                return;  // Add's own invariants; an id it would refuse cannot be seen
            }
            std::scoped_lock l(g_lock);
            if (g_set.Has(a_id)) {
                g_acked.insert(std::string(a_id));
            }
        }

        std::size_t TakeAckBaselineIfOwed() {
            std::size_t      adopted = 0;
            std::scoped_lock l(g_lock);
            if (!g_ackBaselineOwed) {
                return 0;
            }
            g_ackBaselineOwed = false;
            for (const auto& id : g_set.Ids()) {
                if (g_acked.insert(id).second) {
                    ++adopted;
                }
            }
            return adopted;
        }

        std::vector<std::byte> EncodeAcked() {
            std::scoped_lock       l(g_lock);
            std::vector<std::byte> out;
            AppendU32(out, static_cast<std::uint32_t>(g_acked.size()));
            for (const auto& id : g_acked) {
                AppendString(out, id);
            }
            return out;
        }

        bool DecodeAcked(std::span<const std::byte> a_bytes, std::uint32_t a_version) {
            if (!DyeVersionLoadable(a_version, kDyeUnlockVersion)) {
                return false;
            }
            std::uint32_t count = 0;
            if (!ReadU32(a_bytes, count) || count > kMaxUnlocks) {
                return false;
            }
            std::set<std::string> loaded;
            for (std::uint32_t i = 0; i < count; ++i) {
                std::string id;
                if (!ReadString(a_bytes, id)) {
                    return false;  // truncated: refuse the whole record
                }
                loaded.insert(std::move(id));
            }
            if (!a_bytes.empty()) {
                return false;  // trailing garbage
            }
            std::scoped_lock l(g_lock);
            g_acked = std::move(loaded);
            g_ackBaselineOwed = false;
            return true;
        }

        void ClearAcked() {
            std::scoped_lock l(g_lock);
            g_acked.clear();
            g_ackBaselineOwed = true;
        }
    }  // namespace DyeUnlocks
}  // namespace OS
