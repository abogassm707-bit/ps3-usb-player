# USB Media Player - PS3 (source project)
Build on a PC (Linux/WSL/macOS) with the PS3 toolchain:
1. Install ps3toolchain + PSL1GHT + ps3libraries (SDL2, SDL2_image, SDL2_ttf, freetype, libpng, libjpeg, zlib, ffmpeg):
   https://github.com/ps3dev/ps3toolchain  and  https://github.com/ps3dev/ps3libraries
2. export PS3DEV=/usr/local/ps3dev; export PSL1GHT=$PS3DEV; export PORTLIBS=$PS3DEV/portlibs/ppu
   export PATH=$PATH:$PS3DEV/bin:$PS3DEV/ppu/bin
3. cd usb_media_player && make      ->  build/usb_media_player.pkg   (or take build/pkg/USRDIR/EBOOT.BIN)
Controls: D-pad move, X open/pause, O back, Square sort, Triangle refresh, L1/R1 zoom (images) or jump letter (lists), Left/Right = -/+10s in video.

## ISO build
Put PS3_DISC.SFB in iso_extra/, then run: make iso  -> build/usb_media_player.iso
