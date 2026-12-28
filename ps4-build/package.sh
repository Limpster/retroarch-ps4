#!/bin/bash
# package.sh <menu|full>: build the PKG. "full" also carries every core.
set -eo pipefail; . "$(dirname "$0")/env.sh"; T=$OO_PS4_TOOLCHAIN; P="dotnet $ROOT/pkgtool/PkgTool.Core.dll"
if [ "$1" = full ]; then ID=RAFX00002; TITLE="RetroArch Komplett"; LABEL=RETROARCHCOMPLET; else ID=RAFX00001; TITLE="RetroArch Audio Fix"; LABEL=RETROARCHAUDIOFX; fi
CID=IV0000-${ID}_00-$LABEL; D=$ROOT/pkg-$1; rm -rf "$D"; mkdir -p "$D/sce_sys/about" "$D/sce_module"; cd "$D"
cp "$ROOT/out/eboot.bin" .; cp "$T/src/modules/libc/libc.prx" "$T/src/modules/libSceFios2/libSceFios2.prx" sce_module/; cp "$T/src/modules/right/right.sprx" sce_sys/about/
cp "$HERE/icon0.png" sce_sys/icon0.png; if [ "$1" = full ]; then # cores, their descriptions and the menu themes
  cp -r "$ROOT/out/cores" cores
  fetch libretro/libretro-core-info 949b1ff9db5ff6790e78c874c6a16dbe5cf3bb21 "$ROOT/info"; mkdir info
  for c in cores/*.self; do n=$(basename "$c" _ps4.self); [ -f "$ROOT/info/$n.info" ] && cp "$ROOT/info/$n.info" info/ || echo "no info: $n"; done
  fetch libretro/retroarch-assets dd61d066d981ee34a7dc9ca56d98b78dcaa30855 "$ROOT/assets"; mkdir assets
  for d in xmb ozone glui rgui fonts pkg sounds wallpapers COPYING; do cp -r "$ROOT/assets/$d" assets/; done
  # Icons as of RetroArch 1.8.8 on top: later sets dropped themes and files its menus use.
  fetch libretro/retroarch-assets 8827a81bc65462d44661227a75f168cda0a95acc "$ROOT/assets188"
  for d in xmb ozone glui rgui pkg sounds; do cp -r "$ROOT/assets188/$d" assets/; done
  [ -d assets/xmb/custom ] || cp -r assets/xmb/daite assets/xmb/custom # the menu's "Custom" icon theme
  for t in monochrome flatui retroactive retrosystem pixel neoactive systematic dot-art custom automatic; do
    [ $t = monochrome ] || cp -r --update=none assets/xmb/monochrome/png/. "assets/xmb/$t/png/" # fill gaps, pixel lacks 69 icons
    [ -f "assets/xmb/$t/png/setting.png" ] || { echo "::error::icon theme $t is incomplete"; exit 1; }; done
  for t in dark light nord gruvbox_dark sidebar icons; do [ -d "assets/ozone/png/$t" ] || { echo "::error::ozone theme $t missing"; exit 1; }; done
  # PPSSPP needs its data files; the core falls back to /app0/ppsspp.
  A=$ROOT/ppsspp-assets; git init -q "$A"; git -C "$A" fetch -q --depth 1 --filter=blob:none https://github.com/hrydgard/ppsspp "$(grep '^ppsspp|' "$HERE/cores.txt" | cut -d'|' -f3)"
  git -C "$A" checkout -q FETCH_HEAD -- assets; cp -r "$A/assets" ppsspp; [ -f ppsspp/compat.ini ]
fi
S=sce_sys/param.sfo; $P sfo_new $S; s(){ $P sfo_setentry $S "$1" --type "$2" --maxsize "$3" --value "$4"; }
s APP_TYPE Integer 4 1; s APP_VER Utf8 8 01.03; s ATTRIBUTE Integer 4 0; s CATEGORY Utf8 4 gde; s FORMAT Utf8 4 obs; s CONTENT_ID Utf8 48 "$CID"
s DOWNLOAD_DATA_SIZE Integer 4 0; s SYSTEM_VER Integer 4 0; s TITLE Utf8 128 "$TITLE"; s TITLE_ID Utf8 12 $ID; s VERSION Utf8 8 01.03
python3 "$HERE/mkgp4.py" "$CID" > ../pkg.gp4 && mv ../pkg.gp4 pkg.gp4
$P pkg_build pkg.gp4 .; $P pkg_validate "$CID.pkg" | tee v.txt | tail -15; ! grep -q '^\[FAIL\]\|^\[BAD\]' v.txt
mkdir -p "$ROOT/release"; mv "$CID.pkg" "$ROOT/release/"
