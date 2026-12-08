// Pure-logic tests for the rules data model. No engine, no RE:: types.
#include "RuleModel.h"
#include "UndressMask.h"

#include <cstdio>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

int main() {
    using namespace OS::Rules;
    using OS::SlotEntry;

    auto styleEntry = [](const char* mod, std::uint32_t id) {
        SlotEntry e;
        e.kind  = SlotEntry::Kind::kStyle;
        e.style = OS::StyleRefKey{ mod, id };
        return e;
    };
    auto hideEntry = [] {
        SlotEntry e;
        e.kind = SlotEntry::Kind::kHide;
        return e;
    };

    {  // overlay hide wins over a base style on the same slot
        OS::Outfit base;
        base.SetStyle(OS::kBitHead, OS::StyleRefKey{ "Base.esp", 0x800 });
        Overlay ov;
        ov[OS::kBitHead] = hideEntry();
        const auto out = Compose(base, ov);
        CHECK(out.EntryFor(OS::kBitHead).kind == SlotEntry::Kind::kHide);
        CHECK((out.HideMask() & OS::MaskForEditorSlot(30)) != 0);
    }
    {  // overlay style wins over a base style
        OS::Outfit base;
        base.SetStyle(OS::kBitFeet, OS::StyleRefKey{ "Base.esp", 0x801 });
        Overlay ov;
        ov[OS::kBitFeet] = styleEntry("Over.esp", 0x900);
        const auto out = Compose(base, ov);
        CHECK(out.EntryFor(OS::kBitFeet).style.modName == "Over.esp");
    }
    {  // untouched base slots pass through
        OS::Outfit base;
        base.SetStyle(OS::kBitBody, OS::StyleRefKey{ "Base.esp", 0x802 });
        base.SetStyle(OS::kBitFeet, OS::StyleRefKey{ "Base.esp", 0x803 });
        Overlay ov;
        ov[OS::kBitFeet] = hideEntry();
        const auto out = Compose(base, ov);
        CHECK(out.EntryFor(OS::kBitBody).style.localFormID == 0x802);
        CHECK(out.EntryFor(OS::kBitFeet).kind == SlotEntry::Kind::kHide);
    }
    {  // overlay over a default outfit yields just the overlay: the kKeep
        Overlay ov;
        ov[OS::kBitHead] = hideEntry();
        const auto out = Compose(OS::Outfit{}, ov);
        CHECK(out.EntryFor(OS::kBitHead).kind == SlotEntry::Kind::kHide);
        CHECK(out.EntryFor(OS::kBitBody).kind == SlotEntry::Kind::kPassthrough);
    }
    {  // no overlay leaves the base untouched
        OS::Outfit base;
        base.SetStyle(OS::kBitBody, OS::StyleRefKey{ "Base.esp", 0x804 });
        const auto out = Compose(base, {});
        CHECK(out.EntryFor(OS::kBitBody).style.localFormID == 0x804);
    }
    {  // Compose skips an overlay entry whose bit is out of range instead of
       // writing past the slot array. An out-of-range key can arrive from a
       // rules file authored against a future, wider slot layout.
        OS::Outfit base;
        base.SetStyle(OS::kBitBody, OS::StyleRefKey{ "Base.esp", 0x805 });
        Overlay ov;
        ov[OS::kBitCount]       = hideEntry();               // exactly one past the end
        ov[OS::kBitCount + 100] = styleEntry("OOB.esp", 0x1);
        const auto out = Compose(base, ov);
        CHECK(out.EntryFor(OS::kBitBody).kind == SlotEntry::Kind::kStyle);
        CHECK(out.EntryFor(OS::kBitBody).style.localFormID == 0x805);
        CHECK(out.HideMask() == 0);
        CHECK(out.StyleMask() == OS::MaskForEditorSlot(32));
    }
    {  // SameEntry/SameOverlay on plain style-vs-style entries - the majority
       // case for real overlay content, not just the hide/stale-key edge case
        const auto s1 = styleEntry("A.esp", 0x10);
        const auto s2 = styleEntry("A.esp", 0x10);
        const auto s3 = styleEntry("A.esp", 0x11);
        CHECK(SameEntry(s1, s2));
        CHECK(!SameEntry(s1, s3));

        Overlay a;
        Overlay b;
        a[OS::kBitHead] = s1;
        b[OS::kBitHead] = s2;
        CHECK(SameOverlay(a, b));
        b[OS::kBitHead] = s3;
        CHECK(!SameOverlay(a, b));
    }
    {  // SameOverlay ignores a kHide entry's stale style payload, exactly as
       // Outfit.h's SlotDiffers does. A defaulted comparison would call these
       // two different and cause a pointless re-apply every evaluation.
        Overlay a;
        Overlay b;
        SlotEntry hideWithStaleKey;
        hideWithStaleKey.kind  = SlotEntry::Kind::kHide;
        hideWithStaleKey.style = OS::StyleRefKey{ "Stale.esp", 0x1 };
        a[OS::kBitHead] = hideEntry();
        b[OS::kBitHead] = hideWithStaleKey;
        CHECK(SameOverlay(a, b));

        b[OS::kBitHead] = styleEntry("X.esp", 0x1);
        CHECK(!SameOverlay(a, b));
        b.clear();
        CHECK(!SameOverlay(a, b));
    }
    {  // Target equality composes the above
        Target t1{ "r1", Base{ BaseKind::kOutfit, "A" }, {} };
        Target t2{ "r1", Base{ BaseKind::kOutfit, "A" }, {} };
        CHECK(t1 == t2);
        t2.base.outfitName = "B";
        CHECK(!(t1 == t2));
        t2.base.outfitName = "A";
        t2.overlay[OS::kBitHead] = hideEntry();
        CHECK(!(t1 == t2));
    }

    {  // Interior, and negate flipping it
        WorldSnapshot s;
        s.interior = true;
        Condition c;
        c.kind = ConditionKind::kInterior;
        CHECK(Matches(c, s, "r1", 0));
        c.negate = true;
        CHECK(!Matches(c, s, "r1", 0));
        s.interior = false;
        CHECK(Matches(c, s, "r1", 0));
    }
    {  // Location matches any keyword in the chain
        WorldSnapshot s;
        s.locationKeywords = { FormKey{ "Skyrim.esm", 0x13168 },
                               FormKey{ "Skyrim.esm", 0x1CB86 } };
        Condition c;
        c.kind = ConditionKind::kLocation;
        c.form = FormKey{ "Skyrim.esm", 0x1CB86 };
        CHECK(Matches(c, s, "r1", 0));
        c.form = FormKey{ "Skyrim.esm", 0xDEAD };
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // Location: an unset form must not match even a blank keyword entry,
        WorldSnapshot s;
        s.locationKeywords = { FormKey{} };
        Condition c;
        c.kind = ConditionKind::kLocation;
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // Weather reads the right flag
        WorldSnapshot s;
        s.raining = true;
        Condition c;
        c.kind    = ConditionKind::kWeather;
        c.weather = WeatherFlag::kRaining;
        CHECK(Matches(c, s, "r1", 0));
        c.weather = WeatherFlag::kSnowing;
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // TimeOfDay, normal window: inclusive start, exclusive end
        WorldSnapshot s;
        Condition c;
        c.kind      = ConditionKind::kTimeOfDay;
        c.startHour = 7.0f;
        c.endHour   = 22.0f;
        s.gameHour  = 7.0f;
        CHECK(Matches(c, s, "r1", 0));
        s.gameHour = 12.5f;
        CHECK(Matches(c, s, "r1", 0));
        s.gameHour = 22.0f;
        CHECK(!Matches(c, s, "r1", 0));
        s.gameHour = 3.0f;
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // TimeOfDay wrapping midnight
        WorldSnapshot s;
        Condition c;
        c.kind      = ConditionKind::kTimeOfDay;
        c.startHour = 22.0f;
        c.endHour   = 6.0f;
        s.gameHour  = 23.5f;
        CHECK(Matches(c, s, "r1", 0));
        s.gameHour = 2.0f;
        CHECK(Matches(c, s, "r1", 0));
        s.gameHour = 12.0f;
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // WornSlot reads the real-equipment mask
        WorldSnapshot s;
        s.wornSlotMask = (1u << OS::kBitHead);
        Condition c;
        c.kind    = ConditionKind::kWornSlot;
        c.slotBit = OS::kBitHead;
        CHECK(Matches(c, s, "r1", 0));
        c.slotBit = OS::kBitFeet;
        CHECK(!Matches(c, s, "r1", 0));
        c.negate = true;  // "no boots on" is the negated form
        CHECK(Matches(c, s, "r1", 0));
    }
    {  // WornSlot: an out-of-range bit must not match and must not shift out
       // of range (undefined behaviour on a 32-bit shift by >= 32)
        WorldSnapshot s;
        s.wornSlotMask = (1u << OS::kBitHead);
        Condition c;
        c.kind    = ConditionKind::kWornSlot;
        c.slotBit = 999;
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // the boolean player-state kinds
        WorldSnapshot s;
        s.inCombat = true;
        s.sneaking = true;
        s.swimming = false;
        s.mounted  = false;
        Condition c;
        c.kind = ConditionKind::kCombat;
        CHECK(Matches(c, s, "r1", 0));
        c.kind = ConditionKind::kSneaking;
        CHECK(Matches(c, s, "r1", 0));
        c.kind = ConditionKind::kSwimming;
        CHECK(!Matches(c, s, "r1", 0));
        c.kind = ConditionKind::kMounted;
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // Casting reads the snapshot's latch like any other boolean, and negate
        WorldSnapshot s;
        Condition     c;
        c.kind = ConditionKind::kCasting;
        s.casting = false;
        CHECK(!Matches(c, s, "r1", 0));
        s.casting = true;
        CHECK(Matches(c, s, "r1", 0));
        c.negate = true;
        CHECK(!Matches(c, s, "r1", 0));
        s.casting = false;
        CHECK(Matches(c, s, "r1", 0));
    }
    {  // Advanced reads the pre-resolved result keyed by (rule id, index);
       // a missing entry is false, never a crash
        WorldSnapshot s;
        s.advanced[{ "r1", 2 }] = true;
        Condition c;
        c.kind = ConditionKind::kAdvanced;
        CHECK(Matches(c, s, "r1", 2));
        CHECK(!Matches(c, s, "r1", 0));
        CHECK(!Matches(c, s, "other", 2));
    }
    {  // Cell equality
        WorldSnapshot s;
        s.cell = FormKey{ "Skyrim.esm", 0x1A26F };
        Condition c;
        c.kind = ConditionKind::kCell;
        c.form = FormKey{ "Skyrim.esm", 0x1A26F };
        CHECK(Matches(c, s, "r1", 0));
        c.form = FormKey{ "Skyrim.esm", 0x1 };
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // Cell: an unset form must not match an unset snapshot cell either -
       // "no cell condition" and "the cell is unloaded" must stay distinct
        WorldSnapshot s;
        Condition c;
        c.kind = ConditionKind::kCell;
        CHECK(!Matches(c, s, "r1", 0));
    }
    {  // AllMatch is and over the list; empty list matches (an always-on rule)
        WorldSnapshot s;
        s.interior = true;
        s.inCombat = true;
        Rule r;
        r.id = "r1";
        Condition a;
        a.kind = ConditionKind::kInterior;
        Condition b;
        b.kind = ConditionKind::kCombat;
        r.conditions = { a, b };
        CHECK(AllMatch(r, s));
        r.conditions[1].negate = true;
        CHECK(!AllMatch(r, s));
        r.conditions.clear();
        CHECK(AllMatch(r, s));
    }
    {  // Or is the creation KIT'S: a clause marked orNext is joined to the
        WorldSnapshot s;
        Rule r;
        r.id = "r1";
        Condition indoors;
        indoors.kind = ConditionKind::kInterior;
        Condition swimming;
        swimming.kind = ConditionKind::kSwimming;
        Condition peace;
        peace.kind   = ConditionKind::kCombat;
        peace.negate = true;

        indoors.orNext = true;
        r.conditions   = { indoors, swimming, peace };  // (indoors or swimming) and peace

        s.interior = false; s.swimming = false; s.inCombat = false;
        CHECK(!AllMatch(r, s));  // neither member of the group
        s.interior = true;
        CHECK(AllMatch(r, s));   // the first member
        s.interior = false; s.swimming = true;
        CHECK(AllMatch(r, s));   // the second member
        s.inCombat = true;
        CHECK(!AllMatch(r, s));  // the group holds, the and after it does not
        s.swimming = false;
        CHECK(!AllMatch(r, s));

        // The flag on the last clause joins it to nothing and changes nothing.
        r.conditions = { peace, indoors };  // indoors.orNext is still true
        s = WorldSnapshot{};
        s.interior = true;
        CHECK(AllMatch(r, s));
        s.interior = false;
        CHECK(!AllMatch(r, s));  // a trailing "or" must not read as "or anything"

        // Three in one run, then a second run: (a or b or c) and (d or e).
        Condition sneaking;
        sneaking.kind = ConditionKind::kSneaking;
        Condition mounted;
        mounted.kind = ConditionKind::kMounted;
        Condition raining;
        raining.kind    = ConditionKind::kWeather;
        raining.weather = WeatherFlag::kRaining;
        indoors.orNext = true; swimming.orNext = true; sneaking.orNext = false;
        mounted.orNext = true;
        r.conditions = { indoors, swimming, sneaking, mounted, raining };
        s = WorldSnapshot{};
        s.sneaking = true;
        CHECK(!AllMatch(r, s));  // first group only
        s.raining = true;
        CHECK(AllMatch(r, s));
        s.sneaking = false;
        CHECK(!AllMatch(r, s));  // second group only

        // Removing the end of a group closes the group where it stood.
        {
            Rule e;
            Condition a; a.kind = ConditionKind::kInterior; a.orNext = true;
            Condition b; b.kind = ConditionKind::kSwimming;
            Condition c; c.kind = ConditionKind::kCombat;
            e.conditions = { a, b, c };
            EraseCondition(e, 1);  // (a or b) and c, minus b
            CHECK(e.conditions.size() == 2);
            CHECK(!e.conditions[0].orNext);  // a and c, never a or c

            a.orNext = true; b.orNext = true;
            e.conditions = { a, b, c };      // (a or b or c)
            EraseCondition(e, 1);
            CHECK(e.conditions[0].orNext);   // (a or c): b was mid-group

            e.conditions = { a, b, c };
            EraseCondition(e, 0);            // the head of a group
            CHECK(e.conditions.size() == 2);
            CHECK(e.conditions[0].orNext);   // (b or c) is untouched
            EraseCondition(e, 7);            // out of range is a no-op
            CHECK(e.conditions.size() == 2);
        }

        // No flag anywhere is the old and, clause for clause.
        indoors.orNext = false; swimming.orNext = false;
        r.conditions = { indoors, swimming };
        s = WorldSnapshot{};
        s.interior = true;
        CHECK(!AllMatch(r, s));
        s.swimming = true;
        CHECK(AllMatch(r, s));
    }

    {  // RenameBasesIn rewrites every kOutfit base naming a_from, leaves
       // every other rule (a different base name, kKeep, kRealGear) alone,
       // and reports the count RuleStore::RenameOutfitEverywhere logs.
        RuleSet rules;
        Rule    match1;
        match1.id                = "r1";
        match1.base.kind         = BaseKind::kOutfit;
        match1.base.outfitName   = "Town Clothes";
        Rule match2               = match1;
        match2.id                = "r2";
        Rule differentName        = match1;
        differentName.id          = "r3";
        differentName.base.outfitName = "Dungeon Gear";
        Rule keepBase;
        keepBase.id        = "r4";
        keepBase.base.kind = BaseKind::kKeep;
        rules = { match1, match2, differentName, keepBase };

        const auto changed = RenameBasesIn(rules, "Town Clothes", "Formal Wear");
        CHECK(changed == 2);
        CHECK(rules[0].base.outfitName == "Formal Wear");
        CHECK(rules[1].base.outfitName == "Formal Wear");
        CHECK(rules[2].base.outfitName == "Dungeon Gear");  // untouched
        CHECK(rules[3].base.kind == BaseKind::kKeep);       // untouched
    }
    {  // RenameBasesIn is a no-op for a blank a_from or a same-name "rename"
       // - neither is a real rename, and treating an empty base name as a
       // wildcard match would be a much worse bug than doing nothing.
        RuleSet rules;
        Rule    r;
        r.id              = "r1";
        r.base.kind       = BaseKind::kOutfit;
        r.base.outfitName = "Town Clothes";
        rules              = { r };

        CHECK(RenameBasesIn(rules, "", "Formal Wear") == 0);
        CHECK(rules[0].base.outfitName == "Town Clothes");
        CHECK(RenameBasesIn(rules, "Town Clothes", "Town Clothes") == 0);
        CHECK(rules[0].base.outfitName == "Town Clothes");
    }

    {  // kDialogue and kVampire are plain snapshot booleans, and negate has to
       // invert them like every other kind.
        WorldSnapshot s;
        Condition     dlg;
        dlg.kind = ConditionKind::kDialogue;
        Condition vamp;
        vamp.kind = ConditionKind::kVampire;

        CHECK(!Matches(dlg, s, "r", 0));
        CHECK(!Matches(vamp, s, "r", 0));

        s.inDialogue = true;
        s.vampire    = true;
        CHECK(Matches(dlg, s, "r", 0));
        CHECK(Matches(vamp, s, "r", 0));

        dlg.negate  = true;
        vamp.negate = true;
        CHECK(!Matches(dlg, s, "r", 0));
        CHECK(!Matches(vamp, s, "r", 0));
    }
    {  // kRegion is any-of over the snapshot's region list, because one cell
        WorldSnapshot s;
        s.regions = { FormKey{ "Skyrim.esm", 0x1000 }, FormKey{ "Dawnguard.esm", 0x2000 } };

        Condition c;
        c.kind = ConditionKind::kRegion;

        CHECK(!Matches(c, s, "r", 0));  // form unset

        c.form = FormKey{ "Dawnguard.esm", 0x2000 };
        CHECK(Matches(c, s, "r", 0));  // second entry, not just the first

        c.form = FormKey{ "Skyrim.esm", 0x1000 };
        CHECK(Matches(c, s, "r", 0));

        // Right id, wrong plugin: FormKey compares both, so this is a miss.
        c.form = FormKey{ "Dragonborn.esm", 0x1000 };
        CHECK(!Matches(c, s, "r", 0));

        // An interior has no regions at all; nothing may match there.
        c.form    = FormKey{ "Skyrim.esm", 0x1000 };
        s.regions.clear();
        CHECK(!Matches(c, s, "r", 0));
    }

    {  // One definition of the three-state word, shared by the editable card
        CHECK(std::string(RuleStateWord(true, true)) == "Active");
        CHECK(std::string(RuleStateWord(true, false)) == "Waiting");
        CHECK(std::string(RuleStateWord(false, false)) == "Off");
        CHECK(std::string(RuleStateWord(false, true)) == "Off");
    }

    {  // ---- the overlay row's hide toggle -------------------------------
        {  // Nothing there: one click puts a hide on it, another takes it off.
            Overlay ov;
            ToggleOverlayHide(ov, 2);
            CHECK(ov.size() == 1);
            CHECK(ov[2].kind == SlotEntry::Kind::kHide);
            CHECK(ov[2].style.Empty());
            ToggleOverlayHide(ov, 2);
            CHECK(ov.empty());
        }
        {  // The style survives the round trip. Before the row-wide click
            const OS::StyleRefKey picked{ "Markynaz.esl", 0x801 };
            Overlay               ov;
            ov[16] = styleEntry("Markynaz.esl", 0x801);
            ToggleOverlayHide(ov, 16);
            CHECK(ov[16].kind == SlotEntry::Kind::kHide);
            CHECK(ov[16].style == picked);
            ToggleOverlayHide(ov, 16);
            CHECK(ov[16].kind == SlotEntry::Kind::kStyle);
            CHECK(ov[16].style == picked);
        }
        {
            Overlay ov;
            ov[1] = SlotEntry{ SlotEntry::Kind::kPassthrough, {} };
            ToggleOverlayHide(ov, 1);
            CHECK(ov[1].kind == SlotEntry::Kind::kHide);
            ToggleOverlayHide(ov, 1);
            CHECK(ov.empty());
        }
        {  // A bit no outfit has is refused rather than stored.
            Overlay ov;
            ToggleOverlayHide(ov, OS::kBitCount);
            CHECK(ov.empty());
        }
        {  // And a covered key is still not a difference. SameOverlay
            Overlay bare;
            bare[16] = hideEntry();
            Overlay covered;
            covered[16] = SlotEntry{ SlotEntry::Kind::kHide,
                                     OS::StyleRefKey{ "Markynaz.esl", 0x801 } };
            CHECK(SameOverlay(bare, covered));
        }
    }

    {
        using namespace OS::Undress;
        const std::uint32_t body  = 1u << OS::kBitBody;
        const std::uint32_t hands = 1u << OS::kBitHands;
        const std::uint32_t feet  = 1u << OS::kBitFeet;
        const std::uint32_t cloak = 1u << OS::kBitCloak;

        {  // a mod's unequip strips exactly the slots the piece covered
            CHECK(OnUnequip(0, body | hands, false, true) == (body | hands));
        }
        {  // strips accumulate across pieces
            CHECK(OnUnequip(body, feet, false, true) == (body | feet));
        }
        {  // taking a piece off inside an item menu is the player's own act, so
           // it strips nothing and it leaves a standing strip alone
            CHECK(OnUnequip(0, body, true, true) == 0);
            CHECK(OnUnequip(feet, body, true, true) == feet);
        }
        {  // the setting off: nothing is ever stripped
            CHECK(OnUnequip(0, body, false, false) == 0);
        }
        {  // the way back is per slot: anything real in a slot returns it
            CHECK(Reconcile(body | hands | feet, hands) == (body | feet));
            CHECK(Reconcile(0, body) == 0);
        }
        {  // a swap whose events arrive equip first still nets out, because
           // the deferred read sees the slot full and clears the stale bit for
           // good instead of masking it for one frame
            std::uint32_t s = 0;
            s = Reconcile(s, body);
            s = OnUnequip(s, body, false, true);
            s = Reconcile(s, body);
            CHECK(s == 0);
        }
        {  // a stripped slot's style stops drawing, its neighbours keep theirs
            OS::Outfit o;
            o.SetStyle(OS::kBitBody, OS::StyleRefKey{ "A.esp", 0x800 });
            o.SetStyle(OS::kBitFeet, OS::StyleRefKey{ "A.esp", 0x801 });
            const auto out = Apply(o, body);
            CHECK(out.EntryFor(OS::kBitBody).kind == SlotEntry::Kind::kPassthrough);
            CHECK(out.EntryFor(OS::kBitFeet).kind == SlotEntry::Kind::kStyle);
            CHECK(out.EntryFor(OS::kBitFeet).style.localFormID == 0x801);
        }
        {  // a hide is left alone: over an empty real slot it draws the same
           // nothing a passthrough would, and keeping it keeps the key it covers
            OS::Outfit o;
            o.SetStyle(OS::kBitBody, OS::StyleRefKey{ "A.esp", 0x800 });
            o.SetHide(OS::kBitBody);
            const auto out = Apply(o, body);
            CHECK(out.EntryFor(OS::kBitBody).kind == SlotEntry::Kind::kHide);
            CHECK(out.EntryFor(OS::kBitBody).style.localFormID == 0x800);
        }
        {  // The mask is an edge, not a state. A cloak styled onto a slot no
           // real item ever sat in has no unequip behind it, so it survives
           // however empty the real slot is
            OS::Outfit o;
            o.SetStyle(OS::kBitCloak, OS::StyleRefKey{ "A.esp", 0x802 });
            const std::uint32_t stripped = Reconcile(OnUnequip(0, body, false, true), 0);
            CHECK((stripped & cloak) == 0);
            const auto out = Apply(o, stripped);
            CHECK(out.EntryFor(OS::kBitCloak).kind == SlotEntry::Kind::kStyle);
        }
        {  // Touches lets the caller skip the copy when the mask changes nothing
            OS::Outfit o;
            o.SetStyle(OS::kBitBody, OS::StyleRefKey{ "A.esp", 0x800 });
            CHECK(!Touches(o, 0));
            CHECK(Touches(o, body));
            CHECK(!Touches(o, hands));
        }
        {  // bits past the slot range are ignored, not shifted into
            OS::Outfit o;
            o.SetStyle(OS::kBitBody, OS::StyleRefKey{ "A.esp", 0x800 });
            const auto out = Apply(o, 0xFFFFFFFFu);
            CHECK(out.EntryFor(OS::kBitBody).kind == SlotEntry::Kind::kPassthrough);
        }
    }

    if (g_failures == 0) {
        std::printf("all RuleModel tests passed\n");
    }
    return g_failures;
}
