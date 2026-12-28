# Shared paths. ROOT holds everything that is built.
export HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
export RA=${RA:-$(dirname "$HERE")}
export ROOT=${ROOT:-$RA/../ps4-work}; mkdir -p "$ROOT"; ROOT=$(cd "$ROOT" && pwd)
export OO_PS4_TOOLCHAIN=$ROOT/toolchain
export J=$(nproc)
# A stalled transfer once hung a whole CI job: give up on it and try again.
export GIT_HTTP_LOW_SPEED_LIMIT=1000 GIT_HTTP_LOW_SPEED_TIME=120
git(){ local i; case " $* " in *" fetch "*|*" checkout "*|*" submodule "*)
    for i in 1 2 3; do timeout 1200 git "$@" && return 0; echo "git $*: attempt $i failed" >&2; sleep $((i*5)); done; return 1;;
  *) command git "$@";; esac; }
# fetch <owner/repo> <commit> <dir>
fetch(){ mkdir -p "$3"; git -C "$3" init -q; git -C "$3" fetch -q --depth 1 "https://github.com/$1" "$2"
  git -C "$3" checkout -q FETCH_HEAD; git -C "$3" submodule update -q --init --recursive --depth 1 || git -C "$3" submodule update -q --init --depth 1 || true; }
make_ra(){ make -C "$RA" -f Makefile.ps4 -j"$J" CXX="clang++ -U__FreeBSD__ -D__linux__=1 -D_GNU_SOURCE -D__CLANG_MAX_ALIGN_T_DEFINED" "$@"; }
