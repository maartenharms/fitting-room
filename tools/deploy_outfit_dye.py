"""Hand copy of the Fitting Room DLL and PDB from build\\release into the MO2
slot the Lumos 20 sync profile runs, with the nacre pair backed up first and
both ends hashed. Python, not PowerShell: the slot name carries a wildcard."""
import hashlib
import os
import shutil
import sys

SRC = r"C:\Studios\Mod Studio\Fitting Room\.claude\worktrees\commonlib-ng\build\release"
DST = r"C:\Games\Nolvus\Instances\Nolvus Awakening\MODS\mods\Fitting Room [outfit-dye]\SKSE\Plugins"
STAMP = "20260916-pre-teardown"


def md5(p):
    return hashlib.md5(open(p, "rb").read()).hexdigest().upper()


ok = True
for name in ("FittingRoom.dll", "FittingRoom.pdb"):
    dst = os.path.join(DST, name)
    bak = dst + ".bak-" + STAMP
    if os.path.exists(dst) and not os.path.exists(bak):
        shutil.copy2(dst, bak)
        print(f"backed up {name} {md5(bak)[:8]} -> {os.path.basename(bak)}")
    src = os.path.join(SRC, name)
    shutil.copy2(src, dst)
    a, b = md5(src), md5(dst)
    print(f"{name}: build {a} ({os.path.getsize(src)} B)  slot {b} ({os.path.getsize(dst)} B)  {'MATCH' if a == b else 'MISMATCH'}")
    ok = ok and a == b

# The translation file rides along. A label added since the last copy shows its
# raw $FR_ key in game when this is stale, and on 2026-09-18 the slot was found
# two commits behind because this script only ever carried the DLL and the PDB.
TRANS = os.path.join("Interface", "Translations", "Fitting Room_ENGLISH.txt")
trans_src = os.path.join(os.path.dirname(os.path.dirname(SRC)), "dist", TRANS)
trans_dst = os.path.join(os.path.dirname(os.path.dirname(DST)), TRANS)
trans_bak = trans_dst + ".bak-20260918-pre-undress"
if os.path.exists(trans_dst) and not os.path.exists(trans_bak):
    shutil.copy2(trans_dst, trans_bak)
    print(f"backed up translation {md5(trans_bak)[:8]} -> {os.path.basename(trans_bak)}")
os.makedirs(os.path.dirname(trans_dst), exist_ok=True)
shutil.copy2(trans_src, trans_dst)
a, b = md5(trans_src), md5(trans_dst)
print(f"translation: dist {a} ({os.path.getsize(trans_src)} B)  slot {b} ({os.path.getsize(trans_dst)} B)  {'MATCH' if a == b else 'MISMATCH'}")
ok = ok and a == b

print("slot listing:")
for f in sorted(os.listdir(DST)):
    if f.startswith("FittingRoom."):
        p = os.path.join(DST, f)
        print(f"  {md5(p)[:8]} {os.path.getsize(p):>10} {f}")
sys.exit(0 if ok else 1)
