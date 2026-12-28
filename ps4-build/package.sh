#!/bin/bash
# package.sh <menu|full>: build the PKG. "full" also carries every core.
set -eo pipefail; . "$(dirname "$0")/env.sh"; T=$OO_PS4_TOOLCHAIN; P="dotnet $ROOT/pkgtool/PkgTool.Core.dll"
if [ "$1" = full ]; then ID=RAFX00002; TITLE="RetroArch Komplett"; LABEL=RETROARCHCOMPLET; else ID=RAFX00001; TITLE="RetroArch Audio Fix"; LABEL=RETROARCHAUDIOFX; fi
CID=IV0000-${ID}_00-$LABEL; D=$ROOT/pkg-$1; rm -rf "$D"; mkdir -p "$D/sce_sys/about" "$D/sce_module"; cd "$D"
cp "$ROOT/out/eboot.bin" .; cp "$T/src/modules/libc/libc.prx" "$T/src/modules/libSceFios2/libSceFios2.prx" sce_module/; cp "$T/src/modules/right/right.sprx" sce_sys/about/
cp "$HERE/icon0.png" sce_sys/icon0.png; [ "$1" = full ] && cp -r "$ROOT/out/cores" cores
S=sce_sys/param.sfo; $P sfo_new $S; s(){ $P sfo_setentry $S "$1" --type "$2" --maxsize "$3" --value "$4"; }
s APP_TYPE Integer 4 1; s APP_VER Utf8 8 01.02; s ATTRIBUTE Integer 4 0; s CATEGORY Utf8 4 gde; s FORMAT Utf8 4 obs; s CONTENT_ID Utf8 48 "$CID"
s DOWNLOAD_DATA_SIZE Integer 4 0; s SYSTEM_VER Integer 4 0; s TITLE Utf8 128 "$TITLE"; s TITLE_ID Utf8 12 $ID; s VERSION Utf8 8 01.02
"$T/bin/linux/create-gp4" -out pkg.gp4 --content-id="$CID" --files "$(find * -type f | sort | tr '\n' ' ' | sed 's/ $//')"
$P pkg_build pkg.gp4 .; $P pkg_validate "$CID.pkg" | tee v.txt | tail -15; ! grep -q '^\[FAIL\]\|^\[BAD\]' v.txt
mkdir -p "$ROOT/release"; mv "$CID.pkg" "$ROOT/release/"
