#!/bin/bash
# X3 Wrapper launcher (PortMaster layout): Knulli, ArkOS, ROCKNIX, muOS...
XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
if [ -d "/opt/system/Tools/PortMaster/" ]; then controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then controlfolder="$XDG_DATA_HOME/PortMaster"
elif [ -d "/userdata/system/.local/share/PortMaster/" ]; then controlfolder="/userdata/system/.local/share/PortMaster"
else controlfolder="/roms/ports/PortMaster"; fi

if [ -f "$controlfolder/control.txt" ]; then
  source "$controlfolder/control.txt"
  [ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
  get_controls
  [ -n "$sdl_controllerconfig" ] && export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
fi

GAMEDIR="$(cd "$(dirname "$0")" && pwd)/x3wrapper"
cd "$GAMEDIR" || exit 1
chmod +x ./x3wrapper 2>/dev/null
command -v pm_platform_helper >/dev/null 2>&1 && pm_platform_helper "$GAMEDIR/x3wrapper"
./x3wrapper > "$GAMEDIR/log.txt" 2>&1
command -v pm_finish >/dev/null 2>&1 && pm_finish
