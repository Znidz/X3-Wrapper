# Three libraries: SDL2 (window, touch, sound), retro (the emulator) and main (X3 Wrapper itself). android/build.sh sets X3_ROOT and X3_DEPS.
include $(X3_DEPS)/SDL2/Android.mk
include $(X3_DEPS)/pcsx_rearmed/jni/Android.mk

LOCAL_PATH := $(X3_ROOT)
include $(CLEAR_VARS)
LOCAL_MODULE := main
SEVENZIP := $(X3_DEPS)/7zip/C
LOCAL_SRC_FILES := $(addprefix $(X3_ROOT)/src/, main.c unpack7z.c music.c oldskool.c groove/engine.c groove/evolve.c groove/glitch.c groove/song.c groove/x0x/rx_acid.c groove/x0x/rx_math.c) \
  $(addprefix $(SEVENZIP)/, 7zAlloc.c 7zArcIn.c 7zBuf.c 7zCrc.c 7zCrcOpt.c 7zDec.c 7zFile.c 7zStream.c Bcj2.c Bra.c Bra86.c BraIA64.c CpuArch.c Delta.c LzmaDec.c Lzma2Dec.c Ppmd7.c Ppmd7Dec.c)
LOCAL_C_INCLUDES := $(X3_DEPS)/inc $(X3_DEPS)/inc/SDL2 $(SEVENZIP)
LOCAL_CFLAGS := -O3 -ffast-math -w -D_GNU_SOURCE
LOCAL_SHARED_LIBRARIES := SDL2
LOCAL_LDLIBS := -llog -lm -ldl -landroid
LOCAL_LDFLAGS := -Wl,-z,max-page-size=16384
include $(BUILD_SHARED_LIBRARY)
