#!/bin/bash
# package.sh <app|cores>: build a PKG. "app" is RetroArch with its themes, core
# info, databases, shaders and overlays; "cores" installs the cores, see installer.c.
set -eo pipefail; . "$(dirname "$0")/env.sh"; T=$OO_PS4_TOOLCHAIN; P="dotnet $ROOT/pkgtool/PkgTool.Core.dll"; VER=01.02
case "$1" in
  app) ID=RAFX00003; TITLE="RetroArch 1.22.2"; LABEL=RETROARCH0001222; BIN=eboot.bin; IMG=app;;
  cores) ID=RAFX00004; TITLE="RetroArch Cores"; LABEL=RETROARCH00CORES; BIN=installer.bin; IMG=cores;;
  *) echo "usage: $0 app|cores"; exit 1;;
esac
CID=IV0000-${ID}_00-$LABEL; [ ${#CID} = 36 ]; D=$ROOT/pkg-$1; rm -rf "$D"; mkdir -p "$D/sce_sys/about" "$D/sce_module"; cd "$D"
sha(){ grep "^$1|" "$HERE/cores.txt" | cut -d'|' -f3; }
# files <owner/repo> <commit> <dir> <path>: just one directory of a repository
files(){ git init -q "$3"; git -C "$3" fetch -q --depth 1 --filter=blob:none "https://github.com/$1" "$2"; git -C "$3" checkout -q FETCH_HEAD -- "$4"; }
cp "$ROOT/out/$BIN" eboot.bin; cp "$T/src/modules/libc/libc.prx" "$T/src/modules/libSceFios2/libSceFios2.prx" sce_module/; cp "$T/src/modules/right/right.sprx" sce_sys/about/
cp "$HERE/img/$IMG-icon0.png" sce_sys/icon0.png; cp "$HERE/img/$IMG-pic0.png" sce_sys/pic0.png
if [ "$1" = cores ]; then
  cp -r "$ROOT/out/cores" cores; [ -n "$(ls cores)" ]
  { echo "${GITHUB_RUN_ID:-local}"; cat cores/* | sha256sum; } > build-id.txt
  files hrydgard/ppsspp "$(sha ppsspp)" "$ROOT/ppsspp-assets" assets; mkdir system; cp -r "$ROOT/ppsspp-assets/assets" system/PPSSPP; [ -f system/PPSSPP/compat.ini ]
else
  fetch libretro/libretro-core-info 949b1ff9db5ff6790e78c874c6a16dbe5cf3bb21 "$ROOT/info"; mkdir info
  cut -d'|' -f1 "$HERE/cores.txt" | while read -r n; do cp "$ROOT/info/${n}_libretro.info" info/ 2>/dev/null || echo "no info: $n"; done
  # Upstream has no info for the old mupen64plus core.
  sed 's/^display_name = .*/display_name = "Nintendo - Nintendo 64 (Mupen64Plus)"/; s/^corename = .*/corename = "Mupen64Plus"/' "$ROOT/info/mupen64plus_next_libretro.info" > info/mupen64plus_libretro.info
  sed 's/^display_name = .*/display_name = "Nintendo - Nintendo 64 (Mupen64Plus-Next Vulkan)"/; s/^corename = .*/corename = "Mupen64Plus-Next Vulkan"/' "$ROOT/info/mupen64plus_next_libretro.info" > info/mupen64plus_next_vulkan_libretro.info
  fetch libretro/retroarch-assets dd61d066d981ee34a7dc9ca56d98b78dcaa30855 "$ROOT/assets"; mkdir assets
  for d in xmb ozone glui rgui fonts pkg sounds wallpapers COPYING; do cp -r "$ROOT/assets/$d" assets/; done
  rm -rf assets/pkg/wiiu
  # Every icon theme and ozone colour theme the menus offer has to be there; pixel lacks 69 icons.
  for t in $(sed -n '/^const char\* *xmb_theme_ident/,/^}/s/.*return "\([^"]*\)".*/\1/p' "$RA/menu/drivers/xmb.c" | sort -u); do
    [ "$t" = custom ] && continue; [ "$t" != pixel ] || cp -r --update=none assets/xmb/monochrome/png/. "assets/xmb/$t/png/"
    [ -f "assets/xmb/$t/png/setting.png" ] || { echo "::error::icon theme $t is incomplete"; exit 1; }; done
  for t in $(sed -n 's/^   "\([a-z_]*\)",\? *\/\* name \*\/$/\1/p' "$RA/menu/drivers/ozone.c"); do
    ls "assets/ozone/png/$t/"*.png >/dev/null || { echo "::error::ozone theme $t is missing"; exit 1; }; echo "ozone theme $t"; done
  files libretro/libretro-database ebd053693daaf0b355afad39ef9a0d4d0c892f2f "$ROOT/db" rdb; mkdir database; cp -r "$ROOT/db/rdb" database/rdb
  fetch libretro/glsl-shaders 4e970d4c16a9ea46ae3426d9c339a47326d85082 "$ROOT/glsl"; mkdir shaders; cp -r "$ROOT/glsl" shaders/shaders_glsl
  fetch libretro/common-overlays d57cf07471b513557551e40e220d163847679464 "$ROOT/overlays"; cp -r "$ROOT/overlays" overlays; mkdir -p overlays/keyboards
  # For the cores that draw with Vulkan.
  fetch libretro/slang-shaders 4020ae98fbfe32e0e45938a65efa232d89bf7d03 "$ROOT/slang"; cp -r "$ROOT/slang" shaders/shaders_slang; rm -rf shaders/shaders_slang/{test,.git*}
  rm -rf shaders/shaders_glsl/.git* overlays/.git*; touch overlays/keyboards/.keep
fi
find . -type d -empty -delete
S=sce_sys/param.sfo; $P sfo_new $S; s(){ $P sfo_setentry $S "$1" --type "$2" --maxsize "$3" --value "$4"; }
s APP_TYPE Integer 4 1; s APP_VER Utf8 8 $VER; s ATTRIBUTE Integer 4 0; s CATEGORY Utf8 4 gde; s FORMAT Utf8 4 obs; s CONTENT_ID Utf8 48 "$CID"
s DOWNLOAD_DATA_SIZE Integer 4 0; s SYSTEM_VER Integer 4 0; s TITLE Utf8 128 "$TITLE"; s TITLE_ID Utf8 12 $ID; s VERSION Utf8 8 $VER
python3 "$HERE/mkgp4.py" "$CID" > ../pkg.gp4 && mv ../pkg.gp4 pkg.gp4
$P pkg_build pkg.gp4 .; $P pkg_validate "$CID.pkg" | tee v.txt | tail -15; ! grep -q '^\[FAIL\]\|^\[BAD\]' v.txt
mkdir -p "$ROOT/release"; mv "$CID.pkg" "$ROOT/release/"
