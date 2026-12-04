/*
 * uae3DSng - "WHDLoad Games" screen (reached from Memory and Disk Options).
 *
 *   - Install game from .lha archive...  : pick an archive, it is installed into ONE Amiga disk image
 *                                           sdmc:/3ds/uae3DSng/whdload/<name>.hdf (hundreds of small files are far
 *                                           too slow on the 3DS SD card)
 *   - <game>                              : write S/Startup-Sequence, mount the whdload folder as the boot "HD Dir"
 *                                           and the image as a hard file behind it, eject the floppies and reset
 *                                           (the main menu does the reset)
 *   - X on a <game>                       : uninstall it (asks first): deletes the image and its info file
 *
 * Every line of text (items, message boxes, help texts) is two text lines apart from the next one; only a separator
 * line may sit in between.
 *
 * The work itself is in src/3ds/whdload3ds.cpp (tested on a PC), this file is only the user interface.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "menu.h"
#include "menu_config.h"

#include <SDL.h>
#include "options.h"
#include "gui.h"
#include "sound.h"
#include "cfgfile.h"
#include "whdload3ds.h"
#include "textinput3ds.h"
#include "log3ds.h"

#ifdef __3DS__
#define SDL_PollEvent N3DS_PollEvent
#endif

char whdload_lha_path[300] = "";            /* set by the file selector (MENU_LOAD_LHA) */

extern char currentDir[300];
extern int emulating;
extern int quit_pressed_in_submenu;
extern bool resetOnStartingApp;
extern SDL_Surface *text_screen;
extern int kickstart;
extern int mainMenu_system;                  /* 0 = A500, 1 = A1200 preset (menu_main.cpp) */
extern void setSystem();                    /* applies the preset: memory, Kickstart, CPU, chipset, speed */
extern const char *text_str_memdisk_separator;

#define LIST_ROWS 12                        /* visible entries; like in all menus, items are two text lines apart */
#define LIST_FIRST_LINE 5                   /* text line of the first game (the install row is line 3, the separator line 4) */
#define MAX_GAMES 256

static char games[MAX_GAMES][WHD_NAME_MAX];
static unsigned char favorites[MAX_GAMES];  /* 1 = favourite (the favourites are listed first) */
static int n_games = 0;
static int have_builtin_whdload = 0;        /* a WHDLoad ships in the romfs (the SD card copy, if any, is preferred) */

/* the options of the selected game, shown under the list (read when the selection changes, not on every redraw) */
static char shown_game[WHD_NAME_MAX] = "";
static char shown_options[WHD_OPTIONS_MAX] = "";

static void refresh_games(void)
{
    n_games = whd_list_games(WHD_ROOT, games, MAX_GAMES, favorites);
    shown_game[0] = '\0';                   /* options may have changed */
}

/* dst = src, cut to maxchars characters with ".." at the end when it was longer */
static void fit_text(char *dst, size_t dst_size, const char *src, size_t maxchars)
{
    if (maxchars + 1 > dst_size)
        maxchars = dst_size - 1;
    size_t len = strlen(src);
    if (len <= maxchars) {
        memcpy(dst, src, len + 1);
        return;
    }
    size_t keep = maxchars > 2 ? maxchars - 2 : 0;
    memcpy(dst, src, keep);
    memcpy(dst + keep, "..", maxchars > 2 ? 3 : 1);
    dst[maxchars] = '\0';
}

static int find_game(const char *name)
{
    for (int i = 0; i < n_games; i++)
        if (strcmp(games[i], name) == 0)
            return i;
    return -1;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* messages                                                                                                         */
/* ---------------------------------------------------------------------------------------------------------------- */

/* Wrapped text in a box. A message waits for A or B. A question (ask = 1) returns 1 for A (yes) and 0 for B (no).
 * Also used by the "Create new HD file" screen (menu_newhdf.cpp). */
int menu_box(const char *title, const char *text, int ask)
{
    const int width = 34;
    char lines[10][48];
    int n = 0;
    const char *p = text;
    while (*p && n < 10) {
        while (*p == ' ')
            p++;
        int len = (int)strlen(p);
        int take = len > width ? width : len;
        if (len > width) {                          /* break at the last space that fits, else hard */
            int cut = take;
            while (cut > 0 && p[cut] != ' ')
                cut--;
            if (cut > 0)
                take = cut;
        }
        const char *nl = (const char *)memchr(p, '\n', take);
        if (nl)
            take = (int)(nl - p);
        memcpy(lines[n], p, take);
        lines[n][take] = '\0';
        n++;
        p += take;
        if (*p == '\n')
            p++;
    }

    int answer = 0;
    SDL_Event ev;
    while (SDL_PollEvent(&ev))
        SDL_Delay(5);
    for (;;) {
        text_draw_background();
        text_draw_window(2, 4, 40, 2 * n + 7, title);
        for (int i = 0; i < n; i++)
            write_text(4, 6 + 2 * i, lines[i]);                 /* all text lines are two lines apart */
        write_text(4, 6 + 2 * n, ask ? "A = yes     B = no" : "Press A or B to continue");
        text_flip();
        SDL_Delay(30);
        int done = 0;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT)
                exit(1);
            if (ev.type == SDL_KEYDOWN &&
                (ev.key.keysym.sym == SDLK_PAGEDOWN || ev.key.keysym.sym == SDLK_END || ev.key.keysym.sym == SDLK_LCTRL)) {
                if (!done)
                    answer = ev.key.keysym.sym == SDLK_PAGEDOWN;
                done = 1;
            }
        }
        if (done)
            break;
    }
    while (SDL_PollEvent(&ev))
        SDL_Delay(5);
    return ask ? answer : 0;
}

static void whd_message_box(const char *title, const char *text)
{
    menu_box(title, text, 0);
}

static int whd_confirm_box(const char *title, const char *text)
{
    return menu_box(title, text, 1);
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* install                                                                                                          */
/* ---------------------------------------------------------------------------------------------------------------- */

typedef struct {
    Uint32 last_draw;
    char archive[WHD_NAME_MAX];
} InstallUi;

static void draw_progress(const InstallUi *ui, const char *item, unsigned done, unsigned total, uint64_t bd, uint64_t bt)
{
    char line[80];
    text_draw_background();
    text_draw_window(2, 2, 40, 14, "Installing WHDLoad game");
    write_text(3, 4, ui->archive);
    write_text(3, 6, item ? item : "");
    snprintf(line, sizeof(line), "%u / %u files   %u / %u KB", done, total, (unsigned)(bd >> 10), (unsigned)(bt >> 10));
    write_text(3, 8, line);
    int max = (int)(bt >> 10);
    if (max < 1)
        max = 1;
    text_draw_barra(MENU_X0 + 3 * MENU_CW, 10 * MENU_RH, 34 * MENU_CW, 8, (int)(bd >> 10), max);
    write_text(3, 12, "B = cancel");
    text_flip();
}

static int install_progress(void *user, const char *item, unsigned done, unsigned total, uint64_t bd, uint64_t bt)
{
    InstallUi *ui = (InstallUi *)user;
    int cancel = 0;
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT)
            cancel = 1;
        else if (ev.type == SDL_KEYDOWN && (ev.key.keysym.sym == SDLK_END || ev.key.keysym.sym == SDLK_LCTRL))
            cancel = 1;
    }
    Uint32 now = SDL_GetTicks();
    if (now - ui->last_draw >= 150 || done == total) {
        ui->last_draw = now;
        draw_progress(ui, item, done, total, bd, bt);
    }
    return cancel;
}

/* returns the index of the installed game in games[] (or -1) */
static int install_from_archive(const char *archive)
{
    InstallUi ui;
    ui.last_draw = 0;
    const char *base = strrchr(archive, '/');
    snprintf(ui.archive, sizeof(ui.archive), "%s", base ? base + 1 : archive);
    draw_progress(&ui, "reading the archive...", 0, 0, 0, 0);

    char game[WHD_NAME_MAX], err[200];
    whd_install_stats st;
    int ok = whd_install_lha(WHD_ROOT, archive, install_progress, &ui, game, sizeof(game), &st, err, sizeof(err));
    refresh_games();
    if (!ok) {
        char msg[300];
        snprintf(msg, sizeof(msg), "Not installed: %s", err);
        whd_message_box("WHDLoad", msg);
        return -1;
    }
    char msg[300];
    double secs = st.elapsed_ms / 1000.0;
    snprintf(msg, sizeof(msg), "Installed \"%s\"\n%u files, %.1f MB in %.1f s%s", game, st.files,
             st.bytes / 1048576.0, secs, st.renamed ? "\nSome long names were shortened (see log)" : "");
    whd_message_box("WHDLoad", msg);
    return find_game(game);
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* launch                                                                                                           */
/* ---------------------------------------------------------------------------------------------------------------- */

static int launch_game(const char *game)
{
    char err[200];
    whd_launch_info info;

    /* WHDLoad games need the A1200 setup: the hard disk image is not mounted under Kickstart 1.2/1.3 (the A500 preset), so WHDLoad would
       never start and the Amiga would just sit there. Such a setup is switched to the A1200 preset below (Kickstart 3.1) once everything
       else is checked; any Kickstart from 2.0 on is left as the user set it. */
    int need_a1200 = (kickstart >= 0 && kickstart < 2);
    int kick_needed = need_a1200 ? 3 : kickstart;

    /* The Amiga boots from the Kickstart ROM chosen in the settings (the one of the A1200 preset when that is switched to). Without the
       file (or "kick.rom") the emulator runs its Kickstart replacement, which cannot start a hard disk: the game would sit in front of a
       dead machine and a black screen. Nothing is changed in the settings before this is known to work. */
    if (kick_needed >= 0 && kick_needed < 6 &&
        !whd_kickstart_present(WHD_KICKSTART_DIR, kickstarts_rom_names[kick_needed], "kick.rom")) {
        char msg[300];
        /* no explicit line breaks: menu_box wraps the text itself */
        if (need_a1200)
            snprintf(msg, sizeof(msg), "WHDLoad games need Kickstart 3.1, but %s is missing. Copy it to %s",
                     kickstarts_rom_names[kick_needed], WHD_KICKSTART_DIR);
        else
            snprintf(msg, sizeof(msg), "Kickstart ROM %s not found. The Amiga cannot start the game without it. Copy it to %s",
                     kickstarts_rom_names[kick_needed], WHD_KICKSTART_DIR);
        log3ds("whdload: not starting '%s': Kickstart ROM %s/%s is missing", game, WHD_KICKSTART_DIR, kickstarts_rom_names[kick_needed]);
        whd_message_box("Cannot start", msg);
        return 0;
    }
    if (!whd_prepare_launch(WHD_ROOT, game, WHD_KICKSTART_DIR, NULL, &info, err, sizeof(err))) {
        whd_message_box("Cannot start", err);
        return 0;
    }

    /* The game's disk image becomes hard file 0. The setting holds the geometry spec in front of the path
       ("32:1:2:512:<path>", the same as the HDF selection in the HD menu makes), which has to fit into 255 bytes. */
    char hardfile[256];
    hardfile[0] = '\0';
    if (info.hdf_path[0]) {
        if (strlen(info.hdf_path) + 16 > sizeof(hardfile)) {
            whd_message_box("Cannot start", "The path of the game image is too long.");
            return 0;
        }
        snprintf(hardfile, sizeof(hardfile), "%s", info.hdf_path);
        if (!make_hard_file_cfg_line(hardfile)) {
            whd_message_box("Cannot start", "Cannot open the game image.");
            return 0;
        }
    }

    /* the whdload folder is the boot "HD Dir" (the main menu's Reset builds the units from these settings) */
    strncpy(uae4all_hard_dir, WHD_ROOT, 255);
    uae4all_hard_dir[255] = '\0';
    make_hard_dir_cfg_line(uae4all_hard_dir);
    if (hardfile[0]) {
        memcpy(uae4all_hard_file0, hardfile, sizeof(hardfile));
    } else if (strstr(uae4all_hard_file0, WHD_ROOT)) {
        uae4all_hard_file0[0] = '\0';                  /* the image of the game started before must not stay mounted */
    }
    mainMenu_bootHD = 1;                            /* Dir first, then the hard files: the folder boots, the image is "WHDGame:" */
    uae4all_image_file0[0] = uae4all_image_file1[0] = uae4all_image_file2[0] = uae4all_image_file3[0] = '\0';
    resetOnStartingApp = true;                      /* main menu: reset / start right after this menu closes */
    if (need_a1200) {
        int old_kickstart = kickstart;
        mainMenu_system = 1;
        setSystem();                                /* the main menu loads the new Kickstart ROM when it resets, kickstart != oldkickstart */
        log3ds("whdload: Kickstart %s cannot mount the game disk, switched to the A1200 setup (Kickstart %s)",
               kickstarts_rom_names[old_kickstart], kickstarts_rom_names[kickstart]);
        whd_message_box("A1200 setup",
                        "WHDLoad games need Kickstart 2.0 or newer. The settings were switched to the A1200 setup "
                        "(Kickstart 3.1, 2 MB chip, 4 MB fast RAM, 68020, AGA).");
    }
    log3ds("whdload: starting '%s' (HD dir '%s', hard file 0 '%s', chip %d, slow %d, fast %d, kickstart %d)", game,
           uae4all_hard_dir, uae4all_hard_file0, mainMenu_chipMemory, mainMenu_slowMemory, mainMenu_fastMemory,
           kickstart);
    return 1;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* uninstall                                                                                                        */
/* ---------------------------------------------------------------------------------------------------------------- */

static void draw_delete(const char *game)
{
    text_draw_background();
    text_draw_window(2, 2, 40, 10, "Deleting WHDLoad game");
    write_text(3, 4, game);
    write_text(3, 6, "Please wait...");
    text_flip();
}

/* is the image of this game one of the hard files (of a running emulator, or of the saved settings)? */
static int hard_file_is_game(const char *spec, const char *hdf_path)
{
    return spec[0] && strstr(spec, hdf_path) != NULL;
}

/* returns 1 when the game is gone */
static int uninstall_game(const char *game)
{
    char hdf_path[300];
    snprintf(hdf_path, sizeof(hdf_path), "%s/%s.hdf", WHD_ROOT, game);
    char *const specs[4] = { uae4all_hard_file0, uae4all_hard_file1, uae4all_hard_file2, uae4all_hard_file3 };
    int mounted = 0;
    for (int i = 0; i < 4; i++)
        if (hard_file_is_game(specs[i], hdf_path))
            mounted = 1;
    if (mounted && emulating) {                     /* the emulator has the file open: deleting it under its feet is not safe */
        whd_message_box("Cannot delete",
                        "This game is loaded in the running emulator. Start another game (or eject the hard disk and "
                        "reset the emulator), then delete it.");
        return 0;
    }

    char text[200];
    snprintf(text, sizeof(text), "Delete \"%s\"?\nThe game and everything saved inside its disk image is removed.", game);
    if (!whd_confirm_box("Uninstall", text))
        return 0;

    draw_delete(game);
    char err[200];
    int ok = whd_uninstall(WHD_ROOT, game, err, sizeof(err));
    refresh_games();
    if (!ok) {
        char msg[300];
        snprintf(msg, sizeof(msg), "Not deleted: %s", err);
        whd_message_box("WHDLoad", msg);
        return 0;
    }
    for (int i = 0; i < 4; i++)                     /* a hard file setting that points to the deleted image would not mount */
        if (hard_file_is_game(specs[i], hdf_path))
            specs[i][0] = '\0';
    return 1;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* favourites and options                                                                                           */
/* ---------------------------------------------------------------------------------------------------------------- */

static void toggle_favorite(const char *game)
{
    int idx = find_game(game);
    int now = idx >= 0 && favorites[idx];
    char err[200];
    if (!whd_set_favorite(WHD_ROOT, game, !now, err, sizeof(err))) {
        char msg[300];
        snprintf(msg, sizeof(msg), "Not saved: %s", err);
        whd_message_box("WHDLoad", msg);
    }
    refresh_games();
}

/* The options are added to the WHDLoad command line after PRELOAD (e.g. CUSTOM1=1 QUITKEY=$5D). The 3DS keyboard asks for them. */
static void edit_options(const char *game)
{
    char current[WHD_OPTIONS_MAX], entered[WHD_OPTIONS_MAX], err[200];
    whd_get_options(WHD_ROOT, game, current, sizeof(current));
    if (!textinput3ds("WHDLoad options, e.g. CUSTOM1=1", current, entered, sizeof(entered)))
        return;
    if (!whd_set_options(WHD_ROOT, game, entered, err, sizeof(err))) {
        char msg[300];
        snprintf(msg, sizeof(msg), "Not saved: %s", err);
        whd_message_box("WHDLoad", msg);
    }
    refresh_games();                                    /* the shown options are read again */
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* the list                                                                                                         */
/* ---------------------------------------------------------------------------------------------------------------- */

static void draw_list(int sel, int top)
{
    static int b = 0;
    int bb = (b % 6) / 3;
    b++;

    text_draw_background();
    text_draw_window(2, 2, 40, 34, "WHDLoad Games");

    int line = 3;
    if (sel == 0 && bb)
        write_text_inv(3, line, "Install game from .lha archive...");
    else
        write_text(3, line, "Install game from .lha archive...");
    line++;
    write_text(3, line, text_str_memdisk_separator);        /* the only thing that may sit between two items */
    line = LIST_FIRST_LINE;

    if (n_games == 0) {
        write_text(3, line, "No games installed yet.");
        if (have_builtin_whdload) {
            write_text(3, line + 2, "A WHDLoad is built in. To use your");
            write_text(3, line + 4, "own, put it into whdload/C/WHDLoad");
            write_text(3, line + 6, "on the SD card (3ds/uae3DSng).");
        } else {
            write_text(3, line + 2, "WHDLoad itself is not included:");
            write_text(3, line + 4, "put it into whdload/C/WHDLoad");
            write_text(3, line + 6, "on the SD card (3ds/uae3DSng).");
        }
    } else {
        for (int i = 0; i < LIST_ROWS && top + i < n_games; i++) {
            int idx = top + i + 1;                  /* list item 0 is the install row */
            char name[48];
            fit_text(name, sizeof(name), games[top + i], 35);
            if (favorites[top + i])
                write_text(3, line, "*");           /* a favourite */
            if (sel == idx && bb)
                write_text_inv(5, line, name);
            else
                write_text(5, line, name);
            line += 2;
        }
        line = LIST_FIRST_LINE + 2 * LIST_ROWS;
        char info[WHD_OPTIONS_MAX + 64], shown[48];
        snprintf(info, sizeof(info), "%d game%s", n_games, n_games == 1 ? "" : "s");
        if (sel >= 1 && sel - 1 < n_games) {
            if (strcmp(shown_game, games[sel - 1]) != 0) {
                snprintf(shown_game, sizeof(shown_game), "%s", games[sel - 1]);
                whd_get_options(WHD_ROOT, shown_game, shown_options, sizeof(shown_options));
            }
            if (shown_options[0])
                snprintf(info + strlen(info), sizeof(info) - strlen(info), "   Options: %s", shown_options);
        }
        fit_text(shown, sizeof(shown), info, 37);
        write_text(3, line, shown);
    }
    int hint = LIST_FIRST_LINE + 2 * LIST_ROWS + 2;
    if (sel == 0 || n_games == 0) {
        write_text(3, hint, "A = install              B = back");
    } else {
        write_text(3, hint, "A = start    X = delete    B = back");
        write_text(3, hint + 2, favorites[sel - 1] ? "Y = no favourite    L = options" : "Y = favourite       L = options");
    }
    text_flip();
}

/* returns 1: a game was started (close all menus, the main menu resets), 0: back, -1: leave the menu completely */
int run_menuWhdload(void)
{
    refresh_games();
    {
        FILE *f = whd_builtin_whdload ? fopen(whd_builtin_whdload, "rb") : NULL;
        have_builtin_whdload = f != NULL;
        if (f)
            fclose(f);
    }
    int sel = 0, top = 0;
    int result = 0;
    int held = 0;                                   /* the direction key that is held down (0 = none): it repeats, like in the other menus */
    Uint32 held_since = 0, last_move = 0;

    SDL_Event ev;
    SDL_Delay(150);
    while (SDL_PollEvent(&ev))
        SDL_Delay(10);

    for (;;) {
        draw_list(sel, top);
        int hit0 = 0, hit1 = 0, hit2 = 0, del = 0, up = 0, down = 0, left = 0, right = 0, fav = 0, opts = 0;
        int repeating = 0;                          /* up/down come from the key repeat: no wrapping around at the ends */
        Uint32 now = SDL_GetTicks();
        while (SDL_PollEvent(&ev) > 0) {
            if (ev.type == SDL_QUIT)
                hit1 = 1;
            else if (ev.type == SDL_KEYUP) {
                if (ev.key.keysym.sym == held)
                    held = 0;
            } else if (ev.type == SDL_KEYDOWN) {
                uae4all_play_click();
                switch (ev.key.keysym.sym) {
                case SDLK_UP:       up = 1; break;
                case SDLK_DOWN:     down = 1; break;
                case SDLK_LEFT:     left = 1; break;
                case SDLK_RIGHT:    right = 1; break;
                case SDLK_PAGEDOWN: hit0 = 1; break;
                case SDLK_END:      hit1 = 1; break;
                case SDLK_LCTRL:    hit2 = 1; break;
                case SDLK_DELETE: case SDLK_BACKSPACE: case SDLK_ESCAPE: case SDLK_PAGEUP: del = 1; break;     /* X, as for "eject HD" */
                case SDLK_HOME:     fav = 1; break;                                                             /* Y */
                case SDLK_RSHIFT:   opts = 1; break;                                                            /* L */
                default: break;
                }
                if (ev.key.keysym.sym == SDLK_UP || ev.key.keysym.sym == SDLK_DOWN ||
                    ev.key.keysym.sym == SDLK_LEFT || ev.key.keysym.sym == SDLK_RIGHT) {
                    held = ev.key.keysym.sym;
                    held_since = last_move = now;
                } else {
                    held = 0;
                }
            }
        }
        if (held && now - held_since > MENU_MIN_HOLDING_TIME && now - last_move > MENU_MOVE_DELAY) {
            last_move = now;                        /* held long enough: one more step */
            repeating = 1;
            up = held == SDLK_UP;
            down = held == SDLK_DOWN;
            left = held == SDLK_LEFT;
            right = held == SDLK_RIGHT;
        }
        int items = n_games + 1;
        if (up)
            sel = sel > 0 ? sel - 1 : (repeating ? 0 : items - 1);
        if (down)
            sel = sel < items - 1 ? sel + 1 : (repeating ? items - 1 : 0);
        if (left)
            sel = sel > 10 ? sel - 10 : 0;
        if (right)
            sel = sel + 10 < items ? sel + 10 : items - 1;
        /* keep the selected game inside the visible part of the list */
        if (sel >= 1) {
            if (sel - 1 < top)
                top = sel - 1;
            if (sel - 1 >= top + LIST_ROWS)
                top = sel - LIST_ROWS;
        } else {
            top = 0;
        }

        if (del && sel >= 1 && sel - 1 < n_games) {
            if (uninstall_game(games[sel - 1])) {
                int items_now = n_games + 1;
                if (sel >= items_now)
                    sel = items_now - 1;
                if (top > 0 && top + LIST_ROWS > n_games)
                    top = n_games > LIST_ROWS ? n_games - LIST_ROWS : 0;
            }
            held = 0;
            continue;                               /* the key events of this round are used up */
        }
        if ((fav || opts) && sel >= 1 && sel - 1 < n_games) {
            char name[WHD_NAME_MAX];
            snprintf(name, sizeof(name), "%s", games[sel - 1]);
            if (fav)
                toggle_favorite(name);
            else
                edit_options(name);
            int idx = find_game(name);                  /* a favourite moves in the list: stay on the game */
            if (idx >= 0) {
                sel = idx + 1;
                if (sel - 1 < top)
                    top = sel - 1;
                if (sel - 1 >= top + LIST_ROWS)
                    top = sel - LIST_ROWS;
            }
            while (SDL_PollEvent(&ev))
                SDL_Delay(5);
            held = 0;
            continue;
        }
        if (hit2 && emulating) {
            quit_pressed_in_submenu = 1;
            result = -1;
            break;
        }
        if (hit1) {
            result = 0;
            break;
        }
        if (hit0) {
            if (sel == 0) {
                whdload_lha_path[0] = '\0';
                if (run_menuLoad(currentDir, MENU_LOAD_LHA) && whdload_lha_path[0]) {
                    int idx = install_from_archive(whdload_lha_path);
                    if (idx >= 0) {
                        sel = idx + 1;
                        top = idx > LIST_ROWS - 1 ? idx - LIST_ROWS + 1 : 0;
                    }
                }
                while (SDL_PollEvent(&ev))
                    SDL_Delay(5);
                held = 0;
            } else if (sel - 1 < n_games) {
                if (launch_game(games[sel - 1])) {
                    result = 1;
                    break;
                }
                held = 0;                           /* its message boxes took the key events */
            }
        }
    }
    while (SDL_PollEvent(&ev))                      /* swallow the key release of the button that closed us */
        SDL_Delay(5);
    return result;
}
