#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/process.h>
#include <io/pad.h>

SYS_PROCESS_PARAM(1001, 0x100000);

typedef enum {
    SEC_USB = 0,
    SEC_HDD,
    SEC_PHOTOS,
    SEC_VIDEOS,
    SEC_MUSIC,
    SEC_RECENT,
    SEC_SETTINGS,
    SEC_COUNT
} Section;

static const char* get_section_name(Section s, bool ar) {
    if (ar) {
        switch (s) {
            case SEC_USB:      return "وحدات USB المتصلة";
            case SEC_HDD:      return "القرص الداخلي HDD";
            case SEC_PHOTOS:   return "الصور";
            case SEC_VIDEOS:   return "الفيديوهات";
            case SEC_MUSIC:    return "الموسيقى";
            case SEC_RECENT:   return "الملفات الأخيرة";
            case SEC_SETTINGS: return "الإعدادات";
            default:           return "USB File Manager";
        }
    }
    switch (s) {
        case SEC_USB:      return "USB Storage";
        case SEC_HDD:      return "Internal HDD";
        case SEC_PHOTOS:   return "Photos";
        case SEC_VIDEOS:   return "Videos";
        case SEC_MUSIC:    return "Music";
        case SEC_RECENT:   return "Recent Files";
        case SEC_SETTINGS: return "Settings";
        default:           return "USB File Manager";
    }
}

static bool dir_exists(const char *path) {
    struct stat st;
    return (stat(path, &st) == 0);
}

static void scan_storage(void) {
    printf("\n--- Storage Scan ---\n");
    if (dir_exists("/dev_hdd0")) {
        printf("[FOUND] Internal HDD: /dev_hdd0\n");
    }
    for (int i = 0; i < 8; i++) {
        char p[32];
        snprintf(p, sizeof(p), "/dev_usb%03d", i);
        if (dir_exists(p)) {
            printf("[FOUND] USB %d: %s\n", i, p);
        }
    }
}

int main(int argc, const char *argv[]) {
    (void)argc;
    (void)argv;

    ioPadInit(7);
    padInfo padinfo;
    padData paddata;
    uint32_t prev_btn = 0;

    bool arabic_lang = true;
    Section current = SEC_USB;
    int cursor = 0;

    printf("=====================================\n");
    printf("      USB FILE MANAGER - PS3 HEN     \n");
    printf("=====================================\n");
    scan_storage();
    printf("Active Section: %s\n", get_section_name(current, arabic_lang));

    while (1) {
        ioPadGetInfo(&padinfo);
        for (int i = 0; i < MAX_PADS; i++) {
            if (padinfo.status[i]) {
                ioPadGetData(i, &paddata);
                if (paddata.BTN_RIGHT > 0) {
                    uint32_t cur = ((uint32_t)paddata.button[2] << 8) | (uint32_t)paddata.button[3];
                    uint32_t pressed = cur & ~prev_btn;
                    prev_btn = cur;

                    if (pressed & PAD_L1) {
                        current = (Section)((current + SEC_COUNT - 1) % SEC_COUNT);
                        cursor = 0;
                        printf("[L1] Section -> %s\n", get_section_name(current, arabic_lang));
                    } else if (pressed & PAD_R1) {
                        current = (Section)((current + 1) % SEC_COUNT);
                        cursor = 0;
                        printf("[R1] Section -> %s\n", get_section_name(current, arabic_lang));
                    } else if (pressed & PAD_START) {
                        current = SEC_USB;
                        cursor = 0;
                        scan_storage();
                    } else if (pressed & PAD_DOWN) {
                        cursor++;
                        printf("[DOWN] Item %d\n", cursor);
                    } else if (pressed & PAD_UP) {
                        if (cursor > 0) cursor--;
                        printf("[UP] Item %d\n", cursor);
                    } else if (pressed & PAD_CROSS) {
                        if (current == SEC_SETTINGS) {
                            arabic_lang = !arabic_lang;
                            printf("[X] Language -> %s\n", arabic_lang ? "Arabic" : "English");
                        } else {
                            printf("[X] Open section: %s (item %d)\n", get_section_name(current, arabic_lang), cursor);
                        }
                    } else if (pressed & PAD_CIRCLE) {
                        printf("[O] Back\n");
                    } else if (pressed & PAD_SQUARE) {
                        printf("[SQUARE] Select item %d\n", cursor);
                    } else if (pressed & PAD_TRIANGLE) {
                        printf("[TRIANGLE] Options for item %d\n", cursor);
                    }
                }
            }
        }
        usleep(16000);
    }

    ioPadEnd();
    return 0;
}
 
