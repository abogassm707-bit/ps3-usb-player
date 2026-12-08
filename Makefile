# USB Media Player - PS3  (PSL1GHT + ps3libraries: SDL2, SDL2_image, SDL2_ttf, ffmpeg)
ifeq ($(strip $(PSL1GHT)),)
$(error "Set PSL1GHT env var (see README.md)")
endif
include $(PSL1GHT)/ppu_rules

TARGET    := usb_media_player
TITLE     := USB Media Player
APPID     := USBMEDIA0
CONTENTID := UP0001-$(APPID)_00-0000000000000000
SRC       := $(wildcard *.c)
OBJ       := $(SRC:.c=.o)
PL        := $(PORTLIBS)

CFLAGS  := -O2 -Wall -mcpu=cell $(MACHDEP) -I$(PL)/include -I$(PL)/include/SDL2 \
           -I$(PL)/include/freetype2 -I$(PSL1GHT)/ppu/include -I$(PS3DEV)/ppu/include
LDFLAGS := $(MACHDEP) -L$(PL)/lib -L$(PSL1GHT)/ppu/lib -L$(PS3DEV)/ppu/lib
LIBS    := -lavformat -lavcodec -lswscale -lswresample -lavutil \
           -lSDL2_image -lSDL2_ttf -lSDL2 -lfreetype -lpng -ljpeg -lz -lm \
           -laudio -lio -lsysutil -lsysmodule -lrt -llv2 -lgcm_sys -lrsx -lsysfs -lnet -lnetctl

all: pkg
$(TARGET).elf: $(OBJ)
	$(CC) $(LDFLAGS) $(OBJ) $(LIBS) -o $@
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@
pkg: $(TARGET).elf
	rm -rf build && mkdir -p build/pkg/USRDIR
	sprxlinker $(TARGET).elf
	make_self_npdrm $(TARGET).elf build/pkg/USRDIR/EBOOT.BIN $(CONTENTID)
	cp ICON0.PNG build/pkg/ICON0.PNG 2>/dev/null || true
	sfo.py --title "$(TITLE)" --appid "$(APPID)" -f $(PSL1GHT)/host/bin/sfo.xml build/pkg/PARAM.SFO
	pkg.py --contentid $(CONTENTID) build/pkg build/$(TARGET).pkg
clean:
	rm -rf build *.o $(TARGET).elf

# ISO / game-folder build (needs makeps3iso in PATH). Put PS3_DISC.SFB (copied from any PS3 game) in iso_extra/
iso: $(TARGET).elf
\trm -rf build/iso && mkdir -p build/iso/PS3_GAME/USRDIR
\tsprxlinker $(TARGET).elf
\tmake_self $(TARGET).elf build/iso/PS3_GAME/USRDIR/EBOOT.BIN
\tcp ICON0.PNG build/iso/PS3_GAME/ICON0.PNG 2>/dev/null || true
\tsfo.py --title "$(TITLE)" --appid "$(APPID)" -f $(PSL1GHT)/host/bin/sfo.xml build/iso/PS3_GAME/PARAM.SFO
\tcp iso_extra/PS3_DISC.SFB build/iso/PS3_DISC.SFB
\tmakeps3iso build/iso build/$(TARGET).iso
