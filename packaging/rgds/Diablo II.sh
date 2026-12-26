#!/bin/bash
# Diablo II: Lord of Destruction, the Miyoo Mini port (github.com/Comaonetwo/diablo2-miyoo-mini,
# engine: github.com/psi29a/d2decomped) rebuilt for the Anbernic RG DS (ROCKNIX, 640x480).
# Game data (own copy) in diablo2/data. Options are switch files in diablo2/, see README.txt.

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"

get_controls

if [ -f /etc/profile ]; then
  . /etc/profile
  command -v set_kill >/dev/null 2>&1 && set_kill set "diablo2-rgds"
fi

GAMEDIR=/$directory/ports/diablo2
cd "$GAMEDIR" || exit 1
[ -f log.txt ] && mv -f log.txt log.previous.txt
exec > >(tee "$GAMEDIR/log.txt") 2>&1

for f in d2data.mpq d2exp.mpq d2char.mpq patch_D2.mpq; do
  if [ ! -s "data/$f" ]; then
    echo "Game data not found: data/$f"
    sleep 5
    exit 1
  fi
done

# Settings (d2d.cfg), saves and d2d.log stay inside the port folder.
export D2D_USER_DIR="$GAMEDIR/save"
mkdir -p "$D2D_USER_DIR"

# Russian text unless the file "english" is there.
[ -f english ] || export D2D_LANG=RUS

# The port's own mixer; without it the engine is silent.
export D2D_LOOPBACK=1
# Without this libmali's compressed buffers show up as a black window.
export MALI_WAYLAND_AFBC=0
export SDL_VIDEO_WAYLAND_WMCLASS=diablo2
# The engine's built-in SDL3 only pumps events; the picture and sound go through the firmware's SDL2
# (which reads the older names, SDL_VIDEODRIVER and SDL_AUDIODRIVER).
export SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy

ARGS=(--miyoo --data "$GAMEDIR/data")
[ -f no_video ] && ARGS+=(--no-video)
# Extra engine switches for testing (diablo2-rgds --help).
[ -n "$D2D_ARGS" ] && ARGS+=($D2D_ARGS)
[ -f args.txt ] && ARGS+=($(cat args.txt))

# The bottom screen (DSI-1) shows the map and the HUD, unless the file "one_screen" is there:
# then everything is on the top one and the bottom one is dark.
sway() { swaymsg "$@" >/dev/null 2>&1; }
outputs=$(swaymsg -t get_outputs 2>/dev/null)
bottom=
echo "$outputs" | grep -q '"name": "DSI-2"' && echo "$outputs" | grep -q '"name": "DSI-1"' && bottom=1

# The firmware lights DSI-1 up for its touch keyboard when a port starts, and it stays on after the game.
bottom_off() { [ -n "$bottom" ] && sway 'output DSI-1 power off'; }

if [ -n "$bottom" ] && [ ! -f one_screen ]; then
  export D2D_BOTTOM_SCREEN=1
  sway 'output DSI-1 power on'
  # The game reads the bottom touch panel itself; through sway a tap would move the focus.
  sway 'input type:touch events disabled'
  trap "swaymsg 'input type:touch events enabled' >/dev/null 2>&1" EXIT
  sway 'for_window [title="^Diablo II Bottom$"] move window to output DSI-1, fullscreen enable'
  # The new window takes the focus: give it back to the game, so that both stay where they are.
  (
    for _ in $(seq 60); do
      sleep 0.5
      if swaymsg -t get_tree | grep -q '"name": "Diablo II Bottom"'; then
        sleep 0.5
        sway '[title="^Diablo II Bottom$"] move window to output DSI-1, fullscreen enable'
        sway '[title="^Diablo II$"] move window to output DSI-2, fullscreen enable, focus'
        sway 'output DSI-1 power on'
        break
      fi
    done
  ) &
else
  (sleep 3; bottom_off) &
fi

chmod +x ./diablo2-rgds
# The pad is read by the game itself, so there is no gptokeyb here.
./diablo2-rgds "${ARGS[@]}"
echo "exit code: $?"
bottom_off

pm_finish 2>/dev/null
