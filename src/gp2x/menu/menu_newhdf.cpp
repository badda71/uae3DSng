/*
 * uae3DSng - "Create new HD file..." (reached from Memory and Disk Options).
 *
 * Makes a new, empty, already formatted hard drive file (an OFS volume, the same kind of image the WHDLoad installer writes) in
 * sdmc:/3ds/uae3DSng/hdf and puts it into an HD file slot. Nothing has to be formatted on the Amiga: after the next reset the
 * volume is there ("<name>:" on the Workbench, needs Kickstart 2.0 or newer to mount, like the WHDLoad games).
 *
 *   - Size            10 .. 1000 MB (stays below 1 GiB: the emulator describes bigger hard files with a different geometry
 *                     than the one the volume is written for)
 *   - Volume name     the name on the Amiga (system keyboard), the file is named after it (a number is added when the file exists:
 *                     an existing drive is never overwritten)
 *   - progress with B = cancel; a cancelled or failed drive is deleted again
 *
 * Every line of text is two text lines apart from the next one, like in all menus. The work itself is in src/3ds/ofs_image.cpp
 * (ofs_create_empty, tested on a PC); this file is only the user interface.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "menu.h"
#include "menu_config.h"

#include <SDL.h>
#include "options.h"
#include "gui.h"
#include "cfgfile.h"
#include "ofs_image.h"
#include "sdspace3ds.h"
#include "textinput3ds.h"
#include "log3ds.h"

#ifdef __3DS__
#define SDL_PollEvent N3DS_PollEvent
#endif

extern SDL_Surface *text_screen;               /* MENU_X0 */

#define HDF_DIR "sdmc:/3ds/uae3DSng/hdf"
#define VOLNAME_MAX 30

static const int size_mb[] = { 10, 20, 50, 100, 200, 500, 1000 };
#define NSIZES ((int)(sizeof(size_mb) / sizeof(size_mb[0])))

static int size_idx = 3;                    /* what was chosen last time stays */
static char vol_name[VOLNAME_MAX + 1] = "Work";

/* An Amiga volume name: printable ASCII, no ':' and '/', no blanks around it */
static void clean_volume_name(char *s)
{
    char t[VOLNAME_MAX + 1];
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && n < VOLNAME_MAX; p++)
        t[n++] = (*p < 32 || *p > 126 || *p == ':' || *p == '/') ? '_' : (char)*p;
    t[n] = '\0';
    int a = 0;
    while (t[a] == ' ')
        a++;
    while (n > a && t[n - 1] == ' ')
        t[--n] = '\0';
    if (n == a)
        snprintf(s, VOLNAME_MAX + 1, "Work");
    else
        snprintf(s, VOLNAME_MAX + 1, "%s", t + a);
}

/* A file name for the SD card (FAT) from the volume name; the first one that does not exist yet: Work.hdf, Work_2.hdf, ... */
static int make_file_path(const char *vol, char *path, size_t size)
{
    char stem[VOLNAME_MAX + 1];
    snprintf(stem, sizeof(stem), "%s", vol);
    for (char *p = stem; *p; p++)
        if (strchr("\\/:*?\"<>|", *p))
            *p = '_';
    for (int n = (int)strlen(stem); n > 0 && (stem[n - 1] == '.' || stem[n - 1] == ' '); n--)
        stem[n - 1] = '\0';
    if (!stem[0])
        snprintf(stem, sizeof(stem), "Work");
    for (int i = 1; i < 100; i++) {
        if (i == 1)
            snprintf(path, size, HDF_DIR "/%s.hdf", stem);
        else
            snprintf(path, size, HDF_DIR "/%s_%d.hdf", stem, i);
        if (access(path, F_OK) != 0)
            return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* the question: size and name                                                                                      */
/* ---------------------------------------------------------------------------------------------------------------- */

enum { ITEM_SIZE = 0, ITEM_NAME, ITEM_CREATE, ITEM_COUNT };

static void draw_dialog(int item, int slot, int replaces, int blink)
{
    char line[80];
    text_draw_background();
    text_draw_window(2, 2, 40, 16, "Create new HD file");

    write_text(3, 4, "Size");
    snprintf(line, sizeof(line), "%d MB", size_mb[size_idx]);
    if (item == ITEM_SIZE && blink)
        write_text_inv(17, 4, line);
    else
        write_text(17, 4, line);

    write_text(3, 6, "Volume name");
    if (item == ITEM_NAME && blink)
        write_text_inv(17, 6, vol_name);
    else
        write_text(17, 6, vol_name);

    if (item == ITEM_CREATE && blink)
        write_text_inv(3, 8, "Create");
    else
        write_text(3, 8, "Create");

    snprintf(line, sizeof(line), "%s HD File%d", replaces ? "Replaces" : "Goes into", slot + 1);
    write_text(3, 10, line);
    write_text(3, 12, "The file is in 3ds/uae3DSng/hdf");
    write_text(3, 14, "Left/Right = size     B = back");
    text_flip();
}

/* 1: create it, 0: back */
static int ask_dialog(int slot, int replaces)
{
    int item = ITEM_CREATE, tick = 0, result = -1;
    SDL_Event ev;
    while (SDL_PollEvent(&ev))
        SDL_Delay(5);
    while (result < 0) {
        draw_dialog(item, slot, replaces, (tick++ % 6) / 3 == 0);
        SDL_Delay(30);
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                result = 0;
            } else if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.sym) {
                case SDLK_UP:
                    item = (item + ITEM_COUNT - 1) % ITEM_COUNT;
                    break;
                case SDLK_DOWN:
                    item = (item + 1) % ITEM_COUNT;
                    break;
                case SDLK_LEFT:
                    if (item == ITEM_SIZE)
                        size_idx = (size_idx + NSIZES - 1) % NSIZES;
                    break;
                case SDLK_RIGHT:
                    if (item == ITEM_SIZE)
                        size_idx = (size_idx + 1) % NSIZES;
                    break;
                case SDLK_PAGEDOWN:                                 /* A */
                    if (item == ITEM_SIZE) {
                        size_idx = (size_idx + 1) % NSIZES;
                    } else if (item == ITEM_NAME) {
                        char buf[VOLNAME_MAX + 1];
                        if (textinput3ds("Volume name", vol_name, buf, sizeof(buf))) {
                            clean_volume_name(buf);
                            snprintf(vol_name, sizeof(vol_name), "%s", buf);
                        }
                        while (SDL_PollEvent(&ev))
                            SDL_Delay(5);
                    } else {
                        result = 1;
                    }
                    break;
                case SDLK_END:                                      /* B */
                case SDLK_LCTRL:
                    result = 0;
                    break;
                default:
                    break;
                }
            }
        }
    }
    while (SDL_PollEvent(&ev))
        SDL_Delay(5);
    return result;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* writing                                                                                                          */
/* ---------------------------------------------------------------------------------------------------------------- */

typedef struct {
    Uint32 last_draw, last_poll;
    char file[64];
} CreateUi;

static void draw_progress(const CreateUi *ui, uint32_t done, uint32_t total)
{
    char line[80];
    text_draw_background();
    text_draw_window(2, 2, 40, 12, "Creating hard drive");
    write_text(3, 4, ui->file);
    snprintf(line, sizeof(line), "%u / %u MB", (unsigned)(done >> 11), (unsigned)(total >> 11));   /* 2048 blocks of 512 bytes */
    write_text(3, 6, line);
    int max = (int)(total >> 1);                                /* KB */
    if (max < 1)
        max = 1;
    text_draw_barra(MENU_X0 + 3 * MENU_CW, 8 * MENU_RH, 34 * MENU_CW, 8, (int)(done >> 1), max);
    write_text(3, 10, "B = cancel");
    text_flip();
}

static int create_progress(void *user, uint32_t done, uint32_t total)
{
    CreateUi *ui = (CreateUi *)user;
    int cancel = 0;
    Uint32 now = SDL_GetTicks();
    if (now - ui->last_poll >= 50) {
        ui->last_poll = now;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT)
                cancel = 1;
            else if (ev.type == SDL_KEYDOWN && (ev.key.keysym.sym == SDLK_END || ev.key.keysym.sym == SDLK_LCTRL))
                cancel = 1;
        }
    }
    if (now - ui->last_draw >= 150 || done == total) {
        ui->last_draw = now;
        draw_progress(ui, done, total);
    }
    return cancel;
}

int run_createHdf(int slot)
{
    if (slot < 0 || slot > 3)
        return 0;
    char *const hard_files[4] = { uae4all_hard_file0, uae4all_hard_file1, uae4all_hard_file2, uae4all_hard_file3 };
    int replaces = hard_files[slot][0] != '\0';

    if (!ask_dialog(slot, replaces))
        return 0;

    char msg[300];
    uint64_t bytes = (uint64_t)size_mb[size_idx] << 20;
    long long freeb = sdspace3ds_free();
    if (freeb >= 0 && (uint64_t)freeb < bytes + (1u << 20)) {
        snprintf(msg, sizeof(msg), "Not enough room on the SD card: %d MB are needed, %d MB are free.", size_mb[size_idx],
                 (int)(freeb >> 20));
        menu_box("Create new HD file", msg, 0);
        return 0;
    }

    char path[300];
    mkdir(HDF_DIR, 0777);
    if (!make_file_path(vol_name, path, sizeof(path))) {
        menu_box("Create new HD file", "Cannot find a free file name in 3ds/uae3DSng/hdf.", 0);
        return 0;
    }

    CreateUi ui;
    ui.last_draw = ui.last_poll = 0;
    const char *base = strrchr(path, '/');
    snprintf(ui.file, sizeof(ui.file), "%s", base ? base + 1 : path);
    draw_progress(&ui, 0, 1);

    char err[200];
    log3ds("newhdf: creating '%s', %d MB, volume '%s'", path, size_mb[size_idx], vol_name);
    if (!ofs_create_empty(path, vol_name, bytes, create_progress, &ui, err, sizeof(err))) {
        log3ds("newhdf: not created: %s", err);
        if (strcmp(err, "Cancelled") == 0)
            snprintf(msg, sizeof(msg), "Cancelled. No drive was created.");
        else
            snprintf(msg, sizeof(msg), "Not created: %s", err);
        menu_box("Create new HD file", msg, 0);
        return 0;
    }

    /* like the file selector of the HD File lines: the geometry in front of the path */
    snprintf(hard_files[slot], 256, "%s", path);
    make_hard_file_cfg_line(hard_files[slot]);
    log3ds("newhdf: done, HD File%d = '%s'", slot + 1, hard_files[slot]);

    snprintf(msg, sizeof(msg), "Created %s (%d MB, volume %s:) as HD File%d. It is there after the next reset.%s",
             ui.file, size_mb[size_idx], vol_name, slot + 1,
             mainMenu_bootHD == 0 ? " Boot HD is off: set it to Dir or File1 to use the drive." : "");
    menu_box("Create new HD file", msg, 0);
    return 1;
}
