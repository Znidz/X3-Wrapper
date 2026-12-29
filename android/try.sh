#!/bin/bash
# Starts the app in the emulator, taps about, takes pictures and looks for a crash. There is no disc there, so it only gets as far as asking for one.
set -x; mkdir -p shots; P=com.znidz.x3wrapper; adb install -r build/X3-Wrapper.apk || exit 1; adb logcat -c
adb shell am start -W -n $P/.X3Activity; sleep 12; adb exec-out screencap -p > shots/1-start.png; adb shell pidof $P > shots/pid.txt || BAD=1
adb shell wm size; SZ=$(adb shell wm size | grep -oE '[0-9]+x[0-9]+' | tail -1); W=${SZ%x*}; H=${SZ#*x}
adb shell input tap $((W/2)) $((H*60/100)); sleep 5; adb exec-out screencap -p > shots/2-picker.png; adb shell input keyevent BACK; sleep 4; adb exec-out screencap -p > shots/3-back.png
printf 'this is not a disc' > /tmp/x.bin; adb shell run-as $P true; adb shell input keyevent HOME; sleep 3; adb shell am start -W -n $P/.X3Activity; sleep 5; adb exec-out screencap -p > shots/4-again.png
adb shell pidof $P || BAD=1; adb logcat -d > shots/log.txt; grep -E "FATAL|SIGSEGV|SIGABRT|UnsatisfiedLink|AndroidRuntime: |SDL/APP" shots/log.txt | tail -60; [ -z "$BAD" ]
