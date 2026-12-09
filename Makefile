# USB File Manager - PS3 (PSL1GHT)
# Needs env: PS3DEV and PSL1GHT set (standard PSL1GHT/ps3toolchain setup)
ifeq ($(strip $(PSL1GHT)),)
$(error Set PSL1GHT in your environment)
endif
include $(PSL1GHT)/ppu_rules

TARGET    := usbfm
TITLE     := USB File Manager
APPID     := USBFM0001
CONTENTID := UP0001-$(APPID)_00-0000000000000000
OBJS      := source/main.o

CFLAGS  := -O2 -Wall -mcpu=cell $(MACHDEP) -I$(PSL1GHT)/ppu/include -I$(PORTLIBS)/include
LDFLAGS := $(MACHDEP) -L$(PSL1GHT)/ppu/lib -L$(PORTLIBS)/lib
LIBS    := -lrsx -lgcm_sys -lio -lsysutil -lsysmodule -lrt -llv2 -lm

all: $(TARGET).pkg

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS)
	$(CC) $(OBJS) $(LDFLAGS) $(LIBS) -o $@
	sprxlinker $@

$(TARGET).pkg: $(TARGET).elf
	mkdir -p pkg/USRDIR
	make_self_npdrm $(TARGET).elf pkg/USRDIR/EBOOT.BIN $(CONTENTID)
	sfo.py --title "$(TITLE)" --appid "$(APPID)" -f $(SFOXML) pkg/PARAM.SFO
	pkg.py --contentid $(CONTENTID) pkg/ $@

clean:
	rm -rf source/*.o $(TARGET).elf $(TARGET).self $(TARGET).pkg pkg
