
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <io/pad.h>

#define MAX_FILES 128
#define MAX_PATH 512
#define MAX_NAME 256
#define USB_COUNT 8

typedef struct {
    char name[MAX_NAME];
    int is_dir;
    unsigned long long size;
} FileEntry;

static const char *volumes[] = {
    "/dev_hdd0",
    "/dev_usb000",
    "/dev_usb001",
    "/dev_usb002",
    "/dev_usb003",
    "/dev_usb004",
    "/dev_usb005",
    "/dev_usb006",
    "/dev_usb007"
};

static const char *volume_names[] = {
    "Internal HDD",
    "USB 000",
    "USB 001",
    "USB 002",
    "USB 003",
    "USB 004",
    "USB 005",
    "USB 006",
    "USB 007"
};

static FileEntry files[MAX_FILES];
static int file_count = 0;
static int selected = 0;
static int current_volume = 0;
static char current_path[MAX_PATH];

/* Clear terminal output */
static void clear_screen(void)
{
    printf("\033[2J\033[H");
}

/* Check whether a directory is accessible */
static int directory_exists(const char *path)
{
    DIR *dir = opendir(path);

    if (dir == NULL)
        return 0;

    closedir(dir);
    return 1;
}

/* Scan current directory */
static void scan_directory(void)
{
    DIR *dir;
    struct dirent *entry;

    file_count = 0;
    selected = 0;

    dir = opendir(current_path);

    if (dir == NULL) {
        return;
    }

    while ((entry = readdir(dir)) != NULL) {
        struct stat st;
        char full_path[MAX_PATH];

        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0)
            continue;

        if (file_count >= MAX_FILES)
            break;

        if (snprintf(full_path, sizeof(full_path),
                     "%s/%s", current_path,
                     entry->d_name) >= (int)sizeof(full_path))
            continue;

        if (stat(full_path, &st) != 0)
            continue;

        strncpy(files[file_count].name,
                entry->d_name, MAX_NAME - 1);

        files[file_count].name[MAX_NAME - 1] = '\0';

        files[file_count].is_dir = S_ISDIR(st.st_mode);
        files[file_count].size =
            (unsigned long long)st.st_size;

        file_count++;
    }

    closedir(dir);
}

/* Show current directory */
static void draw_screen(void)
{
    int i;

    clear_screen();

    printf("====================================\n");
    printf("          USB FILE MANAGER          \n");
    printf("====================================\n\n");

    printf("Storage: %s\n", volume_names[current_volume]);
    printf("Path: %s\n\n", current_path);

    printf("------------------------------------\n");

    if (file_count == 0) {
        printf("No files found or directory empty.\n");
    }

    for (i = 0; i < file_count; i++) {
        printf("%c %s %s",
               (i == selected) ? '>' : ' ',
               files[i].is_dir ? "[DIR]" : "[FILE]",
               files[i].name);

        if (!files[i].is_dir) {
            printf("  (%llu bytes)", files[i].size);
        }

        printf("\n");
    }

    printf("------------------------------------\n\n");

    printf("D-PAD : Navigate\n");
    printf("X     : Open directory\n");
    printf("O     : Back\n");
    printf("L1/R1 : Change storage\n");
    printf("START : Exit\n");
    printf("\n");

    fflush(stdout);
}

/* Go to parent directory */
static void go_back(void)
{
    char *last_slash;

    if (strcmp(current_path, volumes[current_volume]) == 0)
        return;

    last_slash = strrchr(current_path, '/');

    if (last_slash == NULL)
        return;

    if (last_slash == current_path) {
        current_path[1] = '\0';
    } else {
        *last_slash = '\0';
    }

    scan_directory();
}

/* Open selected directory */
static void open_selected(void)
{
    char new_path[MAX_PATH];

    if (selected < 0 || selected >= file_count)
        return;

    if (!files[selected].is_dir) {
        return;
    }

    if (snprintf(new_path, sizeof(new_path),
                 "%s/%s", current_path,
                 files[selected].name) >= (int)sizeof(new_path))
        return;

    if (!directory_exists(new_path))
        return;

    strncpy(current_path, new_path, MAX_PATH - 1);
    current_path[MAX_PATH - 1] = '\0';

    scan_directory();
}

/* Switch storage device */
static void change_storage(int direction)
{
    int next = current_volume + direction;

    if (next < 0)
        next = USB_COUNT;

    if (next > USB_COUNT)
        next = 0;

    /* Search for an accessible storage device */
    for (int i = 0; i <= USB_COUNT; i++) {
        int candidate = (next + i * direction +
                         (direction < 0 ? USB_COUNT + 1 : 0))
                        % (USB_COUNT + 1);

        if (directory_exists(volumes[candidate])) {
            current_volume = candidate;

            strncpy(current_path, volumes[candidate],
                    MAX_PATH - 1);

            current_path[MAX_PATH - 1] = '\0';

            scan_directory();
            return;
        }
    }
}

/* Main application */
int main(int argc, char *argv[])
{
    padData pad;
    int running = 1;

    (void)argc;
    (void)argv;

    printf("Starting USB File Manager...\n");

    /* Initialize controller */
    if (ioPadInit(7) != 0) {
        printf("ERROR: Controller initialization failed.\n");
        return 1;
    }

    /* Select initial storage */
    current_volume = 0;

    strncpy(current_path, volumes[current_volume],
            MAX_PATH - 1);

    current_path[MAX_PATH - 1] = '\0';

    if (!directory_exists(current_path)) {
        int found = 0;

        for (int i = 1; i <= USB_COUNT; i++) {
            if (directory_exists(volumes[i])) {
                current_volume = i;
                strncpy(current_path, volumes[i],
                        MAX_PATH - 1);
                current_path[MAX_PATH - 1] = '\0';
                found = 1;
                break;
            }
        }

        if (!found) {
            printf("No accessible storage found.\n");
            ioPadEnd();
            return 1;
        }
    }

    scan_directory();
    draw_screen();

    while (running) {
        memset(&pad, 0, sizeof(pad));

        if (ioPadGetData(0, &pad) == 0 && pad.len > 0) {

            /* UP */
            if (pad.BTN_UP) {
                if (selected > 0)
                    selected--;
                draw_screen();
            }

            /* DOWN */
            if (pad.BTN_DOWN) {
                if (selected < file_count - 1)
                    selected++;
                draw_screen();
            }

            /* CROSS: Open */
            if (pad.BTN_CROSS) {
                open_selected();
                draw_screen();
            }

            /* CIRCLE: Back */
            if (pad.BTN_CIRCLE) {
                go_back();
                draw_screen();
            }

            /* L1: Previous storage */
            if (pad.BTN_L1) {
                change_storage(-1);
                draw_screen();
            }

            /* R1: Next storage */
            if (pad.BTN_R1) {
                change_storage(1);
                draw_screen();
            }

            /* START: Exit */
            if (pad.BTN_START) {
                running = 0;
            }
        }

        usleep(50000);
    }

    ioPadEnd();

    clear_screen();
    printf("USB File Manager closed.\n");

    return 0;
}
