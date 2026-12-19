#!/usr/bin/env bash
# Builds the game for development on Linux and starts it.
#   ./run.sh [--build-only] [--server | --test] [-- ARGS...]
#     (no option)   build and start the game
#     --server      build and start the team server in the foreground (UDP port 1234)
#     --test        build and run the engine tests (team-test)
#     --build-only  build blobby, blobby-server and team-test, start nothing
#     --profile NAME  own settings and replays in build/dev/profiles/NAME instead of
#                   ~/.local/share/blobby, so two people testing do not change each other's options
#     --hidden      run the game on its own virtual display (Xvfb, 800x600) without sound: no window
#                   on the desktop. The display is written to the run folder's "display" file:
#                   DISPLAY=$(cat build/dev/run-NAME/display) import -window root shot.png / xdotool key Down
#   BUILD_TYPE=Debug ./run.sh     a debug build (default: RelWithDebInfo)
#   JOBS=8 ./run.sh             compile jobs at once (default: half the cores; the build runs at
#                               low priority so the desktop stays usable)
# Needs g++, cmake, ninja, curl and the SDL2 runtime library. The other libraries are downloaded
# as source by platforms/fetch-deps.sh and built into build/dev. The Boost headers come from the
# system; on Fedora without boost-devel they are unpacked from its package without root.
# Release packages are made by platforms/linux/build-linux.sh instead.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")" && pwd)
B=$ROOT/build/dev
DEPS=$ROOT/platforms/deps
WHAT=game; BUILD_ONLY=0; PROFILE=; HIDDEN=0
while [ $# -gt 0 ]; do
  case $1 in
    --server) WHAT=server ;;
    --test) WHAT=test ;;
    --build-only) BUILD_ONLY=1 ;;
    --profile) PROFILE=${2:?--profile needs a name}; shift ;;
    --hidden) HIDDEN=1 ;;
    --) shift; break ;;
    -h|--help) sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option: $1 (see --help)"; exit 2 ;;
  esac
  shift
done

for t in g++ cmake ninja curl; do
  command -v "$t" >/dev/null || { echo "missing: $t"; exit 1; }
done

# Boost headers
if [ -z "${BOOST_INCLUDE:-}" ] && [ ! -d /usr/include/boost ]; then
  BOOST_INCLUDE=$DEPS/boost-rpm/usr/include
  if [ ! -d "$BOOST_INCLUDE/boost" ]; then
    command -v dnf >/dev/null && command -v rpm2cpio >/dev/null && command -v cpio >/dev/null || {
      echo "Boost headers not found: install them (boost-devel or libboost-dev) or set BOOST_INCLUDE"; exit 1; }
    echo "Boost headers: unpacking the boost-devel package into $DEPS/boost-rpm"
    mkdir -p "$DEPS/dl/boost-rpm" "$DEPS/boost-rpm"
    dnf -q download --arch "$(uname -m)" --destdir "$DEPS/dl/boost-rpm" boost-devel
    (cd "$DEPS/boost-rpm" && rpm2cpio "$DEPS"/dl/boost-rpm/boost-devel-*.rpm | cpio -idm --quiet './usr/include/boost/*')
  fi
  export BOOST_INCLUDE
fi
[ -d "$DEPS/tinyxml2-9.0.0" ] && [ -e "$DEPS/boost_inc/boost/version.hpp" ] || "$ROOT/platforms/fetch-deps.sh"

[ -f "$B/build.ninja" ] || cmake -S "$ROOT/platforms/dev" -B "$B" -G Ninja \
  -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-RelWithDebInfo}" -DCMAKE_POLICY_VERSION_MINIMUM=3.5
# not every core at once: a full rebuild with debug info needs up to 1 GB per compile job
JOBS="${JOBS:-$(( ( $(nproc) + 1 ) / 2 ))}"
nice -n 15 cmake --build "$B" --parallel "$JOBS" --target blobby blobby-server team-test

# the game reads ./data: the repository's data with the keyboard controls, as the nightly channel
R=$B/run${PROFILE:+-$PROFILE}   # each profile its own copy, so a launch never replaces the data of a running game
rm -rf "$R/data"; mkdir -p "$R"; cp -r "$ROOT/data" "$R/data"; rm -f "$R/data/CMakeLists.txt"
cp "$ROOT/platforms/desktop/inputconfig.xml" "$R/data/inputconfig.xml"
echo nightly > "$R/data/channel.txt"

[ "$BUILD_ONLY" = 1 ] && { echo "built $B/blobby/{blobby,blobby-server,team-test}"; exit 0; }
cd "$R"
if [ -n "$PROFILE" ]; then
  # PhysFS keeps the settings in $XDG_DATA_HOME/blobby
  export XDG_DATA_HOME=$B/profiles/$PROFILE
  mkdir -p "$XDG_DATA_HOME"
  echo "profile $PROFILE: settings in $XDG_DATA_HOME/blobby"
fi
if [ "$WHAT" = game ] && [ "$HIDDEN" = 1 ]; then
  command -v Xvfb >/dev/null || { echo "missing: Xvfb (xorg-x11-server-Xvfb or xvfb)"; exit 1; }
  N=90
  while [ -e "/tmp/.X11-unix/X$N" ] || [ -e "/tmp/.X$N-lock" ]; do N=$((N + 1)); done
  Xvfb ":$N" -screen 0 800x600x24 -nolisten tcp >/dev/null 2>&1 &
  XPID=$!
  trap 'kill $XPID 2>/dev/null; rm -f "$R/display"' EXIT
  for _ in $(seq 50); do [ -e "/tmp/.X11-unix/X$N" ] && break; sleep 0.1; done
  echo ":$N" > "$R/display"
  echo "hidden: display :$N (also in $R/display)"
  DISPLAY=":$N" SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER="${HIDDEN_AUDIO:-dummy}" WAYLAND_DISPLAY= "$B/blobby/blobby" "$@"
  exit $?
fi
case $WHAT in
  game) exec "$B/blobby/blobby" "$@" ;;
  server) exec "$B/blobby/blobby-server" -n "$@" ;;
  test) exec "$B/blobby/team-test" "$@" ;;
esac
