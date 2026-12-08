// Pure-logic tests for Outfit / SlotMask / EditHistory / FavoriteSet.
// No engine, no RE:: types.
#include "ColorSnap.h"
#include "Favorites.h"
#include "FooterNotice.h"
#include "Outfit.h"
#include "OutfitTabs.h"
#include "PresetPreviewPolicy.h"
#include "SlotClaims.h"
#include "SlotMask.h"

#include <array>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

int main() {
    using namespace OS;

    {  // Export feedback is bounded text, never an unbounded filesystem path.
        CHECK(FooterNotice::ExportResult(
                  "Data/FUCKs/Fitting Room/Exports/"
                  "Magedali White - Purple Royal.json",
                  "Exported",
                  "Export failed")
                  == "Exported");
        CHECK(FooterNotice::ExportResult("", "Exported", "Export failed") ==
              "Export failed");
    }

    {  // slot <-> bit mapping
        CHECK(BitForEditorSlot(30) == 0);
        CHECK(BitForEditorSlot(32) == 2);
        CHECK(BitForEditorSlot(46) == 16);
        CHECK(MaskForEditorSlot(32) == (1u << 2));
        CHECK(IsBodySkinBit(BitForEditorSlot(32)));
        CHECK(IsBodySkinBit(BitForEditorSlot(33)));
        CHECK(IsBodySkinBit(BitForEditorSlot(37)));
        CHECK(!IsBodySkinBit(BitForEditorSlot(31)));
        CHECK(IsHeadPartBit(BitForEditorSlot(30)));
        CHECK(IsHeadPartBit(BitForEditorSlot(31)));
        CHECK(!IsHeadPartBit(BitForEditorSlot(42)));
        CHECK(!IsHeadPartBit(BitForEditorSlot(32)));
    }

    {  // RenderedWornMask, reduced. Both inputs now come from the render pass,
       // so there is nothing left to guess and no `displaced` parameter.
        const auto head = MaskForEditorSlot(30);
        const auto hair = MaskForEditorSlot(31);
        const auto body = MaskForEditorSlot(32);

        // Nothing staged: the mask passes through.
        CHECK(RenderedWornMask(head | hair, 0, 0) == (head | hair));

        CHECK(RenderedWornMask(head | hair, /*hidden*/ head | hair,
                               /*styled*/ hair) == hair);

        // A style that covers the head keeps it culled - correct for a
        // full-face look.
        CHECK(RenderedWornMask(head | hair, head | hair, head | hair) == (head | hair));

        // Hiding a multi-slot helmet returns the head and the hair.
        CHECK(RenderedWornMask(head | hair, head | hair, 0) == 0u);

        CHECK(RenderedWornMask(body, 0, hair) == (body | hair));
    }

    {
        int skinHeadArma{}, spellKnightArma{}, spellKnightBeastArma{};
        int hoodArma{}, cuirassArma{}, netchArma{};

        std::array<int*, 32> staged{};

        {  // The Spell Knight case that settled the coverage rule. The ARMO
           // declares 30/31/42/43; only the race-valid armature stages, and only
           // onto slot 30. ApplyArmorAddon returned false and it rendered.
            staged.fill(nullptr);
            staged[BitForEditorSlot(30)] = &spellKnightArma;
            int* const own[]             = { &spellKnightArma, &spellKnightBeastArma };
            const auto measured =
                StagedCoverageOf<int*>(staged.data(), 32, own, 2);
            // Slot 30 claimed, so 24220 culls the head under the helmet.
            CHECK(measured == MaskForEditorSlot(30));
            // And not the three slots the ARMO merely declares.
            CHECK((measured & MaskForEditorSlot(31)) == 0);
            CHECK((measured & MaskForEditorSlot(42)) == 0);
        }

        {  // The race-skin trap. On a bare character the skin's own armature
            staged.fill(nullptr);
            staged[BitForEditorSlot(30)] = &skinHeadArma;
            int* const own[]             = { &spellKnightArma };
            CHECK(StagedCoverageOf<int*>(staged.data(), 32, own, 1) == 0u);
        }

        {  // 'Boiled Netch Leather Helmet': genuinely staged nothing, so
           // it owns no slot, and the measurement refuses it: one rule, both
           // directions.
            staged.fill(nullptr);
            int* const own[] = { &netchArma };
            CHECK(StagedCoverageOf<int*>(staged.data(), 32, own, 1) == 0u);
        }

        {  // The open hood. Declares 30+31, armature covers only 31. Claiming
           // the declared mask would set slot 30 and cull the whole head; the
           // measurement claims hair and leaves the face alone.
            staged.fill(nullptr);
            staged[BitForEditorSlot(31)] = &hoodArma;
            int* const own[]             = { &hoodArma };
            const auto measured = StagedCoverageOf<int*>(staged.data(), 32, own, 1);
            CHECK(measured == MaskForEditorSlot(31));
            CHECK((measured & MaskForEditorSlot(30)) == 0);  // face survives
        }

        {
           // forearms claims both, which is what the honesty restore needs.
            staged.fill(nullptr);
            staged[BitForEditorSlot(32)] = &cuirassArma;
            staged[BitForEditorSlot(34)] = &cuirassArma;
            int* const own[]             = { &cuirassArma };
            CHECK(StagedCoverageOf<int*>(staged.data(), 32, own, 1) ==
                  (MaskForEditorSlot(32) | MaskForEditorSlot(34)));
        }

        {  // Degenerate inputs never claim anything: null armature entries, an
           // empty armature list, and null arrays.
            staged.fill(nullptr);
            staged[BitForEditorSlot(30)] = &spellKnightArma;
            int* const withNull[]        = { nullptr, &spellKnightArma };
            CHECK(StagedCoverageOf<int*>(staged.data(), 32, withNull, 2) ==
                  MaskForEditorSlot(30));
            CHECK(StagedCoverageOf<int*>(staged.data(), 32, withNull, 0) == 0u);
            CHECK(StagedCoverageOf<int*>(nullptr, 32, withNull, 2) == 0u);
            CHECK(StagedCoverageOf<int*>(staged.data(), 32, nullptr, 2) == 0u);
            // A slot count past the mask width cannot shift out of range.
            CHECK(StagedCoverageOf<int*>(staged.data(), 999, withNull, 2) ==
                  MaskForEditorSlot(30));
        }
    }

    {  // GenitalDisplacementCull: transmog is the gap between what is worn and
        const std::uint32_t body    = MaskForEditorSlot(32);
        const std::uint32_t genital = MaskForEditorSlot(52);
        const std::uint32_t helmet  = MaskForEditorSlot(31);

        // The reported case: a body style over a bare body slot, TNG's piece on 52.
        CHECK(GenitalDisplacementCull(body, /*bodyWorn*/ false, /*genitalObject*/ true) ==
              genital);

        // Real body gear declines. TNG answered off an actually equipped piece,
        // which is better information than this rule has.
        CHECK(GenitalDisplacementCull(body, /*bodyWorn*/ true, /*genitalObject*/ true) == 0u);

        CHECK(GenitalDisplacementCull(body, false, /*genitalObject*/ false) == 0u);

        // A style that is not on the body says nothing about the groin.
        CHECK(GenitalDisplacementCull(helmet, false, true) == 0u);
        CHECK(GenitalDisplacementCull(0u, false, true) == 0u);

        CHECK(GenitalDisplacementCull(body | helmet, false, true) == genital);
    }
    {  // HeadDisplacementCull: the first style-versus-real-worn-gear rule in
        const auto head    = MaskForEditorSlot(30);
        const auto hair    = MaskForEditorSlot(31);
        const auto circlet = MaskForEditorSlot(42);
        const auto ears    = MaskForEditorSlot(43);
        const auto body    = MaskForEditorSlot(32);

        {
           // open hood staged on 31 that declares only headgear slots. The hood
           // is culled and nothing else is.
            CHECK(HeadDisplacementCull(/*styled*/ head, /*wornStaged*/ hair,
                                       /*wornDeclared*/ hair, /*shared*/ false) == hair);
        }

        {  // A real full helm under a slot 30 style: it staged head and hair,
            CHECK(HeadDisplacementCull(head, head | hair, head | hair | circlet | ears,
                                       false) == hair);
        }

        {  // Guard 1, the direction. A style on 31 over a real piece on 30 is
           // Not the mirror case and must do nothing: a full-face piece
           // legitimately covers a hood, a hood does not cover a face.
            CHECK(HeadDisplacementCull(/*styled*/ hair, head, head, false) == 0u);
            CHECK(HeadDisplacementCull(/*styled*/ hair, hair, hair, false) == 0u);
        }

        {  // Guard 2, the enchanted-variant collision - the one that ends in a
            CHECK(HeadDisplacementCull(head, head, head | hair, /*shared*/ true) == 0u);
            // Even when the measurement looks perfectly ordinary otherwise.
            CHECK(HeadDisplacementCull(head, hair, hair, /*shared*/ true) == 0u);
        }

        {  // Guard 3, the hooded robe - the one that ends in an invisible
            CHECK(HeadDisplacementCull(head, /*wornStaged*/ hair | body,
                                       /*wornDeclared*/ hair | body, false) == 0u);
            CHECK(HeadDisplacementCull(head, /*wornStaged*/ hair,
                                       /*wornDeclared*/ hair | body, false) == 0u);
        }

        {
           // spanning head and hair leaves nothing for the rule to take.
            CHECK(HeadDisplacementCull(head | hair, hair, hair, false) == 0u);
            CHECK(HeadDisplacementCull(head | hair | circlet, hair | circlet,
                                       hair | circlet, false) == 0u);
        }

        {  // Guard 5: the result never names a slot outside the headgear group,
            const auto out = HeadDisplacementCull(head, /*wornStaged*/ hair | body,
                                                  /*wornDeclared*/ hair, false);
            CHECK((out & body) == 0u);
            CHECK(out == hair);
        }

        {  // Nothing worn on 31 at all: the caller passes zeroes and the rule
           // is a no-op rather than claiming the whole group.
            CHECK(HeadDisplacementCull(head, 0, 0, false) == 0u);
            // And a style that landed nowhere never triggers it.
            CHECK(HeadDisplacementCull(0, hair, hair, false) == 0u);
        }

        {  // The rule's output is always restorable: every bit it can return is
            const auto out = HeadDisplacementCull(head, hair | circlet | ears,
                                                  hair | circlet | ears, false);
            CHECK((out & ~kHeadgearSlotMask) == 0u);
            CHECK((out & (MaskForEditorSlot(32) | MaskForEditorSlot(33) |
                          MaskForEditorSlot(37))) == 0u);
        }
    }

    {  // VouchedHeadCoverage: which entry the hide is read from versus which
       // one carries the geometry. A case from play, plus the guard that stops
       // the fix undoing the ghost-helmet rule.
        const auto head    = MaskForEditorSlot(30);
        const auto hair    = MaskForEditorSlot(31);
        const auto longer  = MaskForEditorSlot(41);
        const auto circlet = MaskForEditorSlot(42);
        const auto ears    = MaskForEditorSlot(43);
        const auto body    = MaskForEditorSlot(32);

        {
            CHECK(VouchedHeadCoverage(head) == (head | hair));
        }

        {  // The ghost-helmet guard, the one that matters. A circlet declares 42
            CHECK(VouchedHeadCoverage(circlet) == circlet);
            CHECK(VouchedHeadCoverage(ears) == ears);
            CHECK(VouchedHeadCoverage(circlet | ears) == (circlet | ears));
            CHECK((VouchedHeadCoverage(circlet | ears) & hair) == 0u);
        }

        {  // One direction, HeadDisplacementCull's asymmetry. A hood drawing on
           // 31 does not cover a face, so it vouches for nothing on 30.
            CHECK(VouchedHeadCoverage(hair) == hair);
            CHECK((VouchedHeadCoverage(hair) & head) == 0u);
        }

        {  // Nothing drawing on the head family vouches for nothing, which is the
            CHECK(VouchedHeadCoverage(0u) == 0u);
        }

        {  // The narrowing, guard 5's doctrine. The result feeds a drawn-mask
           // that also carries body bits, so nothing outside the headgear group
           // may survive - a vouched body slot would be an un-restorable hide.
            CHECK((VouchedHeadCoverage(head | body) & body) == 0u);
            CHECK(VouchedHeadCoverage(head | body) == (head | hair));
            CHECK((VouchedHeadCoverage(head) & ~kHeadgearSlotMask) == 0u);
            // 41 is long hair, not headgear, so it neither vouches nor rides along.
            CHECK(VouchedHeadCoverage(longer) == 0u);
            CHECK(VouchedHeadCoverage(head | longer) == (head | hair));
        }

        {  // Already drawing on its own entry: the vouch changes nothing, which
           // is the ordinary real-helmet case, and it is idempotent.
            CHECK(VouchedHeadCoverage(head | hair) == (head | hair));
            CHECK(VouchedHeadCoverage(hair | circlet) == (hair | circlet));
            CHECK(VouchedHeadCoverage(VouchedHeadCoverage(head)) ==
                  VouchedHeadCoverage(head));
        }

        {  // It only ever adds the hair bit, never removes a group bit the
            const auto all = head | hair | circlet | ears;
            CHECK((VouchedHeadCoverage(all) & all) == all);
            CHECK(VouchedHeadCoverage(head | circlet) == (head | hair | circlet));
        }
    }
    {  // SharesAnyArmature: guard 2's input. Identity only, both directions,
       // and a null-tolerant walk - a null entry in either list is not a match.
        struct FakeArmo {
            std::vector<int*> armorAddons;
        };
        int ironArma{}, steelArma{}, hoodArma{};

        FakeArmo ironBase{ { &ironArma } };
        FakeArmo ironEnchanted{ { &ironArma } };  // the catalog's dedupe case
        FakeArmo steel{ { &steelArma } };
        FakeArmo hood{ { &hoodArma, nullptr } };
        FakeArmo empty{ {} };
        FakeArmo alsoEmpty{ {} };

        CHECK(SharesAnyArmature<int*>(&ironBase, &ironEnchanted));
        CHECK(SharesAnyArmature<int*>(&ironEnchanted, &ironBase));  // symmetric
        CHECK(SharesAnyArmature<int*>(&ironBase, &ironBase));
        CHECK(SharesAnyArmature<int*>(&empty, &empty));
        CHECK(!SharesAnyArmature<int*>(&ironBase, &steel));
        CHECK(!SharesAnyArmature<int*>(&hood, &steel));
        CHECK(!SharesAnyArmature<int*>(&ironBase, &empty));
        // Two different records that each stage nothing share nothing.
        CHECK(!SharesAnyArmature<int*>(&empty, &alsoEmpty));
        CHECK(!SharesAnyArmature<int*>(static_cast<FakeArmo*>(nullptr), &ironBase));
        CHECK(!SharesAnyArmature<int*>(&ironBase, static_cast<FakeArmo*>(nullptr)));
    }

    {  // The hair override is applied on top of the rendered mask and is
       // Independent of it: the setting describes the character's hair, not the
       // outfit's coverage, so a coverage miss must not silently drop it.
        const auto hair = MaskForEditorSlot(31);
        const auto body = MaskForEditorSlot(32);

        CHECK(ApplyHairMode(body, HairMode::kAuto) == body);
        CHECK(ApplyHairMode(body, HairMode::kHide) == (body | hair));
        CHECK(ApplyHairMode(body | hair, HairMode::kShow) == body);
        CHECK(ApplyHairMode(body | hair, HairMode::kAuto) == (body | hair));
        // Show wins over a helmet that would otherwise hide the hair.
        CHECK(ApplyHairMode(MaskForEditorSlot(30) | hair, HairMode::kShow) ==
              MaskForEditorSlot(30));
    }

    {  // ComputeSlotClaims: a style owns the row it sits on and every slot its
       // armatures cover.
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[0] = (1u << 0) | (1u << 1) | (1u << 12);  // a helmet spanning 30/31/42

        const auto claims = ComputeSlotClaims(1u << 0, cov);
        CHECK(claims.owner[0] == 0);   // the assigned row owns itself
        CHECK(claims.owner[1] == 0);   // covered by the row-0 style
        CHECK(claims.owner[12] == 0);
        CHECK(claims.owner[2] == SlotClaims::kNoOwner);
        CHECK(claims.IsCovered(1));
        CHECK(!claims.IsCovered(0));   // an owner is not "covered"
        CHECK(claims.IsFree(2));
    }

    {  // Disjoint styles do not interfere.
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[2] = (1u << 2);
        cov[7] = (1u << 7);
        const auto claims = ComputeSlotClaims((1u << 2) | (1u << 7), cov);
        CHECK(claims.owner[2] == 2);
        CHECK(claims.owner[7] == 7);
        CHECK(claims.owner[0] == SlotClaims::kNoOwner);
    }

    {  // Legacy repair: an outfit saved before coverage existed can hold an
       // overlap. There is no "newest" at load time, so the lowest owning row
       // wins and the later one is reported as losing its own row.
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[0] = (1u << 0) | (1u << 1);  // helmet spanning 30/31
        cov[1] = (1u << 1);              // a hood assigned to 31
        const auto claims = ComputeSlotClaims((1u << 0) | (1u << 1), cov);
        CHECK(claims.owner[0] == 0);
        CHECK(claims.owner[1] == 0);     // row 0 won; row 1 lost its own row
        CHECK(claims.Displaced() == (1u << 1));
    }

    {  // ClaimCoverage: a row is claimed by what a piece draws on, which is its
        const std::uint32_t declared = (1u << 0) | (1u << 1) | (1u << 12) | (1u << 13);
        const std::uint32_t claim    = ClaimCoverage(declared, 1u << 0, 0);
        CHECK(claim == (1u << 0));

        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[0] = claim;
        const auto claims = ComputeSlotClaims(1u << 0, cov);
        CHECK(claims.IsFree(12));      // the circlet row is not locked
        CHECK(claims.IsFree(13));
        CHECK(!claims.IsCovered(1));

        // And a hide the player put on the circlet row survives the helmet.
        Outfit o;
        o.SetHide(12);
        std::array<std::uint32_t, Outfit::kBitCount> none{};
        const auto cleared =
            AssignStyleWithCoverage(o, 0, StyleRefKey{ "helm.esp", 0x900 }, claim, none);
        CHECK(cleared == 0);
        CHECK(o.EntryFor(12).kind == SlotEntry::Kind::kHide);
    }

    {  // ClaimCoverage: an armature wider than the record still claims its
       // slots (a cuirass on 32 whose armature also owns 34).
        CHECK(ClaimCoverage(1u << 2, (1u << 2) | (1u << 4), 2) == ((1u << 2) | (1u << 4)));
    }

    {  // ClaimCoverage: the row a style sits on is always its own, even when no
       // armature names it, or the row would be orphaned rather than owned.
        CHECK(ClaimCoverage((1u << 1) | (1u << 0), 1u << 0, 1) == ((1u << 0) | (1u << 1)));
    }

    {  // ClaimCoverage: a record with no armatures at all falls back to what it
        CHECK(ClaimCoverage((1u << 0) | (1u << 12), 0, 0) == ((1u << 0) | (1u << 12)));
        CHECK(ClaimCoverage(0, 0, 5) == 0);  // unresolved stays 0 for the callers' own fallback
    }

    {  // An empty outfit claims nothing.
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        const auto claims = ComputeSlotClaims(0, cov);
        for (std::uint32_t b = 0; b < Outfit::kBitCount; ++b) {
            CHECK(claims.IsFree(b));
        }
        CHECK(claims.Displaced() == 0);
    }

    {  // Assignment evicts a style whose editor row the new piece covers.
        Outfit o;
        o.SetStyle(1, StyleRefKey{ "hood.esp", 0x800 });   // a hood on row 31
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[1] = (1u << 1);

        // A helmet spanning 30/31 assigned to row 30 must clear the hood.
        const auto cleared = AssignStyleWithCoverage(
            o, 0, StyleRefKey{ "helm.esp", 0x900 }, (1u << 0) | (1u << 1), cov);

        CHECK(cleared == (1u << 1));
        CHECK(o.EntryFor(0).kind == SlotEntry::Kind::kStyle);
        CHECK(o.EntryFor(0).style.modName == "helm.esp");
        CHECK(o.EntryFor(1).kind == SlotEntry::Kind::kPassthrough);
    }

    {  // Disjoint styles survive an assignment untouched.
        Outfit o;
        o.SetStyle(2, StyleRefKey{ "body.esp", 0x800 });
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[2] = (1u << 2);

        const auto cleared =
            AssignStyleWithCoverage(o, 0, StyleRefKey{ "helm.esp", 0x900 }, (1u << 0), cov);

        CHECK(cleared == 0);
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kStyle);
    }

    {  // Body and Hands may share the auxiliary Forearms slot. That overlap
       // is normal layering, not ownership of each other's editor row, so
       // choosing gauntlets must not erase the cuirass.
        Outfit o;
        o.SetStyle(2, StyleRefKey{ "body.esp", 0x800 });
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[2] = (1u << 2) | (1u << 4);  // Body + Forearms

        const auto cleared = AssignStyleWithCoverage(
            o, 3, StyleRefKey{ "hands.esp", 0x900 },
            (1u << 3) | (1u << 4), cov);  // Hands + Forearms

        CHECK(cleared == 0);
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kStyle);
        CHECK(o.EntryFor(3).kind == SlotEntry::Kind::kStyle);
    }

    {  // H2: a style whose coverage lands on a hidden row clears that hide. The
       // style you just picked is what you asked for, and half a rendered piece
       // is not representable.
        Outfit o;
        o.SetHide(1);
        std::array<std::uint32_t, Outfit::kBitCount> cov{};

        const auto cleared = AssignStyleWithCoverage(
            o, 0, StyleRefKey{ "helm.esp", 0x900 }, (1u << 0) | (1u << 1), cov);

        CHECK(cleared == (1u << 1));
        CHECK(o.EntryFor(1).kind == SlotEntry::Kind::kPassthrough);
    }

    {  // Re-assigning the same row is not self-eviction.
        Outfit o;
        o.SetStyle(0, StyleRefKey{ "a.esp", 0x1 });
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[0] = (1u << 0) | (1u << 1);

        const auto cleared = AssignStyleWithCoverage(
            o, 0, StyleRefKey{ "b.esp", 0x2 }, (1u << 0) | (1u << 1), cov);

        CHECK(cleared == 0);
        CHECK(o.EntryFor(0).style.modName == "b.esp");
    }

    {  // One wide piece can evict several rows at once, and a mixture of kinds.
        Outfit o;
        o.SetStyle(1, StyleRefKey{ "hood.esp", 0x1 });   // slot 31
        o.SetStyle(12, StyleRefKey{ "circlet.esp", 0x2 });  // slot 42
        o.SetHide(11);                                    // slot 41, long hair
        o.SetStyle(2, StyleRefKey{ "body.esp", 0x3 });   // slot 32, uninvolved

        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[1]  = (1u << 1);
        cov[12] = (1u << 12);
        cov[2]  = (1u << 2);

        // A full helm spanning 30/31/41/42.
        const auto cleared = AssignStyleWithCoverage(
            o, 0, StyleRefKey{ "fullhelm.esp", 0x9 },
            (1u << 0) | (1u << 1) | (1u << 11) | (1u << 12), cov);

        CHECK(cleared == ((1u << 1) | (1u << 11) | (1u << 12)));
        CHECK(o.EntryFor(1).kind == SlotEntry::Kind::kPassthrough);
        CHECK(o.EntryFor(11).kind == SlotEntry::Kind::kPassthrough);
        CHECK(o.EntryFor(12).kind == SlotEntry::Kind::kPassthrough);
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kStyle);  // untouched
        CHECK(o.EntryFor(0).style.modName == "fullhelm.esp");
    }

    {  // H1/H3: hiding one row of a multi-slot piece hides the whole piece.
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[0] = (1u << 0) | (1u << 1);   // a mask spanning slots 30/31

        CHECK(ExpandHideOverCoverage(1u << 0, cov) == ((1u << 0) | (1u << 1)));
        CHECK(ExpandHideOverCoverage(1u << 1, cov) == ((1u << 0) | (1u << 1)));
    }

    {  // A hide on a row with no multi-slot piece expands to itself.
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[5] = (1u << 5);
        CHECK(ExpandHideOverCoverage(1u << 5, cov) == (1u << 5));
        CHECK(ExpandHideOverCoverage(1u << 9, cov) == (1u << 9));  // no coverage known
    }

    {  // Several hides union.
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[2] = (1u << 2) | (1u << 3) | (1u << 4);
        CHECK(ExpandHideOverCoverage((1u << 2) | (1u << 7), cov) ==
              ((1u << 2) | (1u << 3) | (1u << 4) | (1u << 7)));
    }

    {  // Nothing hidden expands to nothing.
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[0] = (1u << 0) | (1u << 1);
        CHECK(ExpandHideOverCoverage(0, cov) == 0);
    }

    {  // When two rows both claim the hidden slot, hide both pieces. This is
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[0] = (1u << 0) | (1u << 1);   // a helm spanning slots 30/31
        cov[1] = (1u << 1) | (1u << 11);  // a hood spanning 31/41, both claim 31

        CHECK(ExpandHideOverCoverage(1u << 1, cov) ==
              ((1u << 0) | (1u << 1) | (1u << 11)));
    }

    {  // Hair mode defaults to Auto, so every outfit written before it existed
       // behaves exactly as it did.
        Outfit o;
        CHECK(o.hair == HairMode::kAuto);
        CHECK(static_cast<std::uint8_t>(HairMode::kAuto) == 0);

        const auto d = ComputeDisplaySet(o, 0);
        CHECK(d.hair == HairMode::kAuto);
    }

    {  // The mode travels in DisplaySet so the follower path gets it for free.
        Outfit o;
        o.hair = HairMode::kHide;
        CHECK(ComputeDisplaySet(o, 0).hair == HairMode::kHide);
        o.hair = HairMode::kShow;
        CHECK(ComputeDisplaySet(o, 0).hair == HairMode::kShow);
    }

    {  // The body page's bare view. Nullopt is the off state and has to leave
       // the DisplaySet byte for byte as it arrived, because it is what every
       // frame with the view off passes through.
        Outfit o;
        o.SetStyle(kBitBody, StyleRefKey{ "a.esp", 0x1 });
        const auto base = ComputeDisplaySet(o, 0);
        const auto off  = BareBodyDisplay(base, std::nullopt);
        CHECK(off.styleMask == base.styleMask);
        CHECK(off.hideMask == base.hideMask);
        CHECK(off.hiddenBodySkinMask == base.hiddenBodySkinMask);
        CHECK(off.hiddenAttachmentMask == base.hiddenAttachmentMask);
        CHECK(off.hair == base.hair);
    }

    {  // On: the styles go with the gear. A style left standing on a slot the
        Outfit o;
        o.SetStyle(kBitBody, StyleRefKey{ "a.esp", 0x1 });
        o.SetStyle(kBitCirclet, StyleRefKey{ "a.esp", 0x2 });  // nothing worn there
        const auto worn = MaskForEditorSlot(32) | MaskForEditorSlot(37);
        const auto d    = BareBodyDisplay(ComputeDisplaySet(o, 0), worn);
        CHECK(d.styleMask == 0);
        CHECK((d.hideMask & worn) == worn);
    }

    {  // The regression. An armed view over zero worn coverage still takes
       // the styles off, because a character wearing no real armour is dressed
       // entirely in ours and is the case this feature exists for.
        Outfit o;
        o.SetStyle(kBitBody, StyleRefKey{ "a.esp", 0x1 });
        o.SetStyle(kBitFeet, StyleRefKey{ "a.esp", 0x2 });
        const auto d = BareBodyDisplay(ComputeDisplaySet(o, 0), 0u);
        CHECK(d.styleMask == 0);
        CHECK(d.hideMask == 0);  // nothing real to hide, and nothing invented
        CHECK(d.hiddenBodySkinMask == 0);
        CHECK(d.hiddenAttachmentMask == 0);
    }

    {  // Nullopt over the same outfit leaves the styles alone. The pair above
       // and this one are the whole of the distinction.
        Outfit o;
        o.SetStyle(kBitBody, StyleRefKey{ "a.esp", 0x1 });
        const auto d = BareBodyDisplay(ComputeDisplaySet(o, 0), std::nullopt);
        CHECK(d.styleMask != 0);
    }

    {
       // put there. A hide bit that does not fall out into its submask reaches
       // neither the skin re-apply nor the node cull, so it hides nothing at all.
        Outfit     o;
        const auto worn = MaskForEditorSlot(32) |   // body, skin class
                          MaskForEditorSlot(37) |   // feet, skin class
                          MaskForEditorSlot(35);    // amulet, attachment class
        const auto d = BareBodyDisplay(ComputeDisplaySet(o, 0), worn);
        CHECK(d.hiddenBodySkinMask ==
              (MaskForEditorSlot(32) | MaskForEditorSlot(37)));
        CHECK(d.hiddenAttachmentMask == MaskForEditorSlot(35));
        CHECK((d.hiddenBodySkinMask | d.hiddenAttachmentMask) == d.hideMask);
    }

    {  // An existing hide survives the bare view rather than being replaced by
       // it. The outfit's own hides are the player's, and leaving the page must
       // put back exactly what they had, not a subset of it.
        Outfit o;
        o.SetHide(kBitHair);
        const auto d = BareBodyDisplay(ComputeDisplaySet(o, 0),
                                       MaskForEditorSlot(32));
        CHECK((d.hideMask & MaskForEditorSlot(31)) != 0);
        CHECK((d.hideMask & MaskForEditorSlot(32)) != 0);
    }

    {  // Hair is not worn gear. A bare body is a question about the body, and
       // answering it by making the character bald answers something else.
        Outfit o;
        o.hair = HairMode::kShow;
        CHECK(BareBodyDisplay(ComputeDisplaySet(o, 0), MaskForEditorSlot(32)).hair ==
              HairMode::kShow);
    }

    {  // First-person armor uses its own biped. Body and hand hides must
       // restage naked 1P skin there; feet/head hides remain third-person-only.
        const auto head     = MaskForEditorSlot(31);
        const auto body     = MaskForEditorSlot(32);
        const auto hands    = MaskForEditorSlot(33);
        const auto forearms = MaskForEditorSlot(34);
        const auto feet     = MaskForEditorSlot(37);
        CHECK(FirstPersonBodySkinHideMask(
                  head | body | hands | feet) ==
              (body | hands));

        // Honesty restoration is scoped to the 1P-visible slots touched by
        // either hiding or style injection, including ARMA forearm coverage.
        CHECK(FirstPersonArmorRestoreMask(
                  body | feet, hands | forearms) ==
              (body | hands | forearms));
    }

    {  // an empty outfit displays nothing of its own
        Outfit o;
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kPassthrough);
        CHECK(o.StyleMask() == 0);
        CHECK(o.HideMask() == 0);
    }

    {  // ORefit Auto follows the visible transmog torso, not replaced gear
        const auto body  = MaskForEditorSlot(32);
        const auto chest = MaskForEditorSlot(46);

        CHECK(ResolveAutoORefit(ORefitMode::kDefault, 0, 0, body) ==
              ORefitMode::kDefault);  // outfit makes no torso decision
        CHECK(ResolveAutoORefit(ORefitMode::kDefault, body, 0, 0) ==
              ORefitMode::kForceOn);  // styled torso looks clothed
        CHECK(ResolveAutoORefit(ORefitMode::kDefault, 0, body, body) ==
              ORefitMode::kForceOff);  // hidden torso ignores real body armor
        CHECK(ResolveAutoORefit(ORefitMode::kDefault, 0, body, body | chest) ==
              ORefitMode::kForceOn);  // passthrough chest remains visibly worn
        CHECK(ResolveAutoORefit(ORefitMode::kDefault, 0, body | chest, body | chest) ==
              ORefitMode::kForceOff);  // every occupied torso slot is hidden
        CHECK(ResolveAutoORefit(ORefitMode::kDefault, body, 0, 0, false) ==
              ORefitMode::kDefault);  // Auto never overrides OBody's global Off

        CHECK(ResolveAutoORefit(ORefitMode::kForceOn, 0, body, 0) ==
              ORefitMode::kForceOn);
        CHECK(ResolveAutoORefit(ORefitMode::kForceOn, 0, body, 0, false) ==
              ORefitMode::kForceOn);  // explicit override still means explicit
        CHECK(ResolveAutoORefit(ORefitMode::kForceOff, body, 0, body) ==
              ORefitMode::kForceOff);
    }

    {  // ORefit "follow OBody" never forces, whatever the torso looks like
        const auto body  = MaskForEditorSlot(32);
        const auto chest = MaskForEditorSlot(46);

        CHECK(ResolveAutoORefit(ORefitMode::kFollowOBody, body, 0, 0) ==
              ORefitMode::kDefault);  // a styled torso would have forced on
        CHECK(ResolveAutoORefit(ORefitMode::kFollowOBody, 0, body, body) ==
              ORefitMode::kDefault);  // a hidden torso would have forced off
        CHECK(ResolveAutoORefit(ORefitMode::kFollowOBody, 0, body | chest,
                                body | chest, true, true) ==
              ORefitMode::kDefault);
        CHECK(ResolveAutoORefit(ORefitMode::kFollowOBody, body, 0, 0, false) ==
              ORefitMode::kDefault);  // and it overrides nothing global either
    }

    {  // Auto and bRequireWornForStyles: a style with nothing under it shows
        const auto body  = MaskForEditorSlot(32);
        const auto chest = MaskForEditorSlot(46);

        // Setting off: unchanged, a styled torso reads as clothed on its own.
        CHECK(ResolveAutoORefit(ORefitMode::kDefault, body, 0, 0, true, false) ==
              ORefitMode::kForceOn);

        // Setting on, nothing equipped: the style cannot render, so ForceOff.
        CHECK(ResolveAutoORefit(ORefitMode::kDefault, body, 0, 0, true, true) ==
              ORefitMode::kForceOff);

        // Setting on, real gear under the styled slot: it renders, ForceOn.
        CHECK(ResolveAutoORefit(ORefitMode::kDefault, body, 0, body, true, true) ==
              ORefitMode::kForceOn);

        CHECK(ResolveAutoORefit(ORefitMode::kDefault, body, 0, chest, true, true) ==
              ORefitMode::kForceOn);

        CHECK(ResolveAutoORefit(ORefitMode::kForceOn, body, 0, 0, true, true) ==
              ORefitMode::kForceOn);
    }

    {  // Installed and Fitting Room custom bodies are mutually exclusive body
       // references, and changing either one is a body edit.
        Outfit base;
        Outfit custom = base;
        custom.customBodyPresetId = "0123456789abcdef";
        CHECK(BodyDiffers(base, custom));
        CHECK(AnyBodyEntry(custom));

        Outfit installed = custom;
        installed.customBodyPresetId.clear();
        installed.obodyPreset = "Installed Body";
        CHECK(BodyDiffers(custom, installed));
    }

    {  // style + hide + passthrough masks
        Outfit o;
        o.SetStyle(2, StyleRefKey{ "Armors.esp", 0x800 });   // body
        o.SetHide(1);                                        // helmet
        CHECK(o.StyleMask() == (1u << 2));
        CHECK(o.HideMask() == (1u << 1));
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kStyle);
        CHECK(o.EntryFor(2).style.localFormID == 0x800);
        CHECK(o.EntryFor(0).kind == SlotEntry::Kind::kPassthrough);

        o.SetPassthrough(2);
        CHECK(o.StyleMask() == 0);
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kPassthrough);
    }

    {
        Outfit o;
        o.SetStyle(32, StyleRefKey{ "x.esp", 1 });   // == kBitCount, just past the end
        o.SetHide(99);
        CHECK(o.StyleMask() == 0);
        CHECK(o.HideMask() == 0);
        CHECK(o.EntryFor(32).kind == SlotEntry::Kind::kPassthrough);
        CHECK(o.EntryFor(99).kind == SlotEntry::Kind::kPassthrough);
        o.SetPassthrough(32);                        // must not corrupt anything
        CHECK(o.StyleMask() == 0);
    }

    {
        Outfit o;
        o.SetStyle(5, StyleRefKey{ "b.esp", 0x22 });
        o.SetStyle(1, StyleRefKey{ "a.esp", 0x11 });
        o.SetHide(3);                                // must not be visited
        std::vector<std::uint32_t> bits;
        std::vector<StyleRefKey>   keys;
        o.ForEachStyle([&](std::uint32_t b, const StyleRefKey& k) {
            bits.push_back(b);
            keys.push_back(k);
        });
        CHECK(bits.size() == 2);
        CHECK(bits == (std::vector<std::uint32_t>{ 1, 5 }));   // ascending bit order
        CHECK(keys[0] == (StyleRefKey{ "a.esp", 0x11 }));
        CHECK(keys[1] == (StyleRefKey{ "b.esp", 0x22 }));

        int count = 0;
        Outfit empty;
        empty.ForEachStyle([&](std::uint32_t, const StyleRefKey&) { ++count; });
        CHECK(count == 0);
    }

    {  // computeDisplaySet: blocklist forces passthrough
        Outfit o;
        o.SetHide(2);
        const auto d = ComputeDisplaySet(o, /*blocklist*/ (1u << 2));
        CHECK(d.hideMask == 0);         // slot 2 was blocklisted
        CHECK(d.styleMask == 0);
    }

    {  // computeDisplaySet: the two hide submasks partition hideMask. The worn
       // mask shim takes hideMask whole (RenderedWornMask), so there is no
       // third head-part submask to derive.
        Outfit o;
        o.SetHide(1);                   // helmet (attachment)
        o.SetHide(2);                   // body (body-skin)
        const auto d = ComputeDisplaySet(o, /*blocklist*/ 0);
        CHECK(d.hideMask == ((1u << 1) | (1u << 2)));
        CHECK(d.hiddenBodySkinMask == (1u << 2));
        CHECK(d.hiddenAttachmentMask == (1u << 1));   // helmet culls its node too
        CHECK((d.hiddenBodySkinMask | d.hiddenAttachmentMask) == d.hideMask);
        CHECK((d.hiddenBodySkinMask & d.hiddenAttachmentMask) == 0u);
    }

    {
        Outfit o;
        o.SetHide(kBitShield);
        const auto d1 = ComputeDisplaySet(o, /*blocklist*/ 0);
        CHECK((d1.hideMask & MaskForEditorSlot(39)) == 0);
        CHECK(d1.hiddenAttachmentMask == 0);

        Outfit o2;
        o2.SetStyle(kBitShield, StyleRefKey{ "x.esp", 1 });
        const auto d2 = ComputeDisplaySet(o2, 0);
        CHECK((d2.styleMask & MaskForEditorSlot(39)) != 0);

        // Unlike normal armor, selecting a shield style must not conjure a
        // shield when the actor has none equipped.
        CHECK(StyleRequiresWornItem(kBitShield));
        CHECK(!CanApplyStyleBit(kBitShield, 0, MaskForEditorSlot(39)));
        CHECK(CanApplyStyleBit(kBitShield, MaskForEditorSlot(39), MaskForEditorSlot(39)));
        CHECK(!StyleRequiresWornItem(kBitBody));
        CHECK(CanApplyStyleBit(kBitBody, 0, MaskForEditorSlot(32)));

        std::uint32_t appliedCoverage = 0;
        if (CanApplyStyleBit(kBitShield, /*realWornMask*/ 0, MaskForEditorSlot(39))) {
            appliedCoverage |= MaskForEditorSlot(39);
        }
        CHECK((PostPassArmorRestoreMask(/*hideMask*/ 0, appliedCoverage) &
               MaskForEditorSlot(39)) == 0);
        CHECK(PostPassArmorRestoreMask(MaskForEditorSlot(31),
                                       MaskForEditorSlot(32)) ==
              (MaskForEditorSlot(31) | MaskForEditorSlot(32)));

        CHECK(ShieldStyleMayConjure(/*free*/ true, /*rowActive*/ true));
        CHECK(!ShieldStyleMayConjure(/*free*/ true, /*rowActive*/ false));
        CHECK(!ShieldStyleMayConjure(/*free*/ false, /*previewing*/ true));
        CHECK(!ShieldStyleMayConjure(/*free*/ false, /*previewing*/ false));

        CHECK(CanApplyStyleBit(kBitShield, 0, MaskForEditorSlot(39), false,
                               ShieldStyleMayConjure(true, true)));
        // ...and stops the moment the editor does.
        CHECK(!CanApplyStyleBit(kBitShield, 0, MaskForEditorSlot(39), false,
                                ShieldStyleMayConjure(true, false)));
        // Object 9 busy and no real shield: refused, exactly as before. An
        // off-hand weapon or a torch lives there and must not be built over.
        CHECK(!CanApplyStyleBit(kBitShield, 0, MaskForEditorSlot(39), false,
                                ShieldStyleMayConjure(false, true)));

        CHECK(!CanApplyStyleBit(kBitShield, 0, MaskForEditorSlot(39)));
        CHECK(!CanApplyStyleBit(kBitShield, 0, MaskForEditorSlot(39), false));

        CHECK(CanApplyStyleBit(kBitShield, MaskForEditorSlot(39),
                               MaskForEditorSlot(39), false, false));

        // Nothing here touches any other slot: the free-object term is
        // consulted only where StyleRequiresWornItem is true.
        CHECK(CanApplyStyleBit(kBitBody, 0, MaskForEditorSlot(32), false, false));
        CHECK(CanApplyStyleBit(kBitBody, 0, MaskForEditorSlot(32), false, true));

        std::uint32_t conjured = 0;
        if (CanApplyStyleBit(kBitShield, 0, MaskForEditorSlot(39), false,
                             ShieldStyleMayConjure(true, true))) {
            conjured |= MaskForEditorSlot(39);
        }
        CHECK((PostPassArmorRestoreMask(0, conjured) & MaskForEditorSlot(39)) != 0);
    }

    {  // bRequireWornForStyles asks about the style's coverage, not its anchor
        // A robe that dresses body, hands and feet from one ARMO.
        const std::uint32_t robe = MaskForEditorSlot(32) | MaskForEditorSlot(33) |
                                   MaskForEditorSlot(37);
        const std::uint32_t cuirass   = MaskForEditorSlot(32);
        const std::uint32_t gauntlets = MaskForEditorSlot(33);
        const std::uint32_t helmet    = MaskForEditorSlot(30);

        CHECK(CanApplyStyleBit(kBitBody, 0, robe, false));

        // On, and wearing nothing at all: no gear under any of it, so no look.
        CHECK(!CanApplyStyleBit(kBitBody, 0, robe, true));
        // On, with real gear under the slot the style is anchored to.
        CHECK(CanApplyStyleBit(kBitBody, cuirass, robe, true));

        CHECK(CanApplyStyleBit(kBitBody, gauntlets, robe, true));

        // Gear that the style does not cover does not count as underneath it.
        CHECK(!CanApplyStyleBit(kBitBody, helmet, robe, true));

        const std::uint32_t oddShield = MaskForEditorSlot(39) | MaskForEditorSlot(32);
        CHECK(!CanApplyStyleBit(kBitShield, cuirass, oddShield, true));
        CHECK(!CanApplyStyleBit(kBitShield, cuirass, oddShield, false));
        CHECK(CanApplyStyleBit(kBitShield, cuirass | MaskForEditorSlot(39), oddShield, true));
    }

    {  // the worn rule stands down for a preview, and for nothing else
        const std::uint32_t robe = MaskForEditorSlot(32) | MaskForEditorSlot(33) |
                                   MaskForEditorSlot(37);
        const std::uint32_t cuirass = MaskForEditorSlot(32);
        const std::uint32_t shield  = MaskForEditorSlot(39);

        // Wearing nothing, rule on: refused outside, drawn while previewing.
        CHECK(!CanApplyStyleBit(kBitBody, 0, robe, true, false, false));
        CHECK(CanApplyStyleBit(kBitBody, 0, robe, true, false, true));
        CHECK(!CanApplyStyleBit(kBitBody, 0, robe, true));
        CHECK(!CanApplyStyleBit(kBitBody, 0, robe, true, false));
        // Rule off: previewing changes nothing, it was drawing already.
        CHECK(CanApplyStyleBit(kBitBody, 0, robe, false, false, true));
        CHECK(CanApplyStyleBit(kBitBody, 0, robe, false, false, false));
        // Real gear under it: drawn either way.
        CHECK(CanApplyStyleBit(kBitBody, cuirass, robe, true, false, true));
        CHECK(CanApplyStyleBit(kBitBody, cuirass, robe, true, false, false));

        CHECK(!CanApplyStyleBit(kBitShield, 0, shield, true, false, true));
        CHECK(!CanApplyStyleBit(kBitShield, 0, shield, false, false, true));
        // ...and with the object free and the row up, the shield draws inside
        // the editor while previewing.
        CHECK(CanApplyStyleBit(kBitShield, 0, shield, true,
                               ShieldStyleMayConjure(true, true), true));
        const std::uint32_t oddShield = shield | cuirass;
        CHECK(!CanApplyStyleBit(kBitShield, cuirass, oddShield, true, false, true));
        CHECK(CanApplyStyleBit(kBitShield, cuirass | shield, oddShield, true, false, true));
    }

    {  // the Presets note: how many pieces draw in the fitting room only
        const std::uint32_t robe = MaskForEditorSlot(32) | MaskForEditorSlot(33) |
                                   MaskForEditorSlot(37);
        const std::uint32_t gauntlets = MaskForEditorSlot(33);
        std::array<std::uint32_t, kBitCount> coverage{};
        coverage[kBitBody]    = robe;                    // sleeves reach the hands
        coverage[kBitHands]   = gauntlets;
        coverage[kBitHead]    = MaskForEditorSlot(30);
        coverage[kBitShield]  = MaskForEditorSlot(39);
        coverage[kBitCirclet] = 0;  // staged, but its plugin is missing
        const std::uint32_t styles = (1u << kBitBody) | (1u << kBitHands) |
                                     (1u << kBitHead) | (1u << kBitShield) |
                                     (1u << kBitCirclet);

        auto t = TallyPreviewOnly(styles, coverage, gauntlets, true, false);
        CHECK(t.pieces == 4);
        CHECK(t.bare == 1);
        // Wearing nothing: every armour piece is a preview.
        t = TallyPreviewOnly(styles, coverage, 0, true, false);
        CHECK(t.pieces == 4);
        CHECK(t.bare == 3);
        // Rule off: nothing is hidden outside, so nothing to say.
        t = TallyPreviewOnly(styles, coverage, 0, false, false);
        CHECK(t.pieces == 4);
        CHECK(t.bare == 0);
        // Object 9 free and the row up: the conjured shield draws here and
        // vanishes outside, which is exactly a preview-only piece.
        t = TallyPreviewOnly(styles, coverage, 0, true, ShieldStyleMayConjure(true, true));
        CHECK(t.bare == 4);
        // No styles at all.
        t = TallyPreviewOnly(0, coverage, 0, true, false);
        CHECK(t.pieces == 0);
        CHECK(t.bare == 0);
    }

    {  // library: twenty saved slots, one active, rename, activate/deactivate
        CHECK(kMaxOutfits == 20);
        OutfitLibrary lib;
        CHECK(lib.Count() == 0);
        CHECK(lib.ActiveIndex() == -1);
        const int i = lib.Create("Tavern");
        CHECK(i == 0);
        CHECK(lib.Count() == 1);
        lib.Activate(0);
        CHECK(lib.ActiveIndex() == 0);
        CHECK(lib.Active() != nullptr);
        lib.Rename(0, "Court");
        CHECK(lib.At(0)->name == "Court");
        lib.Deactivate();
        CHECK(lib.ActiveIndex() == -1);
        CHECK(lib.Active() == nullptr);

        for (std::size_t k = 1; k < kMaxOutfits; ++k) {
            CHECK(lib.Create("x") == static_cast<int>(k));
        }
        CHECK(lib.Create("overflow") == -1);   // hard cap of kMaxOutfits
        CHECK(lib.Count() == kMaxOutfits);

        // The quick-switch/controller model includes Equipped gear outside
        // all ten saved slots and wraps cleanly at the new highest index.
        lib.Activate(kMaxOutfits - 1);
        CHECK(lib.CycleIncludingEquipped(true) == -1);
        CHECK(lib.CycleIncludingEquipped(true) == 0);
        CHECK(lib.CycleIncludingEquipped(false) == -1);
        CHECK(lib.CycleIncludingEquipped(false) ==
              static_cast<int>(kMaxOutfits - 1));
    }

    {  // immutable equipped-gear tab is logical tab 0, outside the outfit cap
        CHECK(OutfitTabs::LogicalFromActive(-1) == 0);
        CHECK(OutfitTabs::LogicalFromActive(0) == 1);
        CHECK(OutfitTabs::ActiveFromLogical(0) == -1);
        CHECK(OutfitTabs::ActiveFromLogical(3) == 2);
        CHECK(OutfitTabs::ForcedSelectionForActive(-1) ==
              OutfitTabs::kForceEquippedGear);
        CHECK(OutfitTabs::ForcedSelectionForActive(2) == 2);
        CHECK(!OutfitTabs::ShouldAcceptActivation(
            /*reported*/ -1, /*forced*/ 0));
        CHECK(OutfitTabs::ShouldAcceptActivation(
            /*reported*/ 0, /*forced*/ 0));
        CHECK(OutfitTabs::ShouldAcceptActivation(
            /*reported*/ -1, OutfitTabs::kNoForcedSelection));
        CHECK(!OutfitTabs::CanDeleteSaved(-1, 1));
        CHECK(OutfitTabs::CanDeleteSaved(0, 1));  // the final saved outfit is deletable
        CHECK(OutfitTabs::Cycle(/*active*/ -1, /*outfitCount*/ 2, true) == 0);
        CHECK(OutfitTabs::Cycle(/*active*/ 0, /*outfitCount*/ 2, true) == 1);
        CHECK(OutfitTabs::Cycle(/*active*/ 1, /*outfitCount*/ 2, true) == -1);
        CHECK(OutfitTabs::Cycle(/*active*/ -1, /*outfitCount*/ 2, false) == 1);
        CHECK(OutfitTabs::Cycle(/*active*/ -1, /*outfitCount*/ 0, true) == -1);
        CHECK(OutfitTabs::Cycle(/*active*/ -1, /*outfitCount*/ 0, false) == -1);
    }

    {  // The outfit strip maps vertical wheel motion to the same one-step
        const auto next = OutfitTabs::WheelCycleRequest(
            /*active*/ 8, /*outfitCount*/ 10, /*wheel*/ -1.0f,
            /*stripHovered*/ true);
        CHECK(next.has_value());
        CHECK(*next == 9);

        const auto wrapToEquipped = OutfitTabs::WheelCycleRequest(
            /*active*/ 9, /*outfitCount*/ 10, /*wheel*/ -1.0f,
            /*stripHovered*/ true);
        CHECK(wrapToEquipped.has_value());
        CHECK(*wrapToEquipped == -1);

        const auto previous = OutfitTabs::WheelCycleRequest(
            /*active*/ -1, /*outfitCount*/ 10, /*wheel*/ 1.0f,
            /*stripHovered*/ true);
        CHECK(previous.has_value());
        CHECK(*previous == 9);

        CHECK(!OutfitTabs::WheelCycleRequest(
            8, 10, -1.0f, /*stripHovered*/ false));
        const auto fitsButStillCycles = OutfitTabs::WheelCycleRequest(
            1, 3, -1.0f, /*stripHovered*/ true);
        CHECK(fitsButStillCycles.has_value());
        if (fitsButStillCycles) {
            CHECK(*fitsButStillCycles == 2);
        }
        CHECK(!OutfitTabs::WheelCycleRequest(
            8, 10, 0.0f, /*stripHovered*/ true));
        CHECK(!OutfitTabs::WheelCycleRequest(
            -1, 0, -1.0f, /*stripHovered*/ true));
    }

    {
        Outfit follower;
        follower.name = "Follower";
        follower.SetStyle(kBitBody, StyleRefKey{ "FollowerArmor.esp", 0x123 });
        follower.SetStyle(kBitShield, StyleRefKey{ "FollowerArmor.esp", 0x456 });
        follower.obodyPreset = "Follower body preview";
        follower.orefit      = ORefitMode::kForceOn;

        const auto mannequin = MakeMannequinPreview(
            follower, MaskForEditorSlot(44));  // configured blocklist remains untouched
        CHECK(mannequin.EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
        CHECK(mannequin.EntryFor(kBitShield).kind == SlotEntry::Kind::kStyle);
        CHECK(mannequin.EntryFor(BitForEditorSlot(33)).kind == SlotEntry::Kind::kHide);
        CHECK(mannequin.EntryFor(BitForEditorSlot(44)).kind ==
              SlotEntry::Kind::kPassthrough);
        CHECK(mannequin.obodyPreset == "Follower body preview");
        CHECK(mannequin.orefit == ORefitMode::kForceOn);
        CHECK(follower.obodyPreset == "Follower body preview");

        follower.obodyPreset.clear();
        follower.customBodyPresetId = "0123456789abcdef";
        const auto customMannequin = MakeMannequinPreview(follower, 0);
        CHECK(customMannequin.obodyPreset.empty());
        CHECK(customMannequin.customBodyPresetId == "0123456789abcdef");
        CHECK(follower.customBodyPresetId == "0123456789abcdef");

        const auto suppressed =
            PresetPreviewPolicy::MannequinSuppressedBipedObjects(follower);
        CHECK((suppressed & (1ull << BipedSlotForClass(WeaponClass::Sword))) != 0);
        follower.SetWeaponStyle(WeaponClass::Sword,
                                StyleRefKey{ "FollowerWeapons.esp", 0x789 });
        const auto withSword =
            PresetPreviewPolicy::MannequinSuppressedBipedObjects(follower);
        CHECK((withSword & (1ull << BipedSlotForClass(WeaponClass::Sword))) == 0);
        CHECK((withSword & (1ull << BipedSlotForClass(WeaponClass::Bow))) != 0);
        CHECK(!PresetPreviewPolicy::HighlightPresetRow(
            /*exported*/ true, 0, 0, false));
        CHECK(PresetPreviewPolicy::HighlightPresetRow(
            /*exported*/ true, 1, 0, false));
        CHECK(PresetPreviewPolicy::HighlightPresetRow(
            /*exported*/ true, 0, 2, false));
        CHECK(PresetPreviewPolicy::HighlightPresetRow(
            /*exported*/ false, 0, 0, true));
        CHECK(!PresetPreviewPolicy::HighlightPresetRow(
            /*exported*/ false, 1, 2, false));  // curated filtering is store-owned
    }

    {
        Outfit equipped;
        equipped.SetStyle(kBitBody, StyleRefKey{ "FollowerArmor.esp", 0x123 });
        Outfit inactiveStage;
        const auto source =
            ComposeMannequinSource(/*actualGear*/ true, equipped, inactiveStage);
        CHECK(source.EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
    }

    {  // A fresh mutable follower outfit visually starts from captured gear.
       // Explicit edits overlay it, while the empty saved record stays empty.
        Outfit equipped;
        equipped.SetStyle(kBitBody, StyleRefKey{ "FollowerArmor.esp", 0x123 });
        equipped.SetStyle(kBitHair, StyleRefKey{ "FollowerHair.esp", 0x456 });
        Outfit fresh;
        fresh.name = "Outfit 1";
        fresh.SetHide(kBitHair);
        fresh.SetWeaponStyle(WeaponClass::Bow,
                             StyleRefKey{ "FollowerWeapons.esp", 0x789 });

        const auto source =
            ComposeMannequinSource(/*actualGear*/ false, equipped, fresh);
        CHECK(source.EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
        CHECK(source.EntryFor(kBitBody).style.modName == "FollowerArmor.esp");
        CHECK(source.EntryFor(kBitHair).kind == SlotEntry::Kind::kHide);
        CHECK(source.WeaponEntryFor(WeaponClass::Bow).kind ==
              SlotEntry::Kind::kStyle);
        CHECK(fresh.EntryFor(kBitBody).kind == SlotEntry::Kind::kPassthrough);
        CHECK(fresh.EntryFor(kBitHair).kind == SlotEntry::Kind::kHide);
    }

    {  // External quick-switch includes immutable Equipped gear.
        OutfitLibrary lib;
        CHECK(lib.CycleIncludingEquipped(true) == -1);  // zero-count is stable
        lib.Create("a");
        lib.Create("b");
        CHECK(lib.CycleIncludingEquipped(true) == 0);   // Equipped -> a
        CHECK(lib.CycleIncludingEquipped(true) == 1);   // a -> b
        CHECK(lib.CycleIncludingEquipped(true) == -1);  // b -> Equipped
        CHECK(lib.Active() == nullptr);
        CHECK(lib.CycleIncludingEquipped(false) == 1);  // Equipped -> b backwards
    }

    {  // deleting an outfit clears the active index if it pointed at it
        OutfitLibrary lib;
        lib.Create("a");
        lib.Create("b");
        lib.Activate(1);
        lib.Remove(1);
        CHECK(lib.ActiveIndex() == -1);
        CHECK(lib.Count() == 1);
    }

    {  // delete-final lands deterministically on immutable Equipped gear
        OutfitLibrary lib;
        lib.Create("only");
        lib.Activate(0);
        CHECK(lib.RemoveAndSelectNeighbor(0) == -1);
        CHECK(lib.Count() == 0);
        CHECK(lib.ActiveIndex() == -1);
        CHECK(lib.Active() == nullptr);
        CHECK(OutfitTabs::ForcedSelectionForActive(lib.ActiveIndex()) ==
              OutfitTabs::kForceEquippedGear);
    }

    {  // deleting the active outfit selects the nearest saved neighbor
        OutfitLibrary lib;
        lib.Create("a");
        lib.Create("b");
        lib.Create("c");
        lib.Activate(1);
        CHECK(lib.RemoveAndSelectNeighbor(1) == 1);
        CHECK(lib.Count() == 2);
        CHECK(lib.At(1) != nullptr);
        CHECK(lib.At(1)->name == "c");
        CHECK(lib.Active() == lib.At(1));
    }

    {
        OutfitLibrary lib;
        lib.Create("a");
        lib.Create("b");
        lib.Create("c");
        lib.Activate(2);
        lib.Remove(0);
        CHECK(lib.ActiveIndex() == 1);
        CHECK(lib.At(1)->name == "c");
        CHECK(lib.Count() == 2);
    }

    {  // removing above the active index leaves it unchanged
        OutfitLibrary lib;
        lib.Create("a");
        lib.Create("b");
        lib.Create("c");
        lib.Activate(0);
        lib.Remove(2);
        CHECK(lib.ActiveIndex() == 0);
        CHECK(lib.Count() == 2);
    }

    {  // Move: the active outfit follows its entry, neighbors shift correctly
        OutfitLibrary lib;
        lib.Create("a");
        lib.Create("b");
        lib.Create("c");
        lib.Activate(2);          // active = "c"
        lib.Move(2, 0);           // c a b
        CHECK(lib.At(0)->name == "c");
        CHECK(lib.At(1)->name == "a");
        CHECK(lib.At(2)->name == "b");
        CHECK(lib.ActiveIndex() == 0);
        lib.Activate(1);          // active = "a"
        lib.Move(0, 2);           // a b c -> moving "c" right past "a": a b c? -> order: a b c
        CHECK(lib.At(2)->name == "c");
        CHECK(lib.ActiveIndex() == 0);  // "a" shifted left with the move
        lib.Move(5, 0);                 // out of range: no-op
        lib.Move(1, 1);                 // same index: no-op
        CHECK(lib.Count() == 3);
        CHECK(lib.At(0)->name == "a");
    }

    {  // removing an out-of-range index is a harmless no-op
        OutfitLibrary lib;
        lib.Create("a");
        lib.Create("b");
        lib.Activate(1);
        lib.Remove(5);
        CHECK(lib.Count() == 2);
        CHECK(lib.ActiveIndex() == 1);
    }

    {  // ChangedSlotCount: only value-differences count, styles compare by key
        Outfit base;
        base.SetStyle(2, StyleRefKey{ "a.esp", 0x10 });
        base.SetHide(1);
        Outfit staged = base;
        CHECK(ChangedSlotCount(base, staged) == 0);      // identical
        staged.SetStyle(2, StyleRefKey{ "a.esp", 0x11 }); // different key
        CHECK(ChangedSlotCount(base, staged) == 1);
        staged.SetStyle(2, StyleRefKey{ "a.esp", 0x10 }); // back to baseline key
        CHECK(ChangedSlotCount(base, staged) == 0);
        staged.SetPassthrough(1);                         // un-hide slot 1
        CHECK(ChangedSlotCount(base, staged) == 1);
    }

    {  // ToggleHideSlot round trip returns a styled slot to its style -
        // the Apply-cost regression: Hide then Show must net zero cost.
        Outfit base;
        base.SetStyle(2, StyleRefKey{ "Armors.esp", 0x800 });   // committed styled slot
        Outfit staged = base;
        CHECK(ChangedSlotCount(base, staged) == 0);

        ToggleHideSlot(staged, 2);                              // Hide
        CHECK(staged.EntryFor(2).kind == SlotEntry::Kind::kHide);
        CHECK(staged.EntryFor(2).style ==
              (StyleRefKey{ "Armors.esp", 0x800 }));            // covered style travels with outfit
        CHECK(ChangedSlotCount(base, staged) == 1);             // hiding is a real change

        ToggleHideSlot(staged, 2);                              // Show
        CHECK(staged.EntryFor(2).kind == SlotEntry::Kind::kStyle);
        CHECK(staged.EntryFor(2).style == (StyleRefKey{ "Armors.esp", 0x800 }));
        CHECK(ChangedSlotCount(base, staged) == 0);             // cost reset to zero
    }

    {  // switching tabs is not a pending edit: the frame-start snapshot may
        CHECK(PendingCost(/*hasPendingEdits*/ false,
                          /*charging*/ true,
                          /*changedSlots*/ 4,
                          /*costPerSlot*/ 100,
                          /*changedDyes*/ 3,
                          /*costPerDye*/ 50,
                          /*changedLooks*/ 2,
                          /*costPerLook*/ 100) == 0);
        CHECK(PendingCost(/*hasPendingEdits*/ true,
                          /*charging*/ true,
                          /*changedSlots*/ 4,
                          /*costPerSlot*/ 100,
                          /*changedDyes*/ 0,
                          /*costPerDye*/ 50,
                          /*changedLooks*/ 0,
                          /*costPerLook*/ 100) == 400);
        CHECK(PendingCost(/*hasPendingEdits*/ true,
                          /*charging*/ false,
                          /*changedSlots*/ 4,
                          /*costPerSlot*/ 100,
                          /*changedDyes*/ 3,
                          /*costPerDye*/ 50,
                          /*changedLooks*/ 2,
                          /*costPerLook*/ 100) == 0);
    }

    {  // dye channels are billed alongside slots, and either term can carry the
       // whole bill on its own. A dye-only edit changes no slot at all, so
       // pricing slots alone made recolouring a whole outfit free.
        CHECK(PendingCost(true, true, 0, 100, 3, 50, 0, 100) == 150);   // dye only
        CHECK(PendingCost(true, true, 4, 100, 3, 50, 0, 100) == 550);   // both terms
        CHECK(PendingCost(true, true, 4, 100, 3, 0, 0, 100) == 400);
        CHECK(PendingCost(true, true, 4, 0, 3, 50, 0, 100) == 150);
        CHECK(PendingCost(true, true, 32, 4294967295u, 256, 4294967295u, 0, 0) ==
              std::uint64_t(32) * 4294967295u + std::uint64_t(256) * 4294967295u);
    }

    {  // ---- the third term: a look ----------------------------------------
        CHECK(PendingCost(true, true, 0, 100, 0, 50, 1, 100) == 100);  // look only
        CHECK(PendingCost(true, true, 2, 100, 1, 50, 3, 100) == 200 + 50 + 300);
        CHECK(PendingCost(true, true, 0, 100, 0, 50, 3, 0) == 0);
        // And a look costs nothing when there is no pending edit or no charge,
        // exactly like the other two.
        CHECK(PendingCost(false, true, 0, 100, 0, 50, 3, 100) == 0);
        CHECK(PendingCost(true, false, 0, 100, 0, 50, 3, 100) == 0);
    }

    {  // ---- what counts as a look -----------------------------------------
        OS::Outfit base, staged;
        CHECK(OS::ChangedLookCount(base, staged) == 0);

        staged.obodyPreset = "CBBE Curvy";
        CHECK(OS::ChangedLookCount(base, staged) == 1);
        staged.orefit = static_cast<OS::ORefitMode>(1);
        CHECK(OS::ChangedLookCount(base, staged) == 1);

        staged.hair = OS::HairMode::kHide;                      // visibility
        CHECK(OS::ChangedLookCount(base, staged) == 2);
        staged.hairStyle = OS::StyleRefKey{ "Hair.esp", 0x99u };
        CHECK(OS::ChangedLookCount(base, staged) == 3);
        staged.hairTint.set = true;
        staged.hairTint.r   = 40;
        CHECK(OS::ChangedLookCount(base, staged) == 4);
        staged.eyes = OS::StyleRefKey{ "Eyes.esp", 0x11u };
        CHECK(OS::ChangedLookCount(base, staged) == 5);
        staged.brows = OS::StyleRefKey{ "Brows.esp", 0x22u };
        CHECK(OS::ChangedLookCount(base, staged) == 6);
        staged.eyeTint.set = true;
        staged.eyeTint.g   = 176;
        CHECK(OS::ChangedLookCount(base, staged) == 7);
        staged.scleraTint.set = true;
        staged.scleraTint.r   = 200;
        CHECK(OS::ChangedLookCount(base, staged) == 8);
        staged.eyeTint2.set = true;
        staged.eyeTint2.b   = 90;
        CHECK(OS::ChangedLookCount(base, staged) == 9);

        // Symmetric: editing a value back to the committed one stops costing.
        OS::Outfit same = staged;
        CHECK(OS::ChangedLookCount(staged, same) == 0);

        // And putting it back is free, the rule every dimension here follows.
        OS::Outfit reverted   = staged;
        reverted.eyeTint2     = OS::HairTint{};
        CHECK(OS::ChangedLookCount(staged, reverted) == 0);
    }

    {  // ---- putting something back is free --------------------------------
        OS::Outfit dressed;
        dressed.obodyPreset = "CBBE Curvy";
        dressed.hairStyle   = OS::StyleRefKey{ "Hair.esp", 0x99u };
        dressed.eyes        = OS::StyleRefKey{ "Eyes.esp", 0x11u };
        dressed.brows       = OS::StyleRefKey{ "Brows.esp", 0x22u };
        dressed.hair        = OS::HairMode::kHide;
        dressed.hairTint.set = true;
        dressed.hairTint.r   = 40;
        // Six dimensions in, six units.
        CHECK(OS::ChangedLookCount(OS::Outfit{}, dressed) == 6);

        OS::Outfit bare;
        CHECK(OS::ChangedLookCount(dressed, bare) == 0);

        // One at a time, so a partial revert is free per dimension rather than
        // only when everything goes at once.
        OS::Outfit dropHair = dressed;
        dropHair.hairStyle  = OS::StyleRefKey{};
        CHECK(OS::ChangedLookCount(dressed, dropHair) == 0);

        OS::Outfit swapped = dressed;
        swapped.hairStyle  = OS::StyleRefKey{ "Hair.esp", 0xAAu };
        CHECK(OS::ChangedLookCount(dressed, swapped) == 1);
        CHECK(OS::ChangedLookCount(dropHair, dressed) == 1);
    }

    {  // ---- and the same rule for slots -----------------------------------
       // Two counts, and they must not be merged
        OS::Outfit base, staged;
        base.SetStyle(2, OS::StyleRefKey{ "A.esp", 0x1u });
        base.SetHide(3);

        staged = base;
        staged.SetPassthrough(2);
        staged.SetPassthrough(3);
        CHECK(OS::ChangedSlotCount(base, staged) == 2);   // Apply stays live
        CHECK(OS::BillableSlotCount(base, staged) == 0);  // and costs nothing

        // Styling a bare slot costs.
        OS::Outfit dressUp;
        dressUp.SetStyle(5, OS::StyleRefKey{ "B.esp", 0x2u });
        CHECK(OS::BillableSlotCount(OS::Outfit{}, dressUp) == 1);

        // Hiding is not revealing. Hiding a slot is a deliberate look, so it is
        // billed; it is only the return to real gear that is free.
        OS::Outfit hideOne;
        hideOne.SetHide(5);
        CHECK(OS::BillableSlotCount(OS::Outfit{}, hideOne) == 1);

        OS::Outfit swapped = dressUp;
        swapped.SetStyle(5, OS::StyleRefKey{ "B.esp", 0x3u });
        CHECK(OS::BillableSlotCount(dressUp, swapped) == 1);
    }

    {  // ToggleHideSlot on a passthrough slot round-trips to passthrough
        Outfit o;
        ToggleHideSlot(o, 5);                                   // Hide
        CHECK(o.EntryFor(5).kind == SlotEntry::Kind::kHide);
        CHECK(o.EntryFor(5).style.Empty());
        ToggleHideSlot(o, 5);                                   // Show
        CHECK(o.EntryFor(5).kind == SlotEntry::Kind::kPassthrough);
    }

    {
        Outfit o;
        o.SetStyle(3, StyleRefKey{ "a.esp", 0x1 });
        ToggleHideSlot(o, 3);                                   // Hide (retain A)
        o.SetStyle(3, StyleRefKey{ "b.esp", 0x2 });            // pick B from browser
        ToggleHideSlot(o, 3);                                   // Hide (retain B)
        ToggleHideSlot(o, 3);                                   // Show -> B, not A
        CHECK(o.EntryFor(3).style == (StyleRefKey{ "b.esp", 0x2 }));
    }

    {  // Hide All / Show All is a lossless round trip (it once cleared every
       // slot instead, and no Show could bring one back). Styles come back, and
       // so do the dyes painting them.
        Outfit              o;
        const std::uint32_t bits = (1u << 2) | (1u << 3) | (1u << 5);
        o.SetStyle(2, StyleRefKey{ "a.esp", 0x1 });
        o.SetStyle(3, StyleRefKey{ "b.esp", 0x2 });
        o.SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 10, 20, 30 });
        // Slot 5 is left passthrough on purpose: the round trip has to survive
        // a mask naming a slot that was never dressed.
        CHECK(!AllSlotsHidden(o, bits));
        HideSlots(o, bits);
        CHECK(AllSlotsHidden(o, bits));
        ShowSlots(o, bits);
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kStyle);
        CHECK(o.EntryFor(2).style == (StyleRefKey{ "a.esp", 0x1 }));
        CHECK(o.EntryFor(3).style == (StyleRefKey{ "b.esp", 0x2 }));
        CHECK(o.EntryFor(5).kind == SlotEntry::Kind::kPassthrough);
        CHECK(o.DyeFor(2).channels[0] == (DyeChannel{ true, 10, 20, 30 }));
    }

    {  // A second Show All press is a no-op, not a Hide All on what the first
       // one just revealed. ShowSlots moves only slots that are hidden.
        Outfit              o;
        const std::uint32_t bits = (1u << 2) | (1u << 3);
        o.SetStyle(2, StyleRefKey{ "a.esp", 0x1 });
        HideSlots(o, bits);
        ShowSlots(o, bits);
        ShowSlots(o, bits);
        CHECK(o.EntryFor(2).style == (StyleRefKey{ "a.esp", 0x1 }));
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kStyle);
        CHECK(o.EntryFor(3).kind == SlotEntry::Kind::kPassthrough);
    }

    {  // The mask is obeyed: a slot outside it is never touched by either arm.
        Outfit o;
        o.SetStyle(7, StyleRefKey{ "keep.esp", 0x9 });
        HideSlots(o, 1u << 2);
        CHECK(o.EntryFor(7).kind == SlotEntry::Kind::kStyle);
        ShowSlots(o, 1u << 2);
        CHECK(o.EntryFor(7).style == (StyleRefKey{ "keep.esp", 0x9 }));
        // An empty mask says every named slot is hidden, vacuously, which is
        // what the button wants: no editable rows means nothing to show.
        CHECK(AllSlotsHidden(o, 0));
    }

    {  // EditHistory: linear undo/redo over staged-outfit snapshots
        EditHistory h;
        Outfit      a;                                          // baseline (empty)
        h.Reset(a);
        CHECK(h.Size() == 1);
        CHECK(!h.CanUndo());
        CHECK(!h.CanRedo());

        Outfit b = a;
        b.SetStyle(2, StyleRefKey{ "m.esp", 0x1 });
        h.Record(b);
        CHECK(h.CanUndo());
        CHECK(!h.CanRedo());

        Outfit c = b;
        c.SetStyle(7, StyleRefKey{ "m.esp", 0x2 });
        h.Record(c);
        CHECK(h.Size() == 3);

        CHECK(ChangedSlotCount(h.Undo(), b) == 0);              // walk back to b
        CHECK(h.CanRedo());
        CHECK(ChangedSlotCount(h.Undo(), a) == 0);              // ...then to a
        CHECK(!h.CanUndo());
        CHECK(ChangedSlotCount(h.Undo(), a) == 0);              // undo past start is a no-op
        CHECK(ChangedSlotCount(h.Redo(), b) == 0);              // forward to b
        CHECK(ChangedSlotCount(h.Redo(), c) == 0);              // ...then c
        CHECK(!h.CanRedo());
        CHECK(ChangedSlotCount(h.Redo(), c) == 0);              // redo past end is a no-op
    }

    {
        EditHistory h;
        Outfit      a;
        h.Reset(a);
        Outfit b = a;
        b.SetStyle(2, StyleRefKey{ "m.esp", 0x1 });
        h.Record(b);
        h.Record(b);                                            // same slots - no new entry
        CHECK(h.Size() == 2);

        h.Undo();                                               // back to a; b is now a redo
        CHECK(h.CanRedo());
        Outfit d = a;
        d.SetStyle(5, StyleRefKey{ "m.esp", 0x9 });
        h.Record(d);                                            // a fresh branch drops the b redo
        CHECK(!h.CanRedo());
        CHECK(ChangedSlotCount(h.Current(), d) == 0);
    }

    {
        EditHistory h;
        Outfit      o;
        h.Reset(o);
        for (std::uint32_t i = 1; i <= EditHistory::kCap + 5; ++i) {
            o.SetStyle(2, StyleRefKey{ "m.esp", i });          // each edit distinct
            h.Record(o);
        }
        CHECK(h.Size() == EditHistory::kCap);
        CHECK(h.CanUndo());
        CHECK(!h.CanRedo());
        CHECK(ChangedSlotCount(h.Current(), o) == 0);           // newest state intact at the cursor
    }

    {  // FavoriteSet: toggle / contains / add / remove
        FavoriteSet       fs;
        const StyleRefKey k1{ "Armors.esp", 0x800 };
        const StyleRefKey k2{ "Other.esp", 0x14 };
        CHECK(!fs.Contains(k1));
        CHECK(fs.Toggle(k1) == true);                           // starred
        CHECK(fs.Contains(k1));
        CHECK(fs.Size() == 1);
        CHECK(fs.Toggle(k1) == false);                          // un-starred
        CHECK(!fs.Contains(k1));
        CHECK(fs.Size() == 0);

        fs.Add(k1);
        fs.Add(k2);
        fs.Add(k1);                                             // idempotent add
        CHECK(fs.Size() == 2);
        fs.Remove(k2);
        CHECK(fs.Size() == 1);
        CHECK(fs.Contains(k1));
        CHECK(!fs.Contains(k2));

        CHECK(fs.Toggle(StyleRefKey{}) == false);               // empty key never stored
        CHECK(!fs.Contains(StyleRefKey{}));
        CHECK(fs.Size() == 1);

        CHECK(FavoriteSet::KeyLine(k1) == std::string("Armors.esp|2048"));  // 0x800 == 2048
    }

    {  // FavoriteSet: keys for things with no form behind them (OBody presets)
        FavoriteSet fs;
        const auto  body = FavoriteSet::NamedKeyLine("body", "CBBE Curvy");

        CHECK(body == std::string("@body|CBBE Curvy"));
        CHECK(!fs.ContainsLine(body));
        CHECK(fs.ToggleLine(body));
        CHECK(fs.ContainsLine(body));
        CHECK(!fs.ToggleLine(body));
        CHECK(!fs.ContainsLine(body));

        const StyleRefKey trap{ "body", 0 };  // KeyLine -> "body|0"
        fs.ToggleLine(FavoriteSet::NamedKeyLine("body", "0"));
        CHECK(!fs.Contains(trap));
        CHECK(fs.ContainsLine("@body|0"));

        // Both kinds live in one file and survive the round trip together.
        FavoriteSet mixed;
        mixed.Add(StyleRefKey{ "Armors.esp", 0x800 });
        mixed.ToggleLine(FavoriteSet::NamedKeyLine("body", "Vanilla"));
        FavoriteSet loaded;
        loaded.LoadLines(mixed.Serialize());
        CHECK(loaded.Size() == 2);
        CHECK(loaded.Contains(StyleRefKey{ "Armors.esp", 0x800 }));
        CHECK(loaded.ContainsLine("@body|Vanilla"));

        // An empty line is not a key, however it arrives.
        CHECK(!fs.ToggleLine(""));
        CHECK(!fs.ContainsLine(""));
    }

    {  // weapon entries: set/get style, hide, passthrough per class (weapon
       // transmog stage 1) - same SlotEntry kind as armor, separate array
        Outfit o;
        o.SetWeaponStyle(WeaponClass::Sword, StyleRefKey{ "Weapons.esp", 0x900 });
        CHECK(o.WeaponEntryFor(WeaponClass::Sword).kind == SlotEntry::Kind::kStyle);
        CHECK(o.WeaponEntryFor(WeaponClass::Sword).style.localFormID == 0x900);
        CHECK(o.WeaponEntryFor(WeaponClass::Bow).kind == SlotEntry::Kind::kPassthrough);

        o.SetWeaponHide(WeaponClass::Bow);
        CHECK(o.WeaponEntryFor(WeaponClass::Bow).kind == SlotEntry::Kind::kHide);
        CHECK(o.WeaponEntryFor(WeaponClass::Sword).kind == SlotEntry::Kind::kStyle);  // unaffected

        o.SetWeaponPassthrough(WeaponClass::Sword);
        CHECK(o.WeaponEntryFor(WeaponClass::Sword).kind == SlotEntry::Kind::kPassthrough);
    }

    {  // Same-class dual wield: old Both remains the fallback; each hand can
       // override independently, including explicit real-weapon passthrough.
        Outfit o;
        o.SetWeaponStyle(WeaponClass::Sword, { "Both.esp", 1 });
        CHECK(o.ResolvedWeaponEntryFor(WeaponClass::Sword, WeaponHand::Right).style.modName ==
              "Both.esp");
        CHECK(o.ResolvedWeaponEntryFor(WeaponClass::Sword, WeaponHand::Left).style.modName ==
              "Both.esp");
        CHECK(!o.WeaponOverrideFor(WeaponClass::Sword, WeaponHand::Right));

        o.SetWeaponStyle(WeaponClass::Sword, { "Right.esp", 2 }, WeaponHand::Right);
        o.SetWeaponPassthrough(WeaponClass::Sword, WeaponHand::Left);
        CHECK(o.ResolvedWeaponEntryFor(WeaponClass::Sword, WeaponHand::Right).style.modName ==
              "Right.esp");
        CHECK(o.WeaponOverrideFor(WeaponClass::Sword, WeaponHand::Left).has_value());
        CHECK(o.ResolvedWeaponEntryFor(WeaponClass::Sword, WeaponHand::Left).kind ==
              SlotEntry::Kind::kPassthrough);
        CHECK(AnyWeaponEntry(o));

        o.ClearWeaponHandOverride(WeaponClass::Sword, WeaponHand::Left);
        CHECK(!o.WeaponOverrideFor(WeaponClass::Sword, WeaponHand::Left));
        CHECK(o.ResolvedWeaponEntryFor(WeaponClass::Sword, WeaponHand::Left).style.modName ==
              "Both.esp");

        o.SetWeaponStyleForSelection(
            WeaponClass::Sword, { "NewBoth.esp", 3 }, WeaponHand::Both);
        CHECK(!o.WeaponOverrideFor(WeaponClass::Sword, WeaponHand::Right));
        CHECK(!o.WeaponOverrideFor(WeaponClass::Sword, WeaponHand::Left));
        CHECK(o.ResolvedWeaponEntryFor(
                  WeaponClass::Sword, WeaponHand::Right).style.modName ==
              "NewBoth.esp");
        CHECK(o.ResolvedWeaponEntryFor(
                  WeaponClass::Sword, WeaponHand::Left).style.modName ==
              "NewBoth.esp");

        o.SetWeaponStyle(
            WeaponClass::Sword, { "RightAgain.esp", 4 }, WeaponHand::Right);
        o.SetWeaponPassthroughForSelection(
            WeaponClass::Sword, WeaponHand::Both);
        CHECK(!o.WeaponOverrideFor(WeaponClass::Sword, WeaponHand::Right));
        CHECK(o.ResolvedWeaponEntryFor(
                  WeaponClass::Sword, WeaponHand::Right).kind ==
              SlotEntry::Kind::kPassthrough);
    }

    {  // Lore cost counts Both once and each optional hand override once.
        Outfit base;
        Outfit edited = base;
        edited.SetWeaponStyle(WeaponClass::Sword, { "Both.esp", 1 });
        CHECK(ChangedSlotCount(base, edited) == 1);
        edited.SetWeaponStyle(WeaponClass::Sword, { "Right.esp", 2 }, WeaponHand::Right);
        CHECK(ChangedSlotCount(base, edited) == 2);
        edited.SetWeaponPassthrough(WeaponClass::Sword, WeaponHand::Left);
        CHECK(ChangedSlotCount(base, edited) == 3);
        edited.ClearWeaponHandOverride(WeaponClass::Sword, WeaponHand::Right);
        CHECK(ChangedSlotCount(base, edited) == 2);
    }

    {
        Outfit o;
        o.SetWeaponStyle(WeaponClass::Bow, StyleRefKey{ "b.esp", 0x22 });
        o.SetWeaponStyle(WeaponClass::Dagger, StyleRefKey{ "a.esp", 0x11 });
        o.SetWeaponHide(WeaponClass::Mace);   // must not be visited
        std::vector<WeaponClass> classes;
        std::vector<StyleRefKey> keys;
        o.ForEachWeaponStyle([&](WeaponClass c, const StyleRefKey& k) {
            classes.push_back(c);
            keys.push_back(k);
        });
        CHECK(classes.size() == 2);
        CHECK(classes == (std::vector<WeaponClass>{ WeaponClass::Dagger, WeaponClass::Bow }));
        CHECK(keys[0] == (StyleRefKey{ "a.esp", 0x11 }));
        CHECK(keys[1] == (StyleRefKey{ "b.esp", 0x22 }));

        int count = 0;
        Outfit empty;
        empty.ForEachWeaponStyle([&](WeaponClass, const StyleRefKey&) { ++count; });
        CHECK(count == 0);
    }

    {  // ChangedSlotCount: weapon diffs count exactly like armor diffs
        Outfit base;
        base.SetWeaponStyle(WeaponClass::Sword, StyleRefKey{ "a.esp", 0x10 });
        Outfit staged = base;
        CHECK(ChangedSlotCount(base, staged) == 0);                          // identical
        staged.SetWeaponStyle(WeaponClass::Sword, StyleRefKey{ "a.esp", 0x11 });  // different key
        CHECK(ChangedSlotCount(base, staged) == 1);
        staged.SetWeaponStyle(WeaponClass::Sword, StyleRefKey{ "a.esp", 0x10 });  // back to baseline
        CHECK(ChangedSlotCount(base, staged) == 0);
        staged.SetWeaponHide(WeaponClass::Bow);                               // new weapon-only change
        CHECK(ChangedSlotCount(base, staged) == 1);
    }

    {  // ChangedSlotCount: armor and weapon diffs accumulate independently
        Outfit base;
        base.SetStyle(2, StyleRefKey{ "arm.esp", 0x1 });
        base.SetWeaponStyle(WeaponClass::Bow, StyleRefKey{ "wpn.esp", 0x2 });
        Outfit staged = base;
        CHECK(ChangedSlotCount(base, staged) == 0);
        staged.SetHide(2);                        // armor change
        staged.SetWeaponHide(WeaponClass::Bow);    // weapon change
        CHECK(ChangedSlotCount(base, staged) == 2);
    }

    {  // armor-only outfits are unaffected: default (all-passthrough) weapon
       // arrays compare equal and contribute nothing to ChangedSlotCount
        Outfit base;
        base.SetStyle(1, StyleRefKey{ "arm.esp", 0x1 });
        base.SetHide(4);
        Outfit staged = base;
        CHECK(ChangedSlotCount(base, staged) == 0);            // identical armor, untouched weapons
        staged.SetStyle(1, StyleRefKey{ "arm.esp", 0x2 });      // armor-only edit
        CHECK(ChangedSlotCount(base, staged) == 1);             // weapons contribute nothing extra
    }

    {  // EditHistory: weapon-only edits are recorded, and Undo restores the
       // previous weapon entry (undo extended to the weapon dimension)
        EditHistory h;
        Outfit      a;                                          // baseline (empty)
        h.Reset(a);
        CHECK(!h.CanUndo());

        Outfit b = a;
        b.SetWeaponStyle(WeaponClass::Crossbow, StyleRefKey{ "w.esp", 0x1 });
        h.Record(b);
        CHECK(h.CanUndo());
        CHECK(h.Current().WeaponEntryFor(WeaponClass::Crossbow).style ==
              (StyleRefKey{ "w.esp", 0x1 }));

        Outfit c = b;
        c.SetWeaponHide(WeaponClass::Crossbow);
        h.Record(c);
        CHECK(h.Current().WeaponEntryFor(WeaponClass::Crossbow).kind == SlotEntry::Kind::kHide);

        const Outfit& undone = h.Undo();
        CHECK(undone.WeaponEntryFor(WeaponClass::Crossbow).kind == SlotEntry::Kind::kStyle);
        CHECK(undone.WeaponEntryFor(WeaponClass::Crossbow).style == (StyleRefKey{ "w.esp", 0x1 }));
    }

    {  // HairDiffers, and EditHistory recording a hair-only edit. Hair is not a
       // slot, so ChangedSlotCount must stay blind to it (the lore-mode Apply is billed per slot and a hair toggle is
       // free), while everything that has to REACT to it must not be
        Outfit a;
        Outfit b = a;
        b.hair   = HairMode::kHide;

        CHECK(HairDiffers(a, b));
        CHECK(!HairDiffers(a, a));
        CHECK(!HairDiffers(b, b));
        // The billing predicate stays blind: a hair toggle costs nothing.
        CHECK(ChangedSlotCount(a, b) == 0);
        CHECK(!BodyDiffers(a, b));

        EditHistory h;
        h.Reset(a);
        CHECK(!h.CanUndo());
        h.Record(b);
        CHECK(h.CanUndo());
        CHECK(h.Current().hair == HairMode::kHide);
        CHECK(h.Undo().hair == HairMode::kAuto);

        EditHistory h2;
        h2.Reset(b);
        h2.Record(b);
        CHECK(!h2.CanUndo());
    }

    {
        Outfit a;
        Outfit b   = a;
        b.hairTint = HairTint{ true, 200, 40, 90 };

        CHECK(HairTintDiffers(a, b));
        CHECK(!HairTintDiffers(a, a));
        CHECK(!HairTintDiffers(b, b));

        Outfit c   = b;
        c.hairTint = HairTint{ true, 200, 40, 91 };  // blue alone
        CHECK(HairTintDiffers(b, c));
        Outfit c2   = b;
        c2.hairTint = HairTint{ true, 201, 40, 90 };  // red alone
        CHECK(HairTintDiffers(b, c2));
        Outfit c3   = b;
        c3.hairTint = HairTint{ true, 200, 41, 90 };  // green alone
        CHECK(HairTintDiffers(b, c3));
        Outfit d   = b;
        d.hairTint = HairTint{ false, 200, 40, 90 };
        CHECK(HairTintDiffers(b, d));

        Outfit e   = a;
        e.hairTint = HairTint{ false, 1, 2, 3 };
        CHECK(!HairTintDiffers(a, e));

        // The billing predicate stays blind, and this is not a body edit.
        CHECK(ChangedSlotCount(a, b) == 0);
        CHECK(!BodyDiffers(a, b));

        EditHistory h;
        h.Reset(a);
        CHECK(!h.CanUndo());
        h.Record(b);
        CHECK(h.CanUndo());
        CHECK(h.Current().hairTint.set);
        CHECK(h.Current().hairTint.r == 200);
        CHECK(!h.Undo().hairTint.set);

        EditHistory h2;
        h2.Reset(b);
        h2.Record(b);
        CHECK(!h2.CanUndo());
    }

    {  // EyeTint: the per-outfit eye colour, the same split hairTint carries
        Outfit a;
        Outfit b  = a;
        b.eyeTint = HairTint{ true, 0, 176, 0 };

        CHECK(EyeTintDiffers(a, b));
        CHECK(!EyeTintDiffers(a, a));
        CHECK(!EyeTintDiffers(b, b));

        // The enable flag is part of the identity.
        Outfit d  = b;
        d.eyeTint = HairTint{ false, 0, 176, 0 };
        CHECK(EyeTintDiffers(b, d));

        Outfit e  = a;
        e.eyeTint = HairTint{ false, 1, 2, 3 };
        CHECK(!EyeTintDiffers(a, e));

        Outfit f   = b;
        f.eyeBlend = 3;
        CHECK(EyeTintDiffers(b, f));

        Outfit g   = a;
        g.eyeBlend = 3;
        CHECK(!EyeTintDiffers(a, g));

        // Not a slot and not a body edit; the refresh and the bill both have
        // their own terms for it.
        CHECK(ChangedSlotCount(a, b) == 0);
        CHECK(!BodyDiffers(a, b));

        EditHistory h;
        h.Reset(a);
        CHECK(!h.CanUndo());
        h.Record(b);
        CHECK(h.CanUndo());
        CHECK(h.Current().eyeTint.set);
        CHECK(h.Current().eyeTint.g == 176);
        CHECK(!h.Undo().eyeTint.set);

        EditHistory h2;
        h2.Reset(b);
        h2.Record(b);
        CHECK(!h2.CanUndo());
    }

    {
        const std::uint8_t pool[] = {
            0,   0,   0,    // 0 black
            255, 255, 255,  // 1 white
            200, 40,  90,   // 2 crimson
            10,  200, 10,   // 3 green
        };

        // Exact match wins outright.
        CHECK(NearestColorIndex(200, 40, 90, pool) == 2);
        CHECK(NearestColorIndex(0, 0, 0, pool) == 0);

        // A near miss lands on its neighbour, not on something else.
        CHECK(NearestColorIndex(198, 44, 88, pool) == 2);
        CHECK(NearestColorIndex(250, 250, 240, pool) == 1);

        // Empty pool has no answer, and the caller must handle that rather than
        // index a sentinel.
        CHECK(NearestColorIndex(1, 2, 3, std::span<const std::uint8_t>{}) ==
              kNoColorMatch);

        const std::uint8_t malformed[] = { 1, 2, 3, 4 };
        CHECK(NearestColorIndex(1, 2, 3, malformed) == kNoColorMatch);

        // A single-candidate pool always answers with it, however far away.
        const std::uint8_t one[] = { 7, 7, 7 };
        CHECK(NearestColorIndex(255, 0, 255, one) == 0);

        const std::uint8_t tie[] = { 100, 0, 0, 100, 0, 0 };
        CHECK(NearestColorIndex(100, 0, 0, tie) == 0);

        const std::uint8_t greenOnly[] = {
            50, 0,  50,   // 0 - r/b match the query, g does not
            50, 10, 50,   // 1 - exact match on all three channels
        };
        CHECK(NearestColorIndex(50, 10, 50, greenOnly) == 1);

        const std::uint8_t weighted[] = {
            138, 128, 128,  // 0: +10 red only
            128, 136, 128,  // 1: +8 green only
        };
        CHECK(NearestColorIndex(128, 128, 128, weighted) == 0);
    }

    {  // AnyWeaponEntry: the predicate behind the session's weapon fast path.
       // A false here is a silently dead feature, so pin every kind and the
       // full class range - and pin that armor styling alone never trips it.
        Outfit o;
        CHECK(!AnyWeaponEntry(o));  // fresh outfit: all-passthrough

        o.SetStyle(0, StyleRefKey{ "a.esp", 0x1 });  // armor is a separate dimension
        o.SetHide(5);
        CHECK(!AnyWeaponEntry(o));

        o.SetWeaponStyle(WeaponClass::Sword, StyleRefKey{ "w.esp", 0x1 });
        CHECK(AnyWeaponEntry(o));
        o.SetWeaponPassthrough(WeaponClass::Sword);
        CHECK(!AnyWeaponEntry(o));

        o.SetWeaponHide(WeaponClass::Bow);  // hiding is styling too
        CHECK(AnyWeaponEntry(o));
        o.SetWeaponPassthrough(WeaponClass::Bow);
        CHECK(!AnyWeaponEntry(o));

        // Every class must be seen - a loop that stops short (or a class
        // appended past the count) would strand the last ones as dead.
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto c = static_cast<WeaponClass>(i);
            Outfit     one;
            one.SetWeaponStyle(c, StyleRefKey{ "w.esp", 0x1 });
            CHECK(AnyWeaponEntry(one));
        }
    }

    {
        FavoriteSet fs;
        fs.Add(StyleRefKey{ "a.esp", 0x1 });
        fs.Add(StyleRefKey{ "b.esp", 0x2 });

        FavoriteSet fs2;
        fs2.LoadLines(fs.Serialize());
        CHECK(fs2.Size() == 2);
        CHECK(fs2.Contains(StyleRefKey{ "a.esp", 0x1 }));
        CHECK(fs2.Contains(StyleRefKey{ "b.esp", 0x2 }));

        FavoriteSet fs3;
        fs3.LoadLines("a.esp|1\r\n\r\nb.esp|2\n");             // CRLF, blank line, trailing NL
        CHECK(fs3.Size() == 2);
        CHECK(fs3.Contains(StyleRefKey{ "a.esp", 0x1 }));
        CHECK(fs3.Contains(StyleRefKey{ "b.esp", 0x2 }));

        FavoriteSet fs4;
        fs4.LoadLines("");                                      // empty blob clears
        CHECK(fs4.Size() == 0);
    }

    {  // Preset browsing hides only render objects that can spoil an outfit
       // preview: shield plus every weapon/quiver biped object. The mask is
       // transient and never becomes an Outfit entry.
        const auto mask = PresetPreviewPolicy::kSuppressedBipedObjects;
        CHECK((mask & (1ull << kBitShield)) != 0);
        for (std::uint32_t slot = 32; slot <= 41; ++slot) {
            CHECK((mask & (1ull << slot)) != 0);
        }
        CHECK((mask & (1ull << kBitBody)) == 0);
        CHECK((mask & (1ull << 31)) == 0);
        CHECK(PresetPreviewPolicy::PresetBrowsingSuppressedBipedObjects(false) == mask);
        CHECK(PresetPreviewPolicy::PresetBrowsingSuppressedBipedObjects(true) == 0);
    }

    {  // dye storage round trips through the outfit
        Outfit o;
        CHECK(!o.AnyDye());
        CHECK(!o.DyeFor(2).channels[0].set);

        o.SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 10, 20, 30 });
        CHECK(o.AnyDye());
        CHECK(o.DyeFor(2).channels[0].set);
        CHECK(o.DyeFor(2).channels[0].r == 10);
        CHECK(o.DyeFor(2).channels[0].g == 20);
        CHECK(o.DyeFor(2).channels[0].b == 30);
        CHECK(!o.DyeFor(2).channels[1].set);
        CHECK(!o.DyeFor(3).channels[0].set);

        o.SetDye(kBitCount, DyeChannelId::kPrimary, DyeChannel{ true, 1, 1, 1 });
        CHECK(o.DyeFor(kBitCount).channels[0].set == false);  // out of range is inert
    }

    {  // ClearDye drops the whole slot, every channel, and touches no other
        Outfit o;
        for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
            o.SetDye(2, static_cast<DyeChannelId>(c),
                     DyeChannel{ true, static_cast<std::uint8_t>(c), 0, 0 });
        }
        o.SetDye(3, DyeChannelId::kPrimary, DyeChannel{ true, 7, 7, 7 });

        o.ClearDye(2);
        CHECK(!o.DyeFor(2).Any());
        CHECK(o.DyeFor(3).channels[0].set);   // the neighbour is not collateral
        o.ClearDye(kBitCount);                // out of range is inert, not a write
        CHECK(o.DyeFor(3).channels[0].set);
    }

    {
        Outfit o;
        o.SetStyle(2, StyleRefKey{ "Armors.esp", 0x800 });
        o.SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 10, 20, 30 });
        o.SetDye(2, static_cast<DyeChannelId>(4), DyeChannel{ true, 4, 4, 4 });
        o.SetStyle(3, StyleRefKey{ "Armors.esp", 0x801 });
        o.SetDye(3, DyeChannelId::kPrimary, DyeChannel{ true, 1, 2, 3 });

        ClearSlot(o, 2);
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kPassthrough);
        CHECK(!o.DyeFor(2).Any());
        CHECK(o.EntryFor(3).kind == SlotEntry::Kind::kStyle);  // one slot only
        CHECK(o.DyeFor(3).channels[0].set);

        ClearSlot(o, kBitCount);                               // out of range is inert
        CHECK(o.DyeFor(3).channels[0].set);
    }

    {  // The clear and the dye clear are one undo step. History records whole
        Outfit base;
        base.SetStyle(2, StyleRefKey{ "Armors.esp", 0x800 });
        base.SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 10, 20, 30 });

        EditHistory h;
        h.Reset(base);

        Outfit staged = base;
        ClearSlot(staged, 2);
        h.Record(staged);
        CHECK(h.Size() == 2);  // One entry for the pair, not one each

        const Outfit& undone = h.Undo();
        CHECK(undone.EntryFor(2).kind == SlotEntry::Kind::kStyle);
        CHECK(undone.DyeFor(2).channels[0].set);
        CHECK(undone.DyeFor(2).channels[0].r == 10);

        const Outfit& redone = h.Redo();
        CHECK(redone.EntryFor(2).kind == SlotEntry::Kind::kPassthrough);
        CHECK(!redone.DyeFor(2).Any());
    }

    {  // A within-slot swap arrives undyed, and swapping back restores.
        Outfit o;
        o.SetStyle(2, StyleRefKey{ "a.esp", 0x1 });
        o.SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 10, 20, 30 });
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[2] = (1u << 2);

        const auto cleared =
            AssignStyleWithCoverage(o, 2, StyleRefKey{ "b.esp", 0x2 }, (1u << 2), cov);

        CHECK(cleared == 0);
        CHECK(o.EntryFor(2).style.modName == "b.esp");
        CHECK(!o.DyeFor(2).Any());  // b arrives in its own colours

        // And the first piece's colour is parked, not destroyed. This is the
        // half that makes the reversal safe: a restyle loses no colour.
        AssignStyleWithCoverage(o, 2, StyleRefKey{ "a.esp", 0x1 }, (1u << 2), cov);
        CHECK(o.DyeFor(2).channels[0].set);
        CHECK(o.DyeFor(2).channels[0].r == 10);

        AssignStyleWithCoverage(o, 2, StyleRefKey{ "b.esp", 0x2 }, (1u << 2), cov);
        o.SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 40, 50, 60 });
        CHECK(o.DyeFor(2).channels[0].r == 40);
        AssignStyleWithCoverage(o, 2, StyleRefKey{ "a.esp", 0x1 }, (1u << 2), cov);
        CHECK(o.DyeFor(2).channels[0].r == 10);
    }

    {  // An evicted row loses its dye with its style. Not merely tidy: the
       // winner's armature covers this bit too, so the biped's part clone here
       // is the new garment, and a surviving colour would paint the wrong piece.
        Outfit o;
        o.SetStyle(1, StyleRefKey{ "hood.esp", 0x800 });
        o.SetDye(1, DyeChannelId::kPrimary, DyeChannel{ true, 9, 9, 9 });
        o.SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 5, 5, 5 });  // uninvolved
        std::array<std::uint32_t, Outfit::kBitCount> cov{};
        cov[1] = (1u << 1);

        const auto cleared = AssignStyleWithCoverage(
            o, 0, StyleRefKey{ "helm.esp", 0x900 }, (1u << 0) | (1u << 1), cov);

        CHECK(cleared == (1u << 1));
        CHECK(o.EntryFor(1).kind == SlotEntry::Kind::kPassthrough);
        CHECK(!o.DyeFor(1).Any());                   // evicted, so its colour went
        CHECK(o.DyeFor(2).channels[0].set);          // a disjoint slot is untouched
    }

    {  // A HIDE/SHOW round trip is lossless, dye included. Hiding takes
        Outfit o;
        o.SetStyle(2, StyleRefKey{ "Armors.esp", 0x800 });
        o.SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 10, 20, 30 });

        ToggleHideSlot(o, 2);                                   // Hide
        CHECK(o.DyeFor(2).channels[0].set);
        ToggleHideSlot(o, 2);                                   // Show
        CHECK(o.EntryFor(2).kind == SlotEntry::Kind::kStyle);
        CHECK(o.DyeFor(2).channels[0].r == 10);

        // ...and on a slot with nothing styled, where Show lands on
        // kPassthrough. The dye there belongs to the player's real gear.
        Outfit bare;
        bare.SetDye(5, DyeChannelId::kPrimary, DyeChannel{ true, 1, 2, 3 });
        ToggleHideSlot(bare, 5);                                // Hide
        ToggleHideSlot(bare, 5);                                // Show
        CHECK(bare.EntryFor(5).kind == SlotEntry::Kind::kPassthrough);
        CHECK(bare.DyeFor(5).channels[0].set);
    }

    {  // two disabled channels compare equal whatever their leftover bytes hold
        Outfit a, b;
        CHECK(!DyeDiffers(a, b));

        a.SetDye(4, DyeChannelId::kAccent, DyeChannel{ false, 9, 9, 9 });
        b.SetDye(4, DyeChannelId::kAccent, DyeChannel{ false, 1, 2, 3 });
        CHECK(!DyeDiffers(a, b));  // both off: the channels underneath are dead data

        b.SetDye(4, DyeChannelId::kAccent, DyeChannel{ true, 1, 2, 3 });
        CHECK(DyeDiffers(a, b));

        a.SetDye(4, DyeChannelId::kAccent, DyeChannel{ true, 1, 2, 3 });
        CHECK(!DyeDiffers(a, b));

        a.SetDye(4, DyeChannelId::kAccent, DyeChannel{ true, 1, 2, 4 });
        CHECK(DyeDiffers(a, b));
    }

    {  // a dye edit is not a slot change (no gold) but is undoable
        Outfit base;
        Outfit staged = base;
        staged.SetDye(5, DyeChannelId::kPrimary, DyeChannel{ true, 200, 100, 50 });
        CHECK(ChangedSlotCount(base, staged) == 0);  // never billed

        EditHistory h;
        h.Reset(base);
        h.Record(staged);
        CHECK(h.CanUndo());
        CHECK(!DyeDiffers(h.Current(), staged));
        CHECK(!DyeDiffers(h.Undo(), base));
    }

    {  // dyes on different slots differ, both directions. Every assertion
        Outfit a, b;
        a.SetDye(4, DyeChannelId::kPrimary, DyeChannel{ true, 10, 20, 30 });
        b.SetDye(5, DyeChannelId::kPrimary, DyeChannel{ true, 10, 20, 30 });
        CHECK(DyeDiffers(a, b));
        CHECK(DyeDiffers(b, a));
    }

    {  // The "channelsDyed" deed's producer, which was once missing:
        Outfit base;
        Outfit staged = base;
        CHECK(ChangedDyeChannelCount(base, staged) == 0u);  // nothing staged

        staged.SetDye(5, DyeChannelId::kPrimary, DyeChannel{ true, 200, 100, 50 });
        staged.SetDye(5, DyeChannelId::kSecondary, DyeChannel{ true, 1, 2, 3 });
        CHECK(ChangedDyeChannelCount(base, staged) == 2u);  // per channel, not per slot
        CHECK(ChangedSlotCount(base, staged) == 0u);        // and still never billed

        base = staged;
        CHECK(ChangedDyeChannelCount(base, staged) == 0u);

        // Trying a second green on a channel already committed costs one, not
        // two: it is one channel painted, whatever it was before.
        staged.SetDye(5, DyeChannelId::kPrimary, DyeChannel{ true, 0, 255, 0 });
        CHECK(ChangedDyeChannelCount(base, staged) == 1u);

        EditHistory h;
        h.Reset(base);
        h.Record(staged);
        CHECK(ChangedDyeChannelCount(base, h.Current()) == 1u);
        CHECK(ChangedDyeChannelCount(base, h.Undo()) == 0u);
        CHECK(ChangedDyeChannelCount(base, h.Redo()) == 1u);

        // Clearing a channel paints nothing, so it counts nothing, even though
        // DyeDiffers reports it and Apply lights up for it.
        Outfit cleared = base;
        cleared.SetDye(5, DyeChannelId::kSecondary, DyeChannel{});
        CHECK(DyeDiffers(base, cleared));
        CHECK(ChangedDyeChannelCount(base, cleared) == 0u);

        Outfit deadBytes = base;
        deadBytes.SetDye(6, DyeChannelId::kAccent, DyeChannel{ false, 9, 9, 9 });
        CHECK(ChangedDyeChannelCount(base, deadBytes) == 0u);

        // Every slot is walked, not only the ones the baseline already dyes.
        Outfit elsewhere = base;
        elsewhere.SetDye(7, DyeChannelId::kAccent, DyeChannel{ true, 4, 5, 6 });
        CHECK(ChangedDyeChannelCount(base, elsewhere) == 1u);
    }

    {  // a hair-style edit is not a slot change but is undoable. This is the
        Outfit base;
        Outfit staged = base;
        staged.hairStyle = StyleRefKey{ "ApachiiSkyHair.esm", 0x12C4 };
        CHECK(ChangedSlotCount(base, staged) == 0);  // never billed
        CHECK(HairStyleDiffers(base, staged));

        EditHistory h;
        h.Reset(base);
        h.Record(staged);
        CHECK(h.CanUndo());  // fails if HairStyleDiffers leaves SlotsDiffer
        CHECK(!HairStyleDiffers(h.Current(), staged));
        CHECK(!HairStyleDiffers(h.Undo(), base));
    }

    {
        Outfit base;
        Outfit eyesOnly  = base;
        eyesOnly.eyes    = StyleRefKey{ "TheEyesOfBeauty.esp", 0x00081F };
        CHECK(ChangedSlotCount(base, eyesOnly) == 0);  // never billed as a slot
        CHECK(HeadPartsDiffer(base, eyesOnly));

        EditHistory he;
        he.Reset(base);
        he.Record(eyesOnly);
        CHECK(he.CanUndo());  // fails if HeadPartsDiffer leaves SlotsDiffer
        CHECK(!HeadPartsDiffer(he.Current(), eyesOnly));
        CHECK(!HeadPartsDiffer(he.Undo(), base));

        Outfit browsOnly  = base;
        browsOnly.brows   = StyleRefKey{ "Skyrim.esm", 0x0511BC };
        CHECK(ChangedSlotCount(base, browsOnly) == 0);
        CHECK(HeadPartsDiffer(base, browsOnly));

        EditHistory hb;
        hb.Reset(base);
        hb.Record(browsOnly);
        CHECK(hb.CanUndo());
        CHECK(!HeadPartsDiffer(hb.Undo(), base));
    }

    {  // shape index to channel, and how many channels a mesh can actually use
        CHECK(kDyeChannelCount == 16);

        // The rest of this block is written against the constant, not against
        // sixteen, so the next widening moves one line and not a page of them.
        constexpr auto kLast = kDyeChannelCount - 1;

        // One shape, one channel, all the way up to the last.
        CHECK(ChannelForShapeIndex(0) == DyeChannelId::kPrimary);
        CHECK(ChannelForShapeIndex(1) == DyeChannelId::kSecondary);
        CHECK(ChannelForShapeIndex(2) == DyeChannelId::kAccent);
        CHECK(static_cast<std::size_t>(ChannelForShapeIndex(5)) == 5);
        CHECK(static_cast<std::size_t>(ChannelForShapeIndex(6)) == 6);
        CHECK(static_cast<std::size_t>(ChannelForShapeIndex(8)) == 8);
        CHECK(static_cast<std::size_t>(ChannelForShapeIndex(kLast - 1)) == kLast - 1);

        CHECK(static_cast<std::size_t>(ChannelForShapeIndex(kLast)) == kLast);
        CHECK(static_cast<std::size_t>(ChannelForShapeIndex(kLast + 1)) == kLast);
        CHECK(static_cast<std::size_t>(ChannelForShapeIndex(97)) == kLast);

        CHECK(LiveChannelCount(0) == 0);
        CHECK(LiveChannelCount(1) == 1);   // 52.1% of worn armour meshes
        CHECK(LiveChannelCount(2) == 2);
        CHECK(LiveChannelCount(3) == 3);
        CHECK(LiveChannelCount(6) == 6);   // the Abyss boots, a colour per piece
        CHECK(LiveChannelCount(8) == 8);
        CHECK(LiveChannelCount(kDyeChannelCount) == kDyeChannelCount);
        CHECK(LiveChannelCount(97) == kDyeChannelCount);  // capped at what exists
    }

    {  // every skip reason has its own translation key, and dyeable has none
        CHECK(DyeSkipKey(DyeSkipReason::kNone) == nullptr);
        CHECK(std::string(DyeSkipKey(DyeSkipReason::kHair)) == "$MFR_DyeSkip_Hair");
        CHECK(std::string(DyeSkipKey(DyeSkipReason::kCharacterColour)) ==
              "$MFR_DyeSkip_Character");
        CHECK(std::string(DyeSkipKey(DyeSkipReason::kEyes)) == "$MFR_DyeSkip_Eyes");
        CHECK(std::string(DyeSkipKey(DyeSkipReason::kGlow)) == "$MFR_DyeSkip_Glow");
        CHECK(std::string(DyeSkipKey(DyeSkipReason::kUnsupported)) ==
              "$MFR_DyeSkip_Unsupported");
        CHECK(DyeSkipKey(DyeSkipReason::kReflectiveOff) == nullptr);
        CHECK(DyeSkipKey(DyeSkipReason::kDecal) == nullptr);
    }

    {  // A foreign occupant of biped 9 only earns a tile if it is still
        CHECK(!ForeignOccupantEarnsATile(DyeSkipReason::kOffHandWeapon));
        CHECK(ForeignOccupantEarnsATile(DyeSkipReason::kTorch));
        CHECK(ForeignOccupantEarnsATile(DyeSkipReason::kUnsupported));
    }

    {
       // unreachable and its key is an orphan. Same treatment kDecal got:
       // share kNone's null branch rather than ship words nothing can read.
        CHECK(DyeSkipKey(DyeSkipReason::kOffHandWeapon) == nullptr);
        CHECK(std::string(DyeSkipKey(DyeSkipReason::kTorch)) == "$MFR_DyeSkip_Torch");
    }

    {  // colours map onto a slot in piece order, and stop when they run out
        const std::array<DyeChannel, 3> src{ DyeChannel{ true, 10, 20, 30 },
                                             DyeChannel{ true, 40, 50, 60 },
                                             DyeChannel{ true, 70, 80, 90 } };

        const auto three = MapColoursToSlot(src, 3);
        CHECK(three.channels[0] == (DyeChannel{ true, 10, 20, 30 }));
        CHECK(three.channels[2] == (DyeChannel{ true, 70, 80, 90 }));

        // A one-piece garment takes the first colour and nothing else, rather
        // than dropping the paste entirely.
        const auto one = MapColoursToSlot(src, 1);
        CHECK(one.channels[0] == (DyeChannel{ true, 10, 20, 30 }));
        CHECK(!one.channels[1].set);
        CHECK(!one.channels[2].set);

        // More pieces than colours leaves the tail alone rather than repeating.
        const std::array<DyeChannel, 1> onlyOne{ DyeChannel{ true, 1, 2, 3 } };
        const auto wide = MapColoursToSlot(onlyOne, 3);
        CHECK(wide.channels[0] == (DyeChannel{ true, 1, 2, 3 }));
        CHECK(!wide.channels[1].set);

        CHECK(!MapColoursToSlot(src, 0).Any());  // nothing worn: nothing lands
    }

    {  // The rail binds bulk and not an explicit click, which is the whole
        const std::array<DyeChannel, 3> src{ DyeChannel{ true, 10, 20, 30 },
                                             DyeChannel{ true, 40, 50, 60 },
                                             DyeChannel{ true, 70, 80, 90 } };
        // Channel 1 is the metal.
        const std::array<bool, 3> reflective{ false, true, false };

        // Rail off: the paste covers everything, shine included.
        const auto all = MapColoursToSlotSkipping(src, 3, reflective, false);
        CHECK(all.channels[0].set);
        CHECK(all.channels[1].set);
        CHECK(all.channels[2].set);

        const auto railed = MapColoursToSlotSkipping(src, 3, reflective, true);
        CHECK(railed.channels[0].set);
        CHECK(!railed.channels[1].set);
        CHECK(railed.channels[2].set);
        CHECK(railed.channels[2].r == 70);

        // A garment with no metal is unaffected by the rail either way.
        const std::array<bool, 3> none{ false, false, false };
        CHECK(MapColoursToSlotSkipping(src, 3, none, true).channels ==
              MapColoursToSlot(src, 3).channels);
    }

    {  // EngineShapeFormIDs: the parsing half of the readable shape name
        std::uint32_t ids[2]{};

        CHECK(EngineShapeFormIDs(" (00012E4C)[1]/ (00000D64) [50%]", ids, 2) == 2);
        CHECK(ids[0] == 0x00012E4Cu);
        CHECK(ids[1] == 0x00000D64u);

        CHECK(EngineShapeFormIDs(" (00012E4C)[1]/ (00012E4D) [50%]", ids, 2) == 2);
        CHECK(ids[0] == 0x00012E4Cu);
        CHECK(ids[1] == 0x00012E4Du);

        // A mod-index form ID is nothing special.
        CHECK(EngineShapeFormIDs(" (0C000BF5)[1]/ (00012E4D) [50%]", ids, 2) == 2);
        CHECK(ids[0] == 0x0C000BF5u);

        CHECK(EngineShapeFormIDs("(0c000bf5)", ids, 2) == 1);
        CHECK(ids[0] == 0x0C000BF5u);

        // a_max is a hard stop, not a hint.
        CHECK(EngineShapeFormIDs(" (00012E4C)[1]/ (00000D64) [50%]", ids, 1) == 1);
        CHECK(ids[0] == 0x00012E4Cu);

        CHECK(EngineShapeFormIDs("CuirassIvory_1:0", ids, 2) == 0);
        CHECK(EngineShapeFormIDs("IronShield:0", ids, 2) == 0);
        CHECK(EngineShapeFormIDs("IronSatchel", ids, 2) == 0);
        CHECK(EngineShapeFormIDs("", ids, 2) == 0);

        // "3BA" is a real shape name from that log and it is bare hex. It must
        // not parse: the parens are what make a form ID a form ID.
        CHECK(EngineShapeFormIDs("3BA", ids, 2) == 0);

        CHECK(EngineShapeFormIDs("Belt (abc)", ids, 2) == 0);
        CHECK(EngineShapeFormIDs("Cloak (dead)", ids, 2) == 0);
        CHECK(EngineShapeFormIDs("Hood (000012E4C)", ids, 2) == 0);  // nine, not eight

        // A parenthesised word that is not hex at all is refused for the
        // simpler reason, and both refusals matter.
        CHECK(EngineShapeFormIDs("Robes (red)", ids, 2) == 0);
    }

    {
        using OS::DyeChannel;
        using OS::DyeMaterial;
        using OS::EffectiveMaterial;

        DyeChannel ch;
        ch.set = true; ch.r = 10; ch.g = 20; ch.b = 30;
        ch.palette = DyeMaterial{ true, 0xF5, 0xC5, 0x42, true, 210 };

        CHECK(EffectiveMaterial(ch, true) == ch.palette);
        CHECK(EffectiveMaterial(ch, false) == ch.palette);

        ch.player = DyeMaterial{ true, 0x00, 0xFF, 0x00, true, 140 };
        // Free form honours the player. Both presence bits are set here, so
        // the per-property merge reproduces the old whole-block override.
        CHECK(EffectiveMaterial(ch, true) == ch.player);
        CHECK(EffectiveMaterial(ch, false) == ch.palette);
        CHECK(ch.player.sheenSet && ch.player.glossSet);

        DyeChannel typed;
        typed.set = true; typed.r = 1; typed.g = 2; typed.b = 3;
        typed.player = DyeMaterial{ true, 0xFF, 0xFF, 0xFF, true, 200 };
        CHECK(!EffectiveMaterial(typed, false).Any());
        CHECK(EffectiveMaterial(typed, true).Any());

        // A default channel is plain in both modes.
        CHECK(!EffectiveMaterial(DyeChannel{}, true).Any());
        CHECK(!EffectiveMaterial(DyeChannel{}, false).Any());
    }

    {
        using OS::DyeChannel;
        using OS::DyeMaterial;
        using OS::EffectiveMaterial;

        DyeChannel ch;
        ch.set = true; ch.r = 1; ch.g = 2; ch.b = 3;
        ch.palette = DyeMaterial{ true, 0xF5, 0xC5, 0x42, true, 210 };

        // Player sets only gloss. The palette's sheen must survive.
        ch.player = DyeMaterial{};
        ch.player.glossSet = true;
        ch.player.gloss    = 140;
        const auto eff = EffectiveMaterial(ch, true);
        CHECK(eff.glossSet && eff.gloss == 140);
        CHECK(eff.sheenSet && eff.sheenR == 0xF5 && eff.sheenG == 0xC5 && eff.sheenB == 0x42);

        ch.palette = DyeMaterial{ true, 0x11, 0x22, 0x33, true, 200 };
        const auto eff2 = EffectiveMaterial(ch, true);
        CHECK(eff2.sheenR == 0x11 && eff2.sheenG == 0x22 && eff2.sheenB == 0x33);
        CHECK(eff2.gloss == 140);  // the player's gloss still wins

        // Gloss on a plain colour must not fabricate a black sheen
        DyeChannel plain;
        plain.set = true; plain.r = 9; plain.g = 9; plain.b = 9;
        plain.player.glossSet = true;
        plain.player.gloss    = 200;
        const auto pe = EffectiveMaterial(plain, true);
        CHECK(pe.glossSet && pe.gloss == 200);
        CHECK(!pe.sheenSet);

        const auto lore = EffectiveMaterial(ch, false);
        CHECK(lore.gloss == 200);
        CHECK(ch.player.glossSet);
    }

    {
        OS::Outfit base, staged;
        OS::DyeChannel c{ true, 10, 20, 30 };
        base.SetDye(2, OS::DyeChannelId::kPrimary, c);
        auto tuned = c;
        tuned.player.glossSet = true;
        tuned.player.gloss    = 200;
        staged.SetDye(2, OS::DyeChannelId::kPrimary, tuned);

        // The edit is real and Apply must light up for it.
        CHECK(OS::DyeDiffers(base, staged));
        // But nothing was painted, so the deed counts nothing.
        CHECK(OS::ChangedDyeChannelCount(base, staged) == 0);

        auto repainted = c;
        repainted.r = 99;
        OS::Outfit other;
        other.SetDye(2, OS::DyeChannelId::kPrimary, repainted);
        CHECK(OS::ChangedDyeChannelCount(base, other) == 1);
    }

    {
        OS::DyeChannel a{};
        a.set = true;
        a.r = 200; a.g = 40; a.b = 40;
        OS::DyeChannel b = a;
        b.strength = 32;

        CHECK(a.strength == 255);        // full by default, so old saves are unchanged
        CHECK(OS::SameDyeColour(a, b));  // the deed sees no change
        CHECK(!(a == b));                // but the channels are genuinely different

        OS::DyeChannel c2 = a;
        c2.r = 201;
        CHECK(!OS::SameDyeColour(a, c2));

        OS::Outfit base2, staged2;
        base2.SetDye(2, OS::DyeChannelId::kPrimary, a);
        staged2.SetDye(2, OS::DyeChannelId::kPrimary, b);
        CHECK(OS::DyeDiffers(base2, staged2));
        CHECK(OS::ChangedDyeChannelCount(base2, staged2) == 0);
    }

    {
        using OS::DyeChannel;
        using OS::DyeChannelId;
        using OS::WeaponClass;
        using OS::WeaponHand;

        OS::Outfit       o;
        const DyeChannel red{ true, 200, 20, 20 };
        const DyeChannel blue{ true, 20, 20, 200 };

        o.SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary, red);
        CHECK(o.ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Both).channels[0] == red);
        CHECK(o.ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Right).channels[0] == red);
        CHECK(o.ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Left).channels[0] == red);
        CHECK(o.WeaponDyeOverrideFor(WeaponClass::Sword, WeaponHand::Left) == nullptr);
        // Both never has an override, by definition.
        CHECK(o.WeaponDyeOverrideFor(WeaponClass::Sword, WeaponHand::Both) == nullptr);

        // A hand override wins for its own hand and leaves the other inheriting.
        o.SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary, blue, WeaponHand::Left);
        CHECK(o.ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Left).channels[0] == blue);
        CHECK(o.ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Right).channels[0] == red);
        CHECK(o.WeaponDyeOverrideFor(WeaponClass::Sword, WeaponHand::Left) != nullptr);

        o.ClearWeaponDye(WeaponClass::Sword, WeaponHand::Left);
        CHECK(o.WeaponDyeOverrideFor(WeaponClass::Sword, WeaponHand::Left) != nullptr);
        CHECK(!o.ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Left).Any());
        CHECK(o.ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Right).channels[0] == red);

        o.ClearWeaponDyeHandOverride(WeaponClass::Sword, WeaponHand::Left);
        CHECK(o.WeaponDyeOverrideFor(WeaponClass::Sword, WeaponHand::Left) == nullptr);
        CHECK(o.ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Left).channels[0] == red);

        o.SetWeaponDye(WeaponClass::Greatsword, DyeChannelId::kPrimary, red);
        o.SetWeaponDye(WeaponClass::Greatsword, DyeChannelId::kPrimary, blue, WeaponHand::Left);
        CHECK(o.ResolvedWeaponDyeFor(WeaponClass::Greatsword, WeaponHand::Left).channels[0] == red);

        // Classes are independent, and a weapon dye touches no armour bit.
        CHECK(!o.ResolvedWeaponDyeFor(WeaponClass::Bow, WeaponHand::Both).Any());
        CHECK(!o.DyeFor(2).Any());
        CHECK(o.AnyWeaponDye());

        OS::Outfit canon;
        std::size_t stored = 0;
        canon.ForEachWeaponDye([&](WeaponClass, WeaponHand, const OS::SlotDye&) { ++stored; });
        CHECK(stored == 0u);

        canon.SetWeaponDye(WeaponClass::Mace, DyeChannelId::kPrimary, red);
        stored = 0;
        canon.ForEachWeaponDye([&](WeaponClass, WeaponHand, const OS::SlotDye&) { ++stored; });
        CHECK(stored == 1u);

        canon.ClearWeaponDye(WeaponClass::Mace);
        stored = 0;
        canon.ForEachWeaponDye([&](WeaponClass, WeaponHand, const OS::SlotDye&) { ++stored; });
        CHECK(stored == 0u);
        CHECK(!canon.AnyWeaponDye());

        // Setting a channel to an unset value leaves nothing behind either, so
        // a set-then-unset round trip is indistinguishable from never touched.
        canon.SetWeaponDye(WeaponClass::Mace, DyeChannelId::kPrimary, red);
        canon.SetWeaponDye(WeaponClass::Mace, DyeChannelId::kPrimary, DyeChannel{});
        stored = 0;
        canon.ForEachWeaponDye([&](WeaponClass, WeaponHand, const OS::SlotDye&) { ++stored; });
        CHECK(stored == 0u);

        OS::Outfit ordered;
        ordered.SetWeaponDye(WeaponClass::Staff, DyeChannelId::kPrimary, red);
        ordered.SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary, red,
                             WeaponHand::Left);
        ordered.SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary, red);
        std::vector<std::pair<int, int>> seen;
        ordered.ForEachWeaponDye([&](WeaponClass c, WeaponHand h, const OS::SlotDye&) {
            seen.emplace_back(static_cast<int>(c), static_cast<int>(h));
        });
        CHECK(seen.size() == 3u);
        CHECK(seen[0] == std::make_pair(static_cast<int>(WeaponClass::Sword),
                                        static_cast<int>(WeaponHand::Both)));
        CHECK(seen[1] == std::make_pair(static_cast<int>(WeaponClass::Sword),
                                        static_cast<int>(WeaponHand::Left)));
        CHECK(seen[2] == std::make_pair(static_cast<int>(WeaponClass::Staff),
                                        static_cast<int>(WeaponHand::Both)));
    }

    {
        using OS::DyeChannel;
        using OS::DyeChannelId;
        using OS::WeaponClass;
        using OS::WeaponHand;

        OS::Outfit       base, staged;
        const DyeChannel red{ true, 200, 20, 20 };
        const DyeChannel blue{ true, 20, 20, 200 };

        staged.SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary, red);
        CHECK(OS::DyeDiffers(base, staged));
        CHECK(OS::ChangedDyeChannelCount(base, staged) == 1u);

        // A per-hand override is its own painted channel, not a second reading
        // of the Both value.
        staged.SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary, blue, WeaponHand::Left);
        CHECK(OS::ChangedDyeChannelCount(base, staged) == 2u);

        // A diff, not a count of what is set: re-committing paints nothing.
        // Same defence against double counting the armour walk already has.
        CHECK(OS::ChangedDyeChannelCount(staged, staged) == 0u);
        CHECK(!OS::DyeDiffers(staged, staged));

        OS::Outfit cleared = staged;
        cleared.ClearWeaponDye(WeaponClass::Sword);
        cleared.ClearWeaponDyeHandOverride(WeaponClass::Sword, WeaponHand::Left);
        CHECK(OS::DyeDiffers(staged, cleared));
        CHECK(OS::ChangedDyeChannelCount(staged, cleared) == 0u);

        OS::Outfit ghost;
        ghost.SetWeaponDye(WeaponClass::Greatsword, DyeChannelId::kPrimary, red,
                           WeaponHand::Left);
        CHECK(OS::ChangedDyeChannelCount(base, ghost) == 0u);
        CHECK(OS::DyeDiffers(base, ghost));

        CHECK(OS::ChangedSlotCount(base, staged) == 0u);
    }

    {  // ---- what we answer while Apparel Preview owns the look -------------
        using OS::PreviewStandDownMask;
        constexpr std::uint32_t kHairBit = 1u << 1;   // slot 31
        constexpr std::uint32_t kBodyBit = 1u << 2;   // slot 32
        constexpr std::uint32_t kCircBit = 1u << 12;  // slot 42

        // Nothing hidden: the raw mask, unchanged, which is correct for
        // everyone who is not hiding anything.
        CHECK(PreviewStandDownMask(kHairBit | kBodyBit, 0) == (kHairBit | kBodyBit));

        CHECK(PreviewStandDownMask(kHairBit | kCircBit | kBodyBit,
                                   kHairBit | kCircBit) == kBodyBit);

        CHECK(PreviewStandDownMask(0, 0) == 0);
        CHECK(PreviewStandDownMask(kBodyBit, kBodyBit) == 0);

        // Hidden bits that are not worn change nothing: ExpandHideOverCoverage
        // can name a slot the engine never set.
        CHECK(PreviewStandDownMask(kBodyBit, kHairBit) == kBodyBit);

        // Same shape as the full shim with no styles, which is exactly what it
        // is. Pinned so the two cannot drift.
        CHECK(PreviewStandDownMask(kHairBit | kBodyBit, kHairBit) ==
              OS::RenderedWornMask(kHairBit | kBodyBit, kHairBit, 0u));
    }

    {  // ---- which worn slots an imported preset hides ----
        using OS::ImportHidesWornSlot;
        using OS::kHeadgearSlotMask;
        constexpr bool kWorn    = true;
        constexpr bool kBare    = false;
        constexpr bool kNamed   = true;   // the preset already decides this slot
        constexpr bool kUnnamed = false;

        const auto bit = [](std::uint32_t a_editorSlot) { return a_editorSlot - 30u; };

        CHECK(ImportHidesWornSlot(bit(32), kWorn, kUnnamed));   // body
        CHECK(ImportHidesWornSlot(bit(33), kWorn, kUnnamed));   // hands
        CHECK(ImportHidesWornSlot(bit(37), kWorn, kUnnamed));   // feet

        // Nothing worn there, or the preset dresses it: not ours to hide.
        CHECK(!ImportHidesWornSlot(bit(32), kBare, kUnnamed));
        CHECK(!ImportHidesWornSlot(bit(32), kWorn, kNamed));

        CHECK(ImportHidesWornSlot(bit(30), kWorn, kUnnamed));   // head
        CHECK(ImportHidesWornSlot(bit(31), kWorn, kUnnamed));   // hair / helmet
        CHECK(ImportHidesWornSlot(bit(42), kWorn, kUnnamed));   // circlet
        CHECK(ImportHidesWornSlot(bit(43), kWorn, kUnnamed));   // ears

        CHECK(!ImportHidesWornSlot(bit(31), kBare, kUnnamed));
        CHECK(!ImportHidesWornSlot(bit(31), kWorn, kNamed));

        // The mask itself, spelled out, so a slot cannot quietly leave it.
        CHECK(kHeadgearSlotMask == ((1u << bit(30)) | (1u << bit(31)) |
                                    (1u << bit(42)) | (1u << bit(43))));
        CHECK((kHeadgearSlotMask & (1u << bit(42))) != 0);
        CHECK(OS::kHeadPartMask == ((1u << bit(30)) | (1u << bit(31))));
    }

    {
        DyeChannel staged{};
        staged.set      = true;
        staged.r        = 0x11;
        staged.g        = 0x22;
        staged.b        = 0x33;
        staged.strength = 128;             // the PLAYER's slider
        staged.player.glossSet = true;     // the PLAYER's finish override
        staged.player.gloss    = 90;

        DyeChannel dye{};
        dye.set       = true;
        dye.r         = 0x8F;
        dye.g         = 0xA7;
        dye.b         = 0xC4;
        dye.mode      = 2;
        dye.secondSet = true;
        dye.r2        = 0xC9;
        dye.g2        = 0xA0;
        dye.b2        = 0xD8;
        dye.palette.glossSet = true;
        dye.palette.gloss    = 200;
        dye.palette.sheenSet = true;
        dye.palette.sheenR   = 0xFF;
        dye.strength = 255;
        dye.player.glossSet = true;
        dye.player.gloss    = 7;

        dye.flake = 200;
        dye.blend = 4;  // the dye asks for overlay

        const auto out = ApplyPaletteDye(staged, dye);

        CHECK(out.set);
        // The colour, and the ramp that makes it a special dye rather than a hex.
        CHECK(out.r == 0x8F && out.g == 0xA7 && out.b == 0xC4);
        CHECK(out.mode == 2);
        CHECK(out.secondSet);
        CHECK(out.r2 == 0xC9 && out.g2 == 0xA0 && out.b2 == 0xD8);
        CHECK(out.flake == 200);
        CHECK(out.blend == 4);
        // What the dye said about the finish travels, per DyeChannel's own
        // comment on `palette`: "What the DYE said, copied at swatch click."
        CHECK(out.palette.glossSet && out.palette.gloss == 200);
        CHECK(out.palette.sheenSet && out.palette.sheenR == 0xFF);
        CHECK(out.strength == 128);
        CHECK(out.player.glossSet && out.player.gloss == 90);
    }
    {   // A plain dye clears a ramp the channel was carrying, so clicking an
        // ordinary colour after a pearl gives an ordinary colour rather than the
        // old second stop retinted.
        DyeChannel staged{};
        staged.set = true;
        staged.mode = 2;
        staged.secondSet = true;
        staged.r2 = 0xC9;
        staged.palette.glossSet = true;
        staged.palette.gloss    = 200;

        DyeChannel plain{};
        plain.set = true;
        plain.r = 0x8D; plain.g = 0x65; plain.b = 0x63;

        staged.flake = 200;
        staged.blend = 5;

        const auto out = ApplyPaletteDye(staged, plain);
        CHECK(out.mode == 0);
        CHECK(!out.secondSet);
        CHECK(out.r2 == 0);
        CHECK(out.flake == 0);  // a plain dye clears the sparkle too
        CHECK(out.blend == 0);
        CHECK(!out.palette.glossSet);
        CHECK(out.palette.gloss == kDyeNeutral);
    }
    {   // Idempotent, so a double click and a repaint cannot drift.
        DyeChannel dye{};
        dye.set = true; dye.r = 1; dye.g = 2; dye.b = 3;
        dye.mode = 1; dye.secondSet = true; dye.r2 = 9;
        const auto once  = ApplyPaletteDye(DyeChannel{}, dye);
        const auto twice = ApplyPaletteDye(once, dye);
        CHECK(once == twice);
    }
    {   // The cut is the piece's, not the dye's. Where metal
        CHECK(DyeChannel{}.cut == 128);
        CHECK((DyeChannel{ true, 1, 2, 3 }).cut == 128);  // four positional, as ever
        DyeChannel staged{};
        staged.set = true;
        staged.cut = 51;
        DyeChannel dye{};
        dye.set = true; dye.r = 1; dye.g = 2; dye.b = 3;
        dye.mode = 5;  // twotone, and nothing said about the cut
        CHECK(ApplyPaletteDye(staged, dye).cut == 51);
        dye.cut = 200;
        CHECK(ApplyPaletteDye(staged, dye).cut == 200);
        // A plain dye leaves the piece's cut alone too: it is not the dye's
        // ramp to clear.
        DyeChannel plain{};
        plain.set = true; plain.r = 9;
        CHECK(ApplyPaletteDye(staged, plain).cut == 51);
        DyeChannel moved = staged;
        moved.cut = 30;
        CHECK(SameDyeColour(staged, moved));
    }

    {  // The Special section's writes: each helper changes one authored fact
       // and nothing else. Strength and player are the player's; set/r/g/b
       // are the deed's; none of them may move.
        DyeChannel ch{};
        ch.set      = true;
        ch.r        = 0x11; ch.g = 0x22; ch.b = 0x33;
        ch.strength = 7;
        ch.player.sheenSet = true;
        ch.player.sheenR   = 9;

        const auto second = WithSecondStop(ch, 0xAA, 0xBB, 0xCC);
        CHECK(second.secondSet && second.r2 == 0xAA && second.g2 == 0xBB && second.b2 == 0xCC);
        CHECK(second.strength == 7 && second.player.sheenSet && second.player.sheenR == 9);
        CHECK(second.set && second.r == 0x11 && second.g == 0x22 && second.b == 0x33);

        // Off means no colour is remembered, the hair tint's own settled rule:
        // the bytes zero with the flag.
        const auto cleared = WithoutSecondStop(second);
        CHECK(!cleared.secondSet && cleared.r2 == 0 && cleared.g2 == 0 && cleared.b2 == 0);

        const auto glossy = WithDyeGloss(ch, 200);
        CHECK(glossy.palette.glossSet && glossy.palette.gloss == 200);
        const auto matte = WithoutDyeGloss(glossy);
        CHECK(!matte.palette.glossSet && matte.palette.gloss == 128);  // back to the neutral default

        const auto sheened = WithDyeSheen(ch, 1, 2, 3);
        CHECK(sheened.palette.sheenSet && sheened.palette.sheenR == 1 &&
              sheened.palette.sheenG == 2 && sheened.palette.sheenB == 3);
        const auto unsheened = WithoutDyeSheen(sheened);
        CHECK(!unsheened.palette.sheenSet && unsheened.palette.sheenR == 0 &&
              unsheened.palette.sheenG == 0 && unsheened.palette.sheenB == 0);

        const auto moded  = WithDyeMode(ch, 2);
        const auto flaked = WithDyeFlake(ch, 150);
        CHECK(moded.mode == 2 && flaked.flake == 150);
        const auto cutAt = WithDyeCut(ch, 51);
        CHECK(cutAt.cut == 51);
        CHECK(cutAt.strength == 7 && cutAt.player.sheenSet && cutAt.set && cutAt.r == 0x11);

        const auto blended = WithDyeBlend(ch, 3);
        CHECK(blended.blend == 3);
        CHECK(blended.strength == 7 && blended.player.sheenSet);
        CHECK(WithDyeBlend(blended, 0).blend == 0);

        CHECK(SameDyeColour(ch, second));
        CHECK(SameDyeColour(ch, glossy));
        CHECK(SameDyeColour(ch, sheened));
        CHECK(SameDyeColour(ch, moded));
        CHECK(SameDyeColour(ch, flaked));
        CHECK(SameDyeColour(ch, blended));
    }

    {  // which slot row a multi-slot garment lists under
        using OS::PrimaryBitFor;

        // The report: a hooded robe takes 31 for the hood and 32 for the body,
        // and the lowest bit filed it under Helmet with the Torso row empty.
        CHECK(PrimaryBitFor(OS::MaskForEditorSlot(31) | OS::MaskForEditorSlot(32)) ==
              OS::kBitBody);
        // A full outfit claiming body, hands and feet was already right.
        CHECK(PrimaryBitFor(OS::MaskForEditorSlot(32) | OS::MaskForEditorSlot(33) |
                            OS::MaskForEditorSlot(37)) == OS::kBitBody);
        CHECK(PrimaryBitFor(OS::MaskForEditorSlot(30) | OS::MaskForEditorSlot(32)) ==
              OS::kBitBody);

        CHECK(PrimaryBitFor(OS::MaskForEditorSlot(30) | OS::MaskForEditorSlot(31)) ==
              OS::kBitHead);
        CHECK(PrimaryBitFor(OS::MaskForEditorSlot(31) | OS::MaskForEditorSlot(42)) ==
              OS::kBitHair);
        CHECK(PrimaryBitFor(OS::MaskForEditorSlot(37)) == OS::kBitFeet);
        CHECK(PrimaryBitFor(OS::MaskForEditorSlot(35)) == OS::kBitAmulet);

        // A weapon carries no slot bits and must stay on bit 0 rather than
        // reading as a head item: MatchMask's own note depends on it.
        CHECK(PrimaryBitFor(0) == 0);
    }

    {
        using OS::DyeChannel;
        using OS::DyeChannelId;
        using OS::StyleRefKey;

        OS::Outfit         o;
        const DyeChannel   gold{ true, 210, 170, 60 };
        const DyeChannel   teal{ true, 20, 110, 130 };
        const StyleRefKey  acc{ "Tullius Hair 3 SMP.esp", 0x000801 };
        const StyleRefKey  body{ "Tullius Hair 3 SMP.esp", 0x000802 };
        const StyleRefKey  hornA{ "ED Horns RMIntegration.esp", 0x00582D };

        // Nothing stored reads as no colour, and it does not create an entry.
        CHECK(!o.HeadPartDyeFor(3, acc).Any());
        CHECK(o.HeadPartDyeCount() == 0);
        CHECK(!o.AnyHeadPartDye());

        o.SetHeadPartDye(3, acc, DyeChannelId::kPrimary, gold);
        o.SetHeadPartDye(3, body, DyeChannelId::kPrimary, teal);
        CHECK(o.HeadPartDyeFor(3, acc).channels[0] == gold);
        CHECK(o.HeadPartDyeFor(3, body).channels[0] == teal);
        CHECK(o.HeadPartDyeCount() == 2);
        CHECK(o.AnyHeadPartDye());

        CHECK(!o.HeadPartDyeFor(106, acc).Any());
        o.SetHeadPartDye(106, hornA, DyeChannelId::kPrimary, gold);
        CHECK(o.HeadPartDyeFor(106, hornA).channels[0] == gold);
        CHECK(o.HeadPartDyeCount() == 3);

        o.SetHeadPartDye(3, StyleRefKey{}, DyeChannelId::kPrimary, gold);
        CHECK(o.HeadPartDyeCount() == 3);

        o.SetHeadPartDye(3, body, DyeChannelId::kPrimary, DyeChannel{});
        CHECK(o.HeadPartDyeCount() == 2);
        CHECK(!o.HeadPartDyeFor(3, body).Any());
        CHECK(o.HeadPartDyeFor(3, acc).channels[0] == gold);

        o.ClearHeadPartDye(3, acc);
        CHECK(o.HeadPartDyeCount() == 1);
        CHECK(!o.HeadPartDyeFor(3, acc).Any());

        OS::Outfit clicked;
        clicked.SetHeadPartDye(106, hornA, DyeChannelId::kPrimary, gold);
        clicked.SetHeadPartDye(3, body, DyeChannelId::kPrimary, teal);
        clicked.SetHeadPartDye(3, acc, DyeChannelId::kPrimary, gold);
        std::vector<std::pair<std::uint32_t, std::uint32_t>> seen;
        clicked.ForEachHeadPartDye([&](std::uint32_t a_slot, const StyleRefKey& a_part,
                                       const OS::SlotDye&) {
            seen.emplace_back(a_slot, a_part.localFormID);
        });
        CHECK(seen.size() == 3);
        CHECK(seen[0].first == 3 && seen[0].second == 0x000801);
        CHECK(seen[1].first == 3 && seen[1].second == 0x000802);
        CHECK(seen[2].first == 106);
    }

    // ---- head-part dye: the diff and the counter, both directions -----------
    {
        using OS::DyeChannel;
        using OS::DyeChannelId;
        using OS::StyleRefKey;

        const DyeChannel  gold{ true, 210, 170, 60 };
        const StyleRefKey horn{ "NK_HornSlider.esp", 0x00081F };

        OS::Outfit base;
        OS::Outfit staged;

        // Identical outfits differ in nothing and paint nothing.
        CHECK(!OS::HeadPartDyeDiffers(base, staged));
        CHECK(!OS::DyeDiffers(base, staged));
        CHECK(OS::ChangedDyeChannelCount(base, staged) == 0);

        // A new colour on the staged side. Without the head walk in DyeDiffers,
        // Apply stays greyed out with a dyed horn on screen.
        staged.SetHeadPartDye(32, horn, DyeChannelId::kPrimary, gold);
        CHECK(OS::HeadPartDyeDiffers(base, staged));
        CHECK(OS::DyeDiffers(base, staged));
        CHECK(OS::ChangedDyeChannelCount(base, staged) == 1);

        OS::Outfit committed;
        committed.SetHeadPartDye(32, horn, DyeChannelId::kPrimary, gold);
        OS::Outfit cleared = committed;
        cleared.ClearHeadPartDye(32, horn);
        CHECK(OS::HeadPartDyeDiffers(committed, cleared));
        CHECK(OS::DyeDiffers(committed, cleared));
        // ...and clearing paints nothing, so it earns no deed. The armour walk's
        // own rule, and unlocks are sticky, so over-counting cannot be undone.
        CHECK(OS::ChangedDyeChannelCount(committed, cleared) == 0);

        // Same colour on both sides is not an edit and is not a paint.
        CHECK(!OS::HeadPartDyeDiffers(committed, committed));
        CHECK(OS::ChangedDyeChannelCount(committed, committed) == 0);

        OS::Outfit onAcc;
        OS::Outfit onBody;
        onAcc.SetHeadPartDye(3, StyleRefKey{ "H.esp", 1 }, DyeChannelId::kPrimary, gold);
        onBody.SetHeadPartDye(3, StyleRefKey{ "H.esp", 2 }, DyeChannelId::kPrimary, gold);
        CHECK(OS::HeadPartDyeDiffers(onAcc, onBody));
    }

    {  // CopyDyeStateFrom: the whole dye surface moves (slot channels with
        Outfit from;
        from.name = "Stalhrim (Light)";
        DyeChannel pearl{ true, 0x8F, 0xA7, 0xC4 };
        pearl.mode             = 2;
        pearl.secondSet        = true;
        pearl.r2               = 0xC9;
        pearl.g2               = 0xA0;
        pearl.b2               = 0xD8;
        pearl.palette.sheenSet = true;
        pearl.palette.sheenR   = 0xC9;
        pearl.palette.sheenG   = 0xA0;
        pearl.palette.sheenB   = 0xD8;
        pearl.palette.glossSet = true;
        pearl.palette.gloss    = 200;
        from.SetDye(kBitBody, DyeChannelId::kPrimary, pearl);
        from.SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary,
                          DyeChannel{ true, 0x70, 0x6B, 0x99 });
        from.SetHeadPartDye(3, StyleRefKey{ "H.esp", 1 },
                            DyeChannelId::kPrimary,
                            DyeChannel{ true, 0x70, 0x6B, 0x99 });
        from.eyeTint = HairTint{ true, 0x2E, 0x4A, 0x3C };

        Outfit to;
        to.name = "Base";
        to.SetStyle(kBitBody, StyleRefKey{ "1Markynaz.esl", 0x801 });
        to.SetDye(kBitBody, DyeChannelId::kPrimary,
                  DyeChannel{ true, 0x0F, 0x4C, 0x5C });
        to.CopyDyeStateFrom(from);

        CHECK(to.DyeFor(kBitBody).channels[0] == pearl);
        CHECK(to.WeaponDyeFor(WeaponClass::Sword).channels[0].set);
        CHECK(to.HeadPartDyeFor(3, StyleRefKey{ "H.esp", 1 }).channels[0].set);
        CHECK(to.eyeTint.set && to.eyeTint.r == 0x2E);
        CHECK(to.name == "Base");
        CHECK(to.EntryFor(kBitBody).style.localFormID == 0x801);
        CHECK(from.AnyDyeState());
        CHECK(!Outfit{}.AnyDyeState());
    }

    if (g_failures == 0) {
        std::printf("OutfitTests: all passed\n");
        return 0;
    }
    std::printf("OutfitTests: %d failure(s)\n", g_failures);
    return 1;
}
