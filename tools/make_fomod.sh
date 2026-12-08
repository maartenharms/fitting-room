#!/usr/bin/env bash
# Builds the Fitting Room FOMOD installer zip, the release artifact.
#
# One DLL loads on SE 1.5.97 and AE 1.6.1130+, so there's no SE/AE choice. The
# installer's questions only pick the starting settings.ini: every answer
# installs the same files.
#
# Zip layout: fomod/, Images/, core/ (everything installed to Data, the ESP
# included), settings/<setup>-<colours>-<face>/settings.ini, and LICENSE and a
# short README.txt at the root, which aren't installed.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VER="$(sed -n 's/^project(FittingRoom VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
DLL="$ROOT/build/release/FittingRoom.dll"
STAGE="$ROOT/release/fomod-stage"
ZIP="$ROOT/release/FittingRoom-$VER.zip"
# A zip with the banner standing in for missing pictures is a test build, and
# is named so it can't be uploaded as the release
if [ "${FR_ALLOW_MISSING_SHOTS:-0}" = "1" ]; then
    ZIP="$ROOT/release/FittingRoom-$VER-TEST-no-shots.zip"
fi

[ -f "$DLL" ] || { echo "no DLL at $DLL - build first"; exit 1; }

# A diagnostic build never takes the release name, as it doubles every log and
# forces the appearance watch on. The DLL is asked, not the cache, as the DLL is
# what ships
if grep -qa -- "-diag" "$DLL" 2>/dev/null ||
   grep -qa "DIAGNOSTIC BUILD" "$DLL" 2>/dev/null; then
    ZIP="${ZIP%.zip}-DIAG-do-not-upload.zip"
    echo "*** the DLL is a DIAGNOSTIC build: naming the archive $(basename "$ZIP")"
fi

# The unlock rules ship or nothing does. The palette carries rarities and the
# plugin promotes earned colours into the save on load, so without rules every
# colour would be handed out at level 1, permanently
RULES_DIR="$ROOT/dist/FUCKs/Fitting Room/Unlocks"
ls "$RULES_DIR"/*.json >/dev/null 2>&1 || {
    echo "no unlock rules in $RULES_DIR"
    echo "The dye palette ships rarities and the plugin promotes on load, so"
    echo "packaging without rules frees all 306 colours PERMANENTLY on every"
    echo "character who loads this build. Add the rules before releasing."
    exit 1
}

# The rules must also cover the palette: a rarity with no tier, an override for
# an unknown id or a threshold a new character already meets each frees a colour
# for good. The checker parses both sides, so nothing here can drift from them
PY=""
for candidate in python3 python; do
    command -v "$candidate" >/dev/null 2>&1 && { PY="$candidate"; break; }
done
[ -n "$PY" ] || {
    echo "neither python3 nor python is on PATH, so the unlock rules cannot be checked."
    echo "Refusing to package rather than shipping them unread."
    exit 1
}
"$PY" "$ROOT/tools/check_dye_rules.py" || {
    echo
    echo "The unlock rules do not cover the dye packs, and every problem above"
    echo "frees a colour PERMANENTLY on every character who loads this build."
    echo "Fix dist/FUCKs/Fitting Room/Unlocks before releasing."
    exit 1
}

# Every picture ModuleConfig.xml names must exist, and not be the banner saved
# under a shot's name. Checked before the old zip is removed, so a refusal
# leaves it. FR_ALLOW_MISSING_SHOTS=1 ships the banner in a missing picture's
# place, for a test zip. The shot list is docs/release/fomod-shots.md
BANNER_SUM=""
if [ -f "$ROOT/fomod/banner.png" ]; then
    BANNER_SUM="$(md5sum "$ROOT/fomod/banner.png" | cut -d' ' -f1)"
fi
# Pictures that are the banner on purpose, by name
BANNER_BY_DESIGN=("face-page.png")
STAND_IN=()
missing=0
while IFS= read -r img; do
    # if/then, as a false test ending an && list aborts under set -e
    if [ -f "$ROOT/fomod/images/$img" ]; then
        if [ -n "$BANNER_SUM" ] &&
           [ "$(md5sum "$ROOT/fomod/images/$img" | cut -d' ' -f1)" = "$BANNER_SUM" ]; then
            by_design=0
            for allowed in "${BANNER_BY_DESIGN[@]}"; do
                if [ "$allowed" = "$img" ]; then
                    by_design=1
                fi
            done
            if [ "$by_design" = 1 ]; then
                echo "fomod/images/$img is the banner by design (docs/release/fomod-shots.md)"
            elif [ "${FR_ALLOW_MISSING_SHOTS:-0}" = "1" ]; then
                echo "WARNING: fomod/images/$img IS the banner, not a screenshot (test zip only)"
            else
                echo "fomod/images/$img is byte for byte fomod/banner.png, so it is the"
                echo "  banner standing in rather than a screenshot of that option."
                missing=1
            fi
        fi
        continue
    fi
    if [ "${FR_ALLOW_MISSING_SHOTS:-0}" = "1" ]; then
        echo "WARNING: fomod/images/$img is missing, shipping the banner in its place (test zip only)"
        STAND_IN+=("$img")
    else
        echo "missing installer picture: fomod/images/$img (named by fomod/ModuleConfig.xml)"
        missing=1
    fi
done < <(sed -n 's/.*<image path="Images\\\([^"]*\)".*/\1/p' "$ROOT/fomod/ModuleConfig.xml" | sort -u)
[ "$missing" = 0 ] || {
    echo "The shot list is docs/release/fomod-shots.md. Take the pictures, drop them"
    echo "in fomod/images/, and package again. FR_ALLOW_MISSING_SHOTS=1 builds a"
    echo "test zip with the banner standing in."
    exit 1
}

# The installer copy is unisex: nothing in ModuleConfig.xml calls the
# character "her" or "she"
if grep -qiE '\b(her|hers|she|herself)\b' "$ROOT/fomod/ModuleConfig.xml"; then
    echo "fomod/ModuleConfig.xml calls the player's character 'her'. The installer copy is unisex:"
    grep -niE '\b(her|hers|she|herself)\b' "$ROOT/fomod/ModuleConfig.xml"
    echo "Use 'your character', or they/them."
    exit 1
fi

# The skins folder must be in dist with a file in it, as a zip can't carry an
# empty folder and every skin link needs it to exist
[ -f "$ROOT/dist/textures/FittingRoom/skins/README.txt" ] || {
    echo "dist/textures/FittingRoom/skins/README.txt is missing."
    echo "That folder is where the Overlays page hard-links skins to, and"
    echo "SkinRivals resolves its real path by opening it. With no mod supplying"
    echo "it, every skin link is refused. A zip cannot carry an empty directory,"
    echo "so the folder needs a file in it to survive packaging."
    exit 1
}

rm -rf "$STAGE" "$ZIP"

# FOMOD metadata and banner
mkdir -p "$STAGE/fomod" "$STAGE/Images"
cp "$ROOT/fomod/info.xml" "$ROOT/fomod/ModuleConfig.xml" "$STAGE/fomod/"
cp "$ROOT/fomod/banner.png" "$STAGE/Images/fittingroom.png"

# The per-option pictures, checked above
if ls "$ROOT/fomod/images/"*.png >/dev/null 2>&1; then
    cp "$ROOT/fomod/images/"*.png "$STAGE/Images/"
fi
# ${arr[@]+"${arr[@]}"}, as an empty array is "unbound" under set -u on older
# bashes
for img in ${STAND_IN[@]+"${STAND_IN[@]}"}; do
    cp "$ROOT/fomod/banner.png" "$STAGE/Images/$img"
done

# core: everything installed to Data
mkdir -p "$STAGE/core/SKSE/Plugins"
cp "$DLL" "$STAGE/core/SKSE/Plugins/"
mkdir -p "$STAGE/core/FUCKs"
cp -r "$ROOT/dist/FUCKs/Fitting Room" "$STAGE/core/FUCKs/Fitting Room"
# Both rule files ship to every install: a rule can only lock, and with
# bDyeUnlocks off nothing is gated. None of them needs the ESP
[ -f "$STAGE/core/FUCKs/Fitting Room/Unlocks/eso.json" ] ||
    { echo "core lost Unlocks/eso.json, which every install needs"; exit 1; }
[ -f "$STAGE/core/FUCKs/Fitting Room/Unlocks/lore.json" ] ||
    { echo "core lost Unlocks/lore.json, so a Lore-friendly player would get the"
      echo "rarity tiers instead of the authored quest and location rules."; exit 1; }
cp -r "$ROOT/dist/Scripts" "$STAGE/core/Scripts"
cp -r "$ROOT/dist/Interface" "$STAGE/core/Interface"  # FLICK translation (Fitting Room_ENGLISH.txt)

# The skins folder, kept by its README.txt as a zip can't hold an empty one
cp -r "$ROOT/dist/textures" "$STAGE/core/textures"
[ -f "$STAGE/core/textures/FittingRoom/skins/README.txt" ] ||
    { echo "core has no textures/FittingRoom/skins - every skin link would be"
      echo "refused on a clean install. The folder needs a file in it to survive"
      echo "the zip; see dist/textures/FittingRoom/skins/README.txt."; exit 1; }

# Every top-level entry in core must be named in requiredInstallFiles, or the
# installer drops it without a word
for entry in "$STAGE/core"/*; do
    name="$(basename "$entry")"
    if ! grep -qF "core\\$name" "$STAGE/fomod/ModuleConfig.xml"; then
        echo "core/$name is in the zip but fomod/ModuleConfig.xml never installs it."
        echo "Add it to <requiredInstallFiles>, or it ships and is discarded:"
        echo "    <folder source=\"core\\$name\" destination=\"$name\" priority=\"0\"/>"
        exit 1
    fi
done

# The Seamstone ESP ships to every install, so the playstyle switch always
# works. It must stay ESL-flagged, as it would otherwise take a load order slot
# from players who chose Free-form
cp "$ROOT/dist/optional/FittingRoomLore.esp" "$STAGE/core/FittingRoomLore.esp"
"$PY" - "$STAGE/core/FittingRoomLore.esp" <<'ESL' || exit 1
import struct, sys
with open(sys.argv[1], "rb") as fh:
    sig, size, flags = struct.unpack("<4sII", fh.read(12))
if sig != b"TES4":
    sys.exit("FittingRoomLore.esp does not start with a TES4 header")
if not flags & 0x200:
    sys.exit("FittingRoomLore.esp is NOT ESL-flagged (flags 0x%08X). It now ships to\n"
             "every install, so an un-flagged copy would spend one of the 254 regular\n"
             "load order slots on someone who chose Free-form." % flags)
ESL
# The Seamstone's Inventory Injector icon rule. Its name must match the ESP's,
# as Inventory Injector only reads a rules file for a loaded plugin of that name
mkdir -p "$STAGE/core/SKSE/Plugins/InventoryInjector"
cp "$ROOT/dist/SKSE/Plugins/InventoryInjector/FittingRoomLore.json" \
   "$STAGE/core/SKSE/Plugins/InventoryInjector/"

# The starting settings: twelve flavours, setup x colours x face, all
# generated from the one template. Every key a playstyle preset sets must be in
# the template, as a missing key falls to the DLL's default, which was written
# for the other playstyle
for setup in lore freeform; do
  for colours in earn free; do
   for face in safe full; do
    dir="$STAGE/settings/$setup-$colours-$face"
    mkdir -p "$dir"
    out="$dir/settings.ini"

    # Every flavour goes through one sed, the unchanged one included, so all share
    # the template's CRLF line endings
    seds=()
    if [ "$setup" = "freeform" ]; then
      seds+=(-e 's/^iCostMode=2/iCostMode=0/')
      seds+=(-e 's/^bRequireSeamstone=1/bRequireSeamstone=0/')
      seds+=(-e 's/^bRequireWornForStyles=1/bRequireWornForStyles=0/')
      seds+=(-e 's/^bCollectionOnly=1/bCollectionOnly=0/')
      seds+=(-e 's/^; Starting settings: LORE-FRIENDLY.*/; Starting settings: FREE-FORM (no cost, no Seamstone gate, dress out of nothing)./')
    fi
    if [ "$colours" = "free" ]; then
      seds+=(-e 's/^bDyeUnlocks=1/bDyeUnlocks=0/')
    fi
    # The template ships the full face answer, so only 'safe' substitutes
    if [ "$face" = "safe" ]; then
      seds+=(-e 's/^bReassertAppearance=1/bReassertAppearance=0/')
      seds+=(-e 's/^bLooksRaceMenu=1/bLooksRaceMenu=0/')
      seds+=(-e 's/^bLooks=1/bLooks=0/')
    fi
    # A no-op, so the array is never empty
    seds+=(-e 's/^$/^/; s/^\^$//')
    sed "${seds[@]}" "$ROOT/dist/optional/settings/settings.ini" > "$out"

    if [ "$setup" = "freeform" ]; then
      grep -q '^iCostMode=0' "$out" ||
        { echo "$setup-$colours: iCostMode substitution failed"; exit 1; }
      grep -q '^bRequireSeamstone=0' "$out" ||
        { echo "$setup-$colours: bRequireSeamstone substitution failed"; exit 1; }
      grep -q '^bRequireWornForStyles=0' "$out" ||
        { echo "$setup-$colours: bRequireWornForStyles substitution failed"; exit 1; }
      grep -q '^bCollectionOnly=0' "$out" ||
        { echo "$setup-$colours: bCollectionOnly substitution failed"; exit 1; }
      grep -q '^; Starting settings: FREE-FORM' "$out" ||
        { echo "$setup-$colours: header substitution failed"; exit 1; }
    else
      # The lore side is the template as is, so this catches the template drifting
      grep -q '^iCostMode=2' "$out" ||
        { echo "$setup-$colours: template no longer ships iCostMode=2"; exit 1; }
      grep -q '^bRequireWornForStyles=1' "$out" ||
        { echo "$setup-$colours: template no longer ships bRequireWornForStyles=1"; exit 1; }
      grep -q '^bCollectionOnly=1' "$out" ||
        { echo "$setup-$colours: template no longer ships bCollectionOnly=1"; exit 1; }
    fi

    if [ "$colours" = "free" ]; then
      grep -q '^bDyeUnlocks=0' "$out" ||
        { echo "$setup-$colours: bDyeUnlocks substitution failed"; exit 1; }
    else
      grep -q '^bDyeUnlocks=1' "$out" ||
        { echo "$setup-$colours: template no longer ships bDyeUnlocks=1"; exit 1; }
    fi

    # The face keys, guarded both ways, as they decide whether a RaceMenu face may
    # be rewritten
    case "$face" in
      safe)
        grep -q '^bReassertAppearance=0' "$out" ||
          { echo "$setup-$colours-$face: bReassertAppearance substitution failed"; exit 1; }
        grep -q '^bLooksRaceMenu=0' "$out" ||
          { echo "$setup-$colours-$face: bLooksRaceMenu substitution failed"; exit 1; }
        grep -q '^bLooks=0' "$out" ||
          { echo "$setup-$colours-$face: bLooks substitution failed"; exit 1; }
        ;;
      full)
        grep -q '^bReassertAppearance=1' "$out" ||
          { echo "$setup-$colours-$face: template no longer ships bReassertAppearance=1"; exit 1; }
        grep -q '^bLooksRaceMenu=1' "$out" ||
          { echo "$setup-$colours-$face: template no longer ships bLooksRaceMenu=1"; exit 1; }
        grep -q '^bLooks=1' "$out" ||
          { echo "$setup-$colours-$face: template no longer ships bLooks=1"; exit 1; }
        ;;
    esac

    # The colour repair isn't part of the face question and ships on in every
    # flavour
    grep -q '^bKeepColoursAfterRebuild=1' "$out" ||
      { echo "$setup-$colours-$face: bKeepColoursAfterRebuild must ship =1 in every flavour"; exit 1; }

    # The same in every flavour, so only the template drifting could change them
    grep -q '^fUiScale=0.63' "$out" ||
      { echo "$setup-$colours: template no longer ships fUiScale=0.63"; exit 1; }
    # Every sidebar page ships on, as a missing page key takes the DLL's default.
    # bLooks is checked with the face keys
    for page in bStyles bDye bBodies bShape bOverlays bPresets bRules; do
      grep -q "^$page=1" "$out" ||
        { echo "$setup-$colours-$face: template no longer ships $page=1 (every page ships on)"; exit 1; }
    done
   done
  done
done

# Each flavour may differ from lore-earn-safe only where its answers say, and
# the count is worked out rather than typed
for setup in lore freeform; do
  for colours in earn free; do
   for face in safe full; do
    flavour="$setup-$colours-$face"
    [ "$flavour" = "lore-earn-safe" ] && continue
    want=0
    [ "$setup" = "freeform" ] && want=$((want + 5))
    [ "$colours" = "free" ] && want=$((want + 1))
    [ "$face" = "full" ] && want=$((want + 3))
    want=$((want * 2))
    n="$(diff "$STAGE/settings/lore-earn-safe/settings.ini" \
              "$STAGE/settings/$flavour/settings.ini" |
         grep -c '^[<>]' || true)"
    [ "$n" = "$want" ] ||
      { echo "settings/$flavour differs from lore-earn-safe by $n lines, expected $want"; exit 1; }
   done
  done
done
# Every flavour must have a conditionalFileInstalls pattern, or that set of
# answers installs no ini at all
for setup in lore freeform; do
  for colours in earn free; do
   for face in safe full; do
    flavour="$setup-$colours-$face"
    grep -q "settings\\\\$flavour\\\\settings.ini" "$ROOT/fomod/ModuleConfig.xml" ||
      { echo "ModuleConfig.xml has no conditionalFileInstalls pattern installing"
        echo "settings\\$flavour\\settings.ini, so that combination of answers"
        echo "would install no ini and silently ignore what the player chose."
        exit 1; }
   done
  done
done

# The lore side ships iCostMode=2, the Seamstone's charge. A fresh stone is
# empty, so this stays only while it can be filled: the editor's Refill button
# and the stone's own item card. bRequireWornForStyles decides whether outfits
# draw at all, so it's guarded both ways

# Only LICENSE and a README.txt pointer go in the zip. The docs live on GitHub
cp "$ROOT/LICENSE" "$STAGE/"
cat > "$STAGE/README.txt" <<'EOF'
Fitting Room
ESO-style transmog for Skyrim: wear your saved outfits as a pure appearance
layer over your real gear. Stats, enchantments and weight never change.

Documentation, changelog, source code and issue tracker:
  https://github.com/maartenharms/fitting-room

Licensed under GPL-3.0 (see LICENSE).
EOF

(cd "$STAGE" && powershell -NoProfile -Command \
    "Compress-Archive -Path * -DestinationPath '$(cygpath -w "$ZIP")' -Force")

echo "packaged FOMOD: $ZIP"
unzip -l "$ZIP"
