#!/bin/bash
# Tries the app in the emulator, first the x86 libraries, then the ARM ones (Android translates them): starts it, picks our own test disc
# through Android's file picker, lets it run, leaves and comes back. Fails if the app is not running at the end.
mkdir -p shots; P=com.znidz.x3wrapper; BAD=0; ADB=$(command -v adb); adb() { timeout -k 5 ${T:-90} "$ADB" "$@"; }                              # nothing may take for ever
 pip3 install -q --break-system-packages pillow 2>/dev/null
snap() { adb exec-out screencap -p > "shots/$A-$1.png"; }
tap_text() { for t in 1 2 3; do adb shell uiautomator dump /sdcard/u.xml > /dev/null 2>&1; adb shell cat /sdcard/u.xml > /tmp/u.xml; B=$(python3 - "$1" <<'PY'
import re,sys
for n in re.findall(r'<node [^>]*>',open('/tmp/u.xml',errors='ignore').read()):
    if re.search(r'(text|content-desc)="[^"]*'+sys.argv[1],n):
        x=[int(v) for v in re.search(r'bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"',n).groups()]; print((x[0]+x[2])//2,(x[1]+x[3])//2); break
PY
); [ -n "$B" ] && { adb shell input tap $B; echo "tapped $1 at $B"; return 0; }; sleep 2; done; echo "no $1 on the screen"; return 1; }
python3 tools/testdisc.py /tmp/testdisc; (cd /tmp && zip -q testdisc.zip testdisc.bin testdisc.cue); adb push /tmp/testdisc.zip /sdcard/Download/ > /dev/null; adb shell content call --method scan_volume --uri content://media --arg external_primary > /dev/null 2>&1
adb shell settings put secure immersive_mode_confirmations confirmed; adb shell settings put global hide_error_dialogs 1   # no "Pixel Launcher is not responding" in front of the app
unbox() { for t in 1 2 3; do adb shell dumpsys window | grep -q "Application Not Responding" || return 0; echo "$A: another app hangs, closing its box"; tap_text "Close app"; sleep 4; done; }        # on a slow machine the launcher often does
A=start; adb shell input keyevent HOME; sleep 15; unbox
for A in x86_64 arm64-v8a; do
  adb uninstall $P > /dev/null 2>&1; adb install --abi $A build/Tx3.apk || { echo "$A does not install"; BAD=1; continue; }
  T=20 adb logcat -c || echo "$A: clearing the log got stuck"
  for t in 1 2 3; do T=40 adb shell am start -W -n $P/.X3Activity > /tmp/start.txt 2>&1; R=$?; grep -E "Status|TotalTime" /tmp/start.txt && break                      # now and then the emulator hangs here
    echo "$A: the start got stuck ($R), try $t"; T=20 adb shell "pidof $P; dumpsys activity activities | grep -E 'mResumed|topResumed|mCurrentFocus' | head -5" | cut -c1-200; T=20 adb logcat -d -t 400 | grep -E "x3wrapper|SDL|X3|ANR|Watchdog|FATAL" | tail -25 | cut -c1-200
    T=20 adb shell am force-stop $P; T=60 adb reconnect > /dev/null 2>&1; sleep 5; done
  sleep 9; unbox; snap 1; SZ=$(adb shell wm size | grep -oE '[0-9]+x[0-9]+' | tail -1); W=${SZ%x*}; H=${SZ#*x}
  adb shell input tap $((W/2)) $((H*60/100)); sleep 5; tap_text testdisc.zip || { tap_text "Show roots"; sleep 2; tap_text Downloads; sleep 2; tap_text testdisc.zip; }; snap 2; sleep 9; snap 3
  if ! adb shell run-as $P ls files/game 2>/dev/null | grep -q testdisc; then echo "$A: the picker did not play along; putting the test disc in by hand"; adb shell am force-stop $P; for f in bin cue; do adb push /tmp/testdisc.$f /data/local/tmp/ > /dev/null; adb shell "chmod 644 /data/local/tmp/testdisc.$f; run-as $P mkdir -p files/game; run-as $P cp /data/local/tmp/testdisc.$f files/game/"; done; adb shell am start -W -n $P/.X3Activity > /dev/null; sleep 9; fi
  unbox; snap 3a; adb shell input tap $((W/4)) $((H/2+W*27/400)); sleep 2; adb shell input tap $((W/2)) $((H/2+W*93/400)); sleep 2; adb shell run-as $P cat files/save/board.txt | grep "name=.." || { echo "$A: NO NICKNAME"; BAD=1; }          # who is playing? RANDOM, PLAY
  sleep 14; snap 3b                                                                                                                         # past the 15 seconds in which it looks for the game's menu
  unbox; adb shell am start -W -a android.settings.SETTINGS > /dev/null; sleep 4; adb shell am start -W -n $P/.X3Activity > /dev/null; sleep 4; snap 4                             # it must have saved, and show the menu
  adb shell input tap $((W/3)) $((W*139/400)); sleep 2; snap 4a; adb shell input tap $((W/3)) $((W*172/400)); sleep 6; snap 4b; adb logcat -d -s X3 | grep "newest version: " || echo "$A: GitHub was not asked for the newest version"; adb logcat -d -s X3 | grep "leaderboard: 200" || { echo "$A: NO ANSWER FROM THE LEADERBOARD"; BAD=1; }          # it only looks: nothing is sent, as no game is played
  adb shell input tap $((W/2)) $((H*60/100)); sleep 2; adb shell input tap $((W/3)) $((W*218/400)); sleep 2; adb shell input tap $((W*3/4)) $((H/2+W*27/400)); sleep 3; snap 4c; tap_text "[Cc][Aa][Nn][Cc][Ee][Ll]" || { echo "$A: NO BOX FOR THE NICKNAME"; BAD=1; }; sleep 2; adb shell input tap $((W/2)) $((H/2+W*93/400)); sleep 2
  adb shell input tap $((W/4)) $((W*67/400)); sleep 2; snap 4d; adb shell input tap $((W/3)) $((W*355/400)); sleep 2; snap 4e               # back to the five parts, then CONTROLS
  adb shell input tap $((W*90/100)) $((W*310/400)); sleep 6; snap 5                                                                          # "Phone held": SIDEWAYS
  adb shell input tap $((H*96/100)) $((W*7/100)); sleep 5; snap 6                                                                           # close the menu
  echo "vibrations asked for:"; (adb shell dumpsys vibrator_manager; adb logcat -d -s X3) | grep -E "$P|vibration: motor" | tail -6 | cut -c1-260
  adb shell run-as $P ls -la files files/game files/save; adb shell pidof $P > /dev/null && echo "$A: still running" || { echo "$A: NOT RUNNING"; BAD=1; }
  adb logcat -d > shots/log-$A.txt; grep -E " F |FATAL|UnsatisfiedLink|AndroidRuntime: |SDL/APP|backtrace|#0[0-9] pc" shots/log-$A.txt | cut -c20-220 | tail -50
done
python3 - <<'PY'                                                                    # the pictures, small, into the log
import glob,base64,io
from PIL import Image
f=sorted(glob.glob('shots/*.png')); o=Image.new('RGB',(len(f)*204,444))
for i,k in enumerate(f):
    try: o.paste(Image.open(k).convert('RGB').resize((200,444) if Image.open(k).height>Image.open(k).width else (200,90)),(i*204,0))
    except Exception as e: print(k,e)
b=io.BytesIO(); o.save(b,'JPEG',quality=55); s=base64.b64encode(b.getvalue()).decode()
for i in range(0,len(s),4000): print('PIC',s[i:i+4000])
PY
exit $BAD
