/*
 * uae3DSng - WHDLoad installer / launcher support. See whdload3ds.h.
 *
 * Everything here is plain stdio/POSIX + the vendored Lhasa library, so the same file is compiled for the 3DS and for
 * the host test (tools/whdload_host_test.cpp).
 */
#include "whdload3ds.h"
#include "ofs_image.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

extern "C" {
#include "public/lha_decoder.h"
#include "public/lha_input_stream.h"
#include "public/lha_reader.h"
#include "lha_file_header.h"
#include "crc16.h"
}

#ifdef __3DS__
#include "log3ds.h"
#define WHD_LOG(...) log3ds(__VA_ARGS__)
#else
#define WHD_LOG(...) do { fprintf(stderr, "[whd] " __VA_ARGS__); fputc('\n', stderr); } while (0)
#endif

#define WHD_MARKER      "; uae3DSng WHDLoad launcher"
#define IO_BUFFER_SIZE  (64 * 1024)
#define MAX_PATH_LEN    600

/* ---------------------------------------------------------------------------------------------------------------- */
/* small helpers                                                                                                    */
/* ---------------------------------------------------------------------------------------------------------------- */

const char *whd_builtin_whdload = WHD_BUILTIN_WHDLOAD;
const char *whd_builtin_kickstarts = WHD_BUILTIN_KICKSTARTS;

static void set_err(char *err, size_t err_size, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void set_err(char *err, size_t err_size, const char *fmt, ...)
{
    if (!err || err_size == 0)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, err_size, fmt, ap);
    va_end(ap);
}

static unsigned now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (unsigned)(tv.tv_sec * 1000u + tv.tv_usec / 1000u);
}

static int is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static long file_size(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return -1;
    return (long)st.st_size;
}

/* mkdir -p. Errors of the intermediate steps are ignored (e.g. "sdmc:" itself cannot be created), the result is
   whether the final path is a directory. */
static int mkdir_p(const char *path)
{
    char tmp[MAX_PATH_LEN];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp))
        return 0;
    memcpy(tmp, path, len + 1);
    while (len > 1 && tmp[len - 1] == '/')
        tmp[--len] = '\0';
    for (size_t i = 1; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (!is_dir(tmp))
                mkdir(tmp, 0777);
            tmp[i] = '/';
        }
    }
    if (!is_dir(tmp))
        mkdir(tmp, 0777);
    return is_dir(tmp);
}

static int mkdir_parent(const char *file_path)
{
    char tmp[MAX_PATH_LEN];
    snprintf(tmp, sizeof(tmp), "%s", file_path);
    char *slash = strrchr(tmp, '/');
    if (!slash)
        return 1;
    *slash = '\0';
    return mkdir_p(tmp);
}

static int is_system_folder(const char *name)
{
    static const char *const names[] = { "S", "C", "Libs", "Devs", "L", "Fonts", "Locale", NULL };
    for (int i = 0; names[i]; i++)
        if (strcasecmp(name, names[i]) == 0)
            return 1;
    return 0;
}

static int has_ext(const char *name, const char *ext)   /* ext with the dot */
{
    size_t n = strlen(name), e = strlen(ext);
    return n >= e && strcasecmp(name + n - e, ext) == 0;
}

static int copy_file(const char *src, const char *dst)
{
    FILE *in = fopen(src, "rb");
    if (!in)
        return 0;
    if (!mkdir_parent(dst)) {
        fclose(in);
        return 0;
    }
    FILE *out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return 0;
    }
    char *buf = (char *)malloc(IO_BUFFER_SIZE);
    int ok = buf != NULL;
    while (ok) {
        size_t n = fread(buf, 1, IO_BUFFER_SIZE, in);
        if (n == 0)
            break;
        if (fwrite(buf, 1, n, out) != n)
            ok = 0;
    }
    free(buf);
    fclose(in);
    if (fclose(out) != 0)
        ok = 0;
    if (!ok)
        remove(dst);
    return ok;
}

static char *read_text_file(const char *path, size_t max)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    char *buf = (char *)malloc(max + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t n = fread(buf, 1, max, f);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

static int write_text_file(const char *path, const char *text)
{
    if (!mkdir_parent(path))
        return 0;
    FILE *f = fopen(path, "wb");
    if (!f)
        return 0;
    size_t len = strlen(text);
    int ok = fwrite(text, 1, len, f) == len;
    if (fclose(f) != 0)
        ok = 0;
    return ok;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* names                                                                                                            */
/* ---------------------------------------------------------------------------------------------------------------- */

void whd_game_name_from_archive(const char *archive_path, char *folder, size_t folder_size)
{
    if (folder_size == 0)
        return;
    const char *base = archive_path ? archive_path : "";
    for (const char *p = base; *p; p++)
        if (*p == '/' || *p == '\\' || *p == ':')
            base = p + 1;

    char tmp[96];
    snprintf(tmp, sizeof(tmp), "%s", base);
    size_t len = strlen(tmp);
    if (has_ext(tmp, ".lha") || has_ext(tmp, ".lzh"))
        tmp[len -= 4] = '\0';

    for (size_t i = 0; tmp[i]; i++) {
        unsigned char c = (unsigned char)tmp[i];
        if (!(isalnum(c) && c < 0x80) && c != ' ' && c != '_' && c != '-' && c != '.' && c != '(' && c != ')' &&
            c != '+' && c != ',')
            tmp[i] = '_';
    }
    /* no leading/trailing dots or spaces (not valid on FAT) */
    char *start = tmp;
    while (*start == ' ' || *start == '.')
        start++;
    len = strlen(start);
    while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '.'))
        start[--len] = '\0';

    if (*start == '\0')
        snprintf(folder, folder_size, "game");
    else if (is_system_folder(start))
        snprintf(folder, folder_size, "%s_game", start);
    else
        snprintf(folder, folder_size, "%s", start);
}

typedef struct {
    char rel[MAX_PATH_LEN];   /* path inside the game image */
    int depth;
} Slave;

/* the one closest to the top, then the shortest name, then alphabetical (Game.slave wins over GameCD.slave) */
static int better_slave(const Slave *a, const Slave *b)
{
    if (a->depth != b->depth)
        return a->depth < b->depth;
    if (strlen(a->rel) != strlen(b->rel))
        return strlen(a->rel) < strlen(b->rel);
    return strcasecmp(a->rel, b->rel) < 0;
}

/* A .slave file found while installing: keep the best one. rel = path inside the game,
   depth > 4 and names with control characters are not considered (the name goes into a script and the info file). */
static void consider_slave(Slave *best, int *have, const char *rel)
{
    if (!has_ext(rel, ".slave"))
        return;
    Slave cand;
    cand.depth = 0;
    for (const char *p = rel; *p; p++) {
        if (*p == '/')
            cand.depth++;
        if ((unsigned char)*p < 0x20 || *p == 0x7f)
            return;
    }
    if (cand.depth > 4 || strlen(rel) >= sizeof(cand.rel))
        return;
    snprintf(cand.rel, sizeof(cand.rel), "%s", rel);
    if (!*have || better_slave(&cand, best)) {
        *best = cand;
        *have = 1;
    }
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* install = decode the archive into a disk image                                                                   */
/* ---------------------------------------------------------------------------------------------------------------- */

static int is_dir_entry(const LHAFileHeader *h)
{
    return strcmp(h->compress_method, LHA_COMPRESS_TYPE_DIR) == 0;
}

int whd_image_requires_slave = 1;

#define IMAGE_SPARE_MIN   (2u * 1024 * 1024)      /* free space left in the image for savegames etc.: this + 3 % */

/* the path of an entry as the Amiga sees it: separators '/', nothing to leave the image */
static int image_path_usable(const char *path)
{
    int components = 0;
    const char *p = path;
    while (*p) {
        while (*p == '/')
            p++;
        const char *q = p;
        while (*q && *q != '/')
            q++;
        size_t n = (size_t)(q - p);
        if (n == 2 && p[0] == '.' && p[1] == '.')
            return 0;
        if (n > 0 && !(n == 1 && p[0] == '.'))
            components++;
        p = q;
    }
    return components > 0;
}

static int install_image(const char *root, const char *archive, const char *name, whd_progress_fn progress,
                         void *user, whd_install_stats *stats, char *err, size_t err_size)
{
    whd_install_stats st;
    memset(&st, 0, sizeof(st));
    unsigned t0 = now_ms();

    char hdf[MAX_PATH_LEN], tmp[MAX_PATH_LEN], info[MAX_PATH_LEN];
    snprintf(hdf, sizeof(hdf), "%s/%s.hdf", root, name);
    snprintf(tmp, sizeof(tmp), "%s/%s.hdf.tmp", root, name);
    snprintf(info, sizeof(info), "%s/%s.whd", root, name);
    if (!mkdir_p(root)) {
        set_err(err, err_size, "Cannot create %s", root);
        return 0;
    }

    OfsImage *img = ofs_new(WHD_VOLUME_NAME);
    int *ids = NULL;                                        /* per archive entry: file id in the image, -1 = no data */
    size_t n_ids = 0, cap_ids = 0;
    uint8_t *buf = NULL;
    LHAInputStream *stream = NULL;
    LHAReader *reader = NULL;
    Slave slave;
    int have_slave = 0, ok = 1, writing = 0;
    unsigned files_total = 0;
    uint64_t bytes_total = 0;
    memset(&slave, 0, sizeof(slave));
    if (!img) {
        set_err(err, err_size, "Out of memory");
        return 0;
    }

    /* pass 1: read the headers (the packed data is skipped), describe the contents of the image */
    stream = lha_input_stream_from((char *)archive);
    reader = stream ? lha_reader_new(stream) : NULL;
    if (!reader) {
        set_err(err, err_size, stream ? "Out of memory" : "Cannot open the archive");
        ok = 0;
    } else {
        lha_reader_set_dir_policy(reader, LHA_READER_DIR_PLAIN);
    }
    LHAFileHeader *h;
    while (ok && (h = lha_reader_next_file(reader)) != NULL) {
        int id = -1;
        if (n_ids == cap_ids) {
            size_t ncap = cap_ids ? cap_ids * 2 : 256;
            int *nids = (int *)realloc(ids, ncap * sizeof(int));
            if (!nids) {
                set_err(err, err_size, "Out of memory");
                ok = 0;
                break;
            }
            ids = nids;
            cap_ids = ncap;
        }
        if (!(is_dir_entry(h) && h->symlink_target)) {      /* symbolic links do not exist on the Amiga */
            char *full = lha_file_header_full_path(h);
            if (full)
                for (char *c = full; *c; c++)
                    if (*c == '\\')
                        *c = '/';
            if (!full || !image_path_usable(full)) {
                WHD_LOG("whdload: skipped an entry with an unusable path (%u bytes)", full ? (unsigned)strlen(full) : 0u);
            } else if (is_dir_entry(h)) {
                int dir_id = ofs_add_dir(img, full, (long)h->timestamp, &st.renamed, err, err_size);
                if (dir_id == OFS_ERR_EXISTS) {
                    WHD_LOG("whdload: skipped folder '%s' (the name is used by a file)", full);
                    if (err && err_size)
                        err[0] = '\0';
                } else if (dir_id < 0) {
                    ok = 0;
                }
            } else if (!lha_decoder_for_name(h->compress_method)) {
                set_err(err, err_size, "%s: unsupported compression method %s", full, h->compress_method);
                ok = 0;
            } else if ((uint64_t)h->length > 0xffffffffull) {
                set_err(err, err_size, "%s is too big", full);
                ok = 0;
            } else {
                unsigned renamed_before = st.renamed;
                id = ofs_add_file(img, full, (uint32_t)h->length, (long)h->timestamp, &st.renamed, err, err_size);
                if (id == OFS_ERR_EXISTS) {
                    /* the same name twice in one archive: the first one is kept (the later ones are skipped) */
                    WHD_LOG("whdload: skipped '%s' (the name is already used)", full);
                    if (err && err_size)
                        err[0] = '\0';
                    st.skipped++;
                    id = -1;
                } else if (id < 0) {
                    ok = 0;
                } else {
                    files_total++;
                    bytes_total += h->length;
                    char stored[MAX_PATH_LEN];
                    int have_stored = ofs_entry_path(img, id, stored, sizeof(stored));
                    if (st.renamed != renamed_before) {
                        WHD_LOG("whdload: entry stored as '%s' (a name is longer than 30 characters)",
                                have_stored ? stored : full);
                        st.renamed = renamed_before + 1;    /* count entries, not components */
                    }
                    if (have_stored)
                        consider_slave(&slave, &have_slave, stored);
                }
            }
            free(full);
        }
        ids[n_ids++] = ok ? id : -1;
    }
    if (reader)
        lha_reader_free(reader);
    if (stream)
        lha_input_stream_free(stream);
    reader = NULL;
    stream = NULL;

    if (ok && n_ids == 0) {
        set_err(err, err_size, "Not an LHA archive (or empty)");
        ok = 0;
    }
    if (ok && !have_slave && whd_image_requires_slave) {
        set_err(err, err_size, "No .slave file in the archive: not a WHDLoad game");
        ok = 0;
    }
    uint64_t spare = IMAGE_SPARE_MIN + bytes_total / 32;
    if (ok && !ofs_layout(img, spare, err, err_size))
        ok = 0;
    if (ok)
        WHD_LOG("whdload: installing '%s' -> %s : %u files, %u bytes, image %u bytes, slave %s", archive, hdf,
                files_total, (unsigned)bytes_total, (unsigned)ofs_image_bytes(img), have_slave ? slave.rel : "(none)");

    /* pass 2: decode and write the image front to back */
    if (ok) {
        remove(tmp);
        if (!ofs_begin_write(img, tmp, err, err_size)) {
            ok = 0;
        } else {
            writing = 1;
            stream = lha_input_stream_from((char *)archive);
            reader = stream ? lha_reader_new(stream) : NULL;
            buf = (uint8_t *)malloc(IO_BUFFER_SIZE);
            if (!reader || !buf) {
                set_err(err, err_size, "Out of memory");
                ok = 0;
            } else {
                lha_reader_set_dir_policy(reader, LHA_READER_DIR_PLAIN);
            }
        }
    }
    uint64_t bytes_done = 0;
    size_t ord = 0;
    while (ok && (h = lha_reader_next_file(reader)) != NULL) {
        int id = ord < n_ids ? ids[ord] : -1;
        ord++;
        if (id < 0)
            continue;

        char *full = lha_file_header_full_path(h);
        const char *item = full ? full : "";
        uint16_t crc = 0;
        uint64_t written = 0;
        for (;;) {
            size_t n = lha_reader_read(reader, buf, IO_BUFFER_SIZE);
            if (n == 0)
                break;
            lha_crc16_buf(&crc, buf, n);
            if (written + n > h->length || !ofs_write_file(img, id, buf, n, err, err_size)) {
                if (written + n > h->length)
                    set_err(err, err_size, "%s is damaged (wrong length)", item);
                ok = 0;
                break;
            }
            written += n;
            bytes_done += n;
            if (progress && progress(user, item, st.files, files_total, bytes_done, bytes_total)) {
                set_err(err, err_size, "Cancelled");
                ok = 0;
                break;
            }
        }
        if (ok && (written != h->length || crc != h->crc)) {
            set_err(err, err_size, "%s is damaged (%s)", item, written != h->length ? "wrong length" : "CRC error");
            ok = 0;
        }
        if (ok) {
            st.files++;
            st.bytes += written;
            if (progress && progress(user, item, st.files, files_total, bytes_done, bytes_total)) {
                set_err(err, err_size, "Cancelled");
                ok = 0;
            }
        }
        free(full);
    }
    free(buf);
    if (reader)
        lha_reader_free(reader);
    if (stream)
        lha_input_stream_free(stream);
    free(ids);

    if (ok && writing) {
        if (!ofs_finish(img, err, err_size))
            ok = 0;
        writing = 0;
    }
    if (writing)
        ofs_abort(img);
    if (ok) {
        st.image_bytes = ofs_image_bytes(img);
        st.has_slave = have_slave;
    }
    ofs_free(img);

    if (ok) {
        remove(hdf);                                        /* an earlier install of the same game */
        if (rename(tmp, hdf) != 0) {
            set_err(err, err_size, "Cannot create %s (%s)", hdf, strerror(errno));
            ok = 0;
        }
    }
    if (ok) {
        char text[MAX_PATH_LEN + WHD_OPTIONS_MAX + 64];
        snprintf(text, sizeof(text), "; uae3DSng WHDLoad game image\nslave=%s\n", have_slave ? slave.rel : "");
        char options[WHD_OPTIONS_MAX];
        if (whd_get_options(root, name, options, sizeof(options)) && options[0])    /* a reinstall keeps them */
            snprintf(text + strlen(text), sizeof(text) - strlen(text), "options=%s\n", options);
        if (!write_text_file(info, text)) {
            set_err(err, err_size, "Cannot write %s", info);
            remove(hdf);
            ok = 0;
        }
    }
    if (!ok)
        remove(tmp);

    st.elapsed_ms = now_ms() - t0;
    if (stats)
        *stats = st;
    if (!ok) {
        WHD_LOG("whdload: install failed after %u files: %s", st.files, err ? err : "");
        return 0;
    }
    WHD_LOG("whdload: installed %u files, %u bytes into %s (%u bytes), %u renamed in %u ms", st.files,
            (unsigned)st.bytes, hdf, (unsigned)st.image_bytes, st.renamed, st.elapsed_ms);
    return 1;
}

int whd_install_lha(const char *root, const char *archive, whd_progress_fn progress, void *user, char *game_name,
                    size_t game_name_size, whd_install_stats *stats, char *err, size_t err_size)
{
    if (game_name && game_name_size)
        game_name[0] = '\0';
    if (err && err_size)
        err[0] = '\0';
    if (stats)
        memset(stats, 0, sizeof(*stats));

    char name[WHD_NAME_MAX];
    whd_game_name_from_archive(archive, name, sizeof(name));
    int ok = install_image(root, archive, name, progress, user, stats, err, err_size);
    if (ok && game_name && game_name_size)
        snprintf(game_name, game_name_size, "%s", name);
    return ok;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* list                                                                                                             */
/* ---------------------------------------------------------------------------------------------------------------- */

static int name_cmp(const void *a, const void *b)
{
    return strcasecmp((const char *)a, (const char *)b);
}

/* A game name as it may be used for a file name inside the root: not empty, no path, no system folder */
static int game_name_ok(const char *game)
{
    return game && game[0] && game[0] != '.' && !strchr(game, '/') && !strchr(game, '\\') && !strchr(game, ':') &&
           !is_system_folder(game) && strlen(game) < WHD_NAME_MAX;
}

/* The value of the line "key=value" (the line starts with the key) of an info file. Returns 1 when there is such a line
   (out = the value without the line end), else 0 (out = ""). A value that does not fit is cut. */
static int info_get(const char *text, const char *key, char *out, size_t out_size)
{
    if (out_size)
        out[0] = '\0';
    if (!text || out_size == 0)
        return 0;
    size_t klen = strlen(key);
    const char *p = text;
    while (*p) {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            const char *v = p + klen + 1;
            size_t n = strcspn(v, "\r\n");
            if (n >= out_size)
                n = out_size - 1;
            memcpy(out, v, n);
            out[n] = '\0';
            return 1;
        }
        p += strcspn(p, "\n");
        if (*p == '\n')
            p++;
    }
    return 0;
}

/* Replace <path> by <text>: the new content is written to <path>.tmp first, so that a failure leaves the old file alone */
static int replace_text_file(const char *path, const char *text)
{
    char tmp[MAX_PATH_LEN];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (!write_text_file(tmp, text)) {
        remove(tmp);
        return 0;
    }
    remove(path);
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return 0;
    }
    return 1;
}

/* ---- favourites: <root>/favorites.txt, one game name per line ---- */

static void favorites_path(const char *root, char *path, size_t size)
{
    snprintf(path, size, "%s/favorites.txt", root);
}

/* is the line at p (up to the line end) the name? FAT does not care about the case */
static int line_is_name(const char *p, const char *name)
{
    size_t n = strcspn(p, "\r\n");
    return n == strlen(name) && strncasecmp(p, name, n) == 0;
}

static int in_favorites(const char *text, const char *name)
{
    for (const char *p = text; text && *p;) {
        if (line_is_name(p, name))
            return 1;
        p += strcspn(p, "\n");
        if (*p == '\n')
            p++;
    }
    return 0;
}

/* the favourites file without the name, plus the name at the end when add != 0 (returns malloc'ed text) */
static char *favorites_with(const char *text, const char *name, int add)
{
    size_t cap = (text ? strlen(text) : 0) + strlen(name) + 4;
    char *out = (char *)calloc(1, cap);
    if (!out)
        return NULL;
    size_t len = 0;
    for (const char *p = text; text && *p;) {
        size_t n = strcspn(p, "\r\n");
        if (n > 0 && !line_is_name(p, name)) {
            memcpy(out + len, p, n);
            len += n;
            out[len++] = '\n';
        }
        p += n;
        while (*p == '\r' || *p == '\n')
            p++;
    }
    if (add) {
        memcpy(out + len, name, strlen(name));
        len += strlen(name);
        out[len++] = '\n';
    }
    out[len] = '\0';
    return out;
}

int whd_set_favorite(const char *root, const char *game, int favorite, char *err, size_t err_size)
{
    if (err && err_size)
        err[0] = '\0';
    if (!game_name_ok(game)) {
        set_err(err, err_size, "Invalid game name");
        return 0;
    }
    char path[MAX_PATH_LEN];
    favorites_path(root, path, sizeof(path));
    char *text = read_text_file(path, 64000);
    char *out = favorites_with(text, game, favorite != 0);
    free(text);
    if (!out) {
        set_err(err, err_size, "Out of memory");
        return 0;
    }
    int ok = replace_text_file(path, out);
    free(out);
    if (!ok)
        set_err(err, err_size, "Cannot write %s (SD card full or locked?)", path);
    return ok;
}

int whd_list_games(const char *root, char names[][WHD_NAME_MAX], int max_names, unsigned char *favorite)
{
    DIR *d = opendir(root);
    if (favorite)
        memset(favorite, 0, (size_t)(max_names > 0 ? max_names : 0));
    if (!d)
        return 0;
    int count = 0;
    struct dirent *e;
    while (count < max_names && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' || !has_ext(e->d_name, ".hdf") || strlen(e->d_name) >= WHD_NAME_MAX)
            continue;
        /* a game is <name>.hdf together with <name>.whd */
        char name[WHD_NAME_MAX], path[MAX_PATH_LEN], info[MAX_PATH_LEN];
        snprintf(name, sizeof(name), "%s", e->d_name);
        name[strlen(name) - 4] = '\0';
        snprintf(path, sizeof(path), "%s/%s", root, e->d_name);
        snprintf(info, sizeof(info), "%s/%s.whd", root, name);
        if (name[0] && file_size(path) > 0 && file_size(info) > 0)
            snprintf(names[count++], WHD_NAME_MAX, "%s", name);
    }
    closedir(d);
    if (count > 1) {
        qsort(names, (size_t)count, WHD_NAME_MAX, name_cmp);
        int out = 1;                                        /* names that differ in case only (FAT): once */
        for (int i = 1; i < count; i++)
            if (strcasecmp(names[i], names[out - 1]) != 0) {
                if (out != i)
                    memcpy(names[out], names[i], WHD_NAME_MAX);
                out++;
            }
        count = out;
    }

    /* the favourites first (stable: both groups stay sorted by name) */
    if (count > 0) {
        char path[MAX_PATH_LEN];
        favorites_path(root, path, sizeof(path));
        char *text = read_text_file(path, 64000);
        char (*sorted)[WHD_NAME_MAX] = text ? (char (*)[WHD_NAME_MAX])malloc((size_t)count * WHD_NAME_MAX) : NULL;
        if (sorted) {
            int n = 0, nfav = 0;
            for (int i = 0; i < count; i++)
                if (in_favorites(text, names[i]))
                    memcpy(sorted[n++], names[i], WHD_NAME_MAX);
            nfav = n;
            for (int i = 0; i < count; i++)
                if (!in_favorites(text, names[i]))
                    memcpy(sorted[n++], names[i], WHD_NAME_MAX);
            memcpy(names, sorted, (size_t)count * WHD_NAME_MAX);
            if (favorite)
                memset(favorite, 1, (size_t)nfav);
        }
        free(sorted);
        free(text);
    }
    return count;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* options of a game                                                                                                */
/* ---------------------------------------------------------------------------------------------------------------- */

int whd_get_options(const char *root, const char *game, char *options, size_t options_size)
{
    if (options_size)
        options[0] = '\0';
    if (!game_name_ok(game))
        return 0;
    char info[MAX_PATH_LEN];
    snprintf(info, sizeof(info), "%s/%s.whd", root, game);
    char *text = read_text_file(info, 4000);
    if (!text)
        return 0;
    info_get(text, "options", options, options_size);
    free(text);
    return 1;
}

int whd_set_options(const char *root, const char *game, const char *options, char *err, size_t err_size)
{
    if (err && err_size)
        err[0] = '\0';
    if (!game_name_ok(game)) {
        set_err(err, err_size, "Invalid game name");
        return 0;
    }
    char info[MAX_PATH_LEN];
    snprintf(info, sizeof(info), "%s/%s.whd", root, game);
    char *old = read_text_file(info, 4000);
    if (!old || !old[0]) {
        free(old);
        set_err(err, err_size, "Game not found: %s", game);
        return 0;
    }

    char clean[WHD_OPTIONS_MAX];
    size_t n = 0;
    for (const char *p = options ? options : ""; *p && n + 1 < sizeof(clean); p++)
        clean[n++] = (*p >= ' ' && *p <= '~') ? *p : '?';
    while (n > 0 && clean[n - 1] == ' ')
        n--;
    clean[n] = '\0';
    const char *start = clean;
    while (*start == ' ')
        start++;

    /* the old file without its options= lines, then the new one */
    size_t cap = strlen(old) + strlen(start) + 16;
    char *text = (char *)calloc(1, cap);
    if (!text) {
        free(old);
        set_err(err, err_size, "Out of memory");
        return 0;
    }
    size_t len = 0;
    for (const char *p = old; *p;) {
        size_t line = strcspn(p, "\n");
        if (*(p + line) == '\n')
            line++;
        if (strncmp(p, "options=", 8) != 0) {
            memcpy(text + len, p, line);
            len += line;
        }
        p += line;
    }
    if (len > 0 && text[len - 1] != '\n')
        text[len++] = '\n';
    if (*start)
        len += (size_t)snprintf(text + len, cap - len, "options=%s\n", start);
    text[len] = '\0';
    free(old);

    int ok = replace_text_file(info, text);
    free(text);
    if (!ok)
        set_err(err, err_size, "Cannot write %s.whd (SD card full or locked?)", game);
    else
        WHD_LOG("whdload: options of '%s': '%s'", game, start);
    return ok;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* uninstall                                                                                                        */
/* ---------------------------------------------------------------------------------------------------------------- */

static int path_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

int whd_uninstall(const char *root, const char *game, char *err, size_t err_size)
{
    if (!game_name_ok(game)) {
        set_err(err, err_size, "Invalid game name");
        return 0;
    }
    char hdf[MAX_PATH_LEN], tmp[MAX_PATH_LEN], info[MAX_PATH_LEN];
    snprintf(hdf, sizeof(hdf), "%s/%s.hdf", root, game);
    snprintf(tmp, sizeof(tmp), "%s/%s.hdf.tmp", root, game);
    snprintf(info, sizeof(info), "%s/%s.whd", root, game);
    if (!path_exists(hdf) && !path_exists(tmp) && !path_exists(info)) {
        set_err(err, err_size, "Game not found: %s", game);
        return 0;
    }
    WHD_LOG("whdload: uninstalling '%s'", game);

    /* the info file first: without it the image is no longer listed or started, whatever happens next */
    const char *files[3] = { info, tmp, hdf };
    for (int i = 0; i < 3; i++) {
        if (!path_exists(files[i]))
            continue;
        if (remove(files[i]) != 0 && path_exists(files[i])) {
            const char *base = strrchr(files[i], '/');
            set_err(err, err_size, "Cannot delete %s (errno %d)", base ? base + 1 : files[i], errno);
            WHD_LOG("whdload: cannot delete %s (errno %d)", files[i], errno);
            return 0;
        }
    }
    {
        char fav[MAX_PATH_LEN];                             /* no longer a favourite (no harm if this fails) */
        favorites_path(root, fav, sizeof(fav));
        char *text = read_text_file(fav, 64000);
        if (text && in_favorites(text, game))
            whd_set_favorite(root, game, 0, NULL, 0);
        free(text);
    }
    WHD_LOG("whdload: uninstalled '%s'", game);
    return 1;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* launch                                                                                                           */
/* ---------------------------------------------------------------------------------------------------------------- */

/* WHDLoad looks for its Kickstart images under these names; the candidates are what people call the files. The first candidate
   that exists in the Kickstart folder is used, so a file that already has the WHDLoad name wins over a generic name like
   kick31.rom (which may well be another revision of 3.1: WHDLoad rejects those as "invalid kickstart image"). */
typedef struct {
    const char *dest;
    const char *candidates[8];
} KickAlias;

static const KickAlias kick_aliases[] = {
    { "kick33180.A500",     { "kick33180.A500", "kick12.rom", "kick1.2.rom", "amiga-os-120.rom", "kick120.rom", NULL } },
    { "kick34005.A500",     { "kick34005.A500", "kick13.rom", "kick1.3.rom", "amiga-os-130.rom", "kick130.rom", NULL } },
    { "kick37175.A500",     { "kick37175.A500", "kick20.rom", "kick2.04.rom", "amiga-os-204.rom", NULL } },
    { "kick37350.A600",     { "kick37350.A600", "kick205.rom", "kick2.05.rom", "amiga-os-205-a600.rom", NULL } },
    { "kick39106.A1200",    { "kick39106.A1200", "kick30.rom", "kick3.0.rom", "amiga-os-300-a1200.rom", NULL } },
    { "kick40068.A1200",    { "kick40068.A1200", "kick31.rom", "kick3.1.rom", "amiga-os-310-a1200.rom", "kick310.rom",
                              NULL } },
    { "kick40063.A600",     { "kick40063.A600", "amiga-os-310-a600.rom", NULL } },
    { "kick40068.A4000",    { "kick40068.A4000", "amiga-os-310-a4000.rom", NULL } },
    { "kick40060.CD32",     { "kick40060.CD32", "amiga-os-310-cd32.rom", "cd32.rom", NULL } },
    { "kick40060.CD32.ext", { "kick40060.CD32.ext", "cd32.ext", NULL } },
    { "rom.key",            { "rom.key", NULL } },
    { NULL, { NULL } }
};

static int files_equal(const char *a, const char *b)
{
    if (file_size(a) != file_size(b))
        return 0;
    FILE *fa = fopen(a, "rb");
    FILE *fb = fopen(b, "rb");
    char *buf = (char *)malloc(2 * IO_BUFFER_SIZE);
    int equal = fa && fb && buf;
    while (equal) {
        size_t na = fread(buf, 1, IO_BUFFER_SIZE, fa);
        size_t nb = fread(buf + IO_BUFFER_SIZE, 1, IO_BUFFER_SIZE, fb);
        if (na != nb || memcmp(buf, buf + IO_BUFFER_SIZE, na) != 0)
            equal = 0;
        else if (na == 0)
            break;
    }
    free(buf);
    if (fa)
        fclose(fa);
    if (fb)
        fclose(fb);
    return equal;
}

#if !defined(__3DS__) || defined(DIAG3DS)               /* only the log lines use it */
static unsigned crc32_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    unsigned crc = 0xffffffffu;
    unsigned char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        for (size_t i = 0; i < n; i++) {
            crc ^= buf[i];
            for (int k = 0; k < 8; k++)
                crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        }
    fclose(f);
    return ~crc;
}
#endif

/* The file in the user's Kickstart folder is the authority: it is copied when the one in DEVS:Kickstarts is missing or
   differs (same size is not enough: all Kickstart 3.1 images are 512 KB, and a copy made from another file earlier must not stay). */
static void deploy_file(const char *src, const char *dst)
{
    long s = file_size(src);
    if (s <= 0)
        return;
    if (file_size(dst) == s && files_equal(src, dst))
        return;
    if (copy_file(src, dst))
        WHD_LOG("whdload: copied %s -> %s", src, dst);
    else
        WHD_LOG("whdload: could not copy %s -> %s", src, dst);
}

/* Copies the relocation / patch tables that ship with the app (WHDLoad cannot start a game that uses its Kickstart
   emulation without <kick>.RTB) into DEVS:Kickstarts. A file that is already there is never replaced. */
static void deploy_builtin_kickstarts(const char *dst_dir)
{
    if (!whd_builtin_kickstarts)
        return;
    DIR *d = opendir(whd_builtin_kickstarts);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        char src[MAX_PATH_LEN], dst[MAX_PATH_LEN];
        snprintf(src, sizeof(src), "%s/%s", whd_builtin_kickstarts, e->d_name);
        snprintf(dst, sizeof(dst), "%s/%s", dst_dir, e->d_name);
        if (file_size(dst) > 0 || file_size(src) <= 0)
            continue;
        if (copy_file(src, dst))
            WHD_LOG("whdload: installed built-in %s", e->d_name);
        else
            WHD_LOG("whdload: could not copy built-in %s -> %s", src, dst);
    }
    closedir(d);
}

static void deploy_kickstarts(const char *root, const char *kick_dir)
{
    char dst_dir[MAX_PATH_LEN];
    snprintf(dst_dir, sizeof(dst_dir), "%s/Devs/Kickstarts", root);
    mkdir_p(dst_dir);

    deploy_builtin_kickstarts(dst_dir);

    /* what the user keeps in the Kickstart folder wins over the built-in tables */
    if (!kick_dir || !is_dir(kick_dir))
        return;
    for (int i = 0; kick_aliases[i].dest; i++) {
        char dst[MAX_PATH_LEN];
        snprintf(dst, sizeof(dst), "%s/%s", dst_dir, kick_aliases[i].dest);
        for (int c = 0; kick_aliases[i].candidates[c]; c++) {
            char src[MAX_PATH_LEN];
            snprintf(src, sizeof(src), "%s/%s", kick_dir, kick_aliases[i].candidates[c]);
            if (file_size(src) > 0) {
                deploy_file(src, dst);
                WHD_LOG("whdload: Kickstart %s <- %s: %ld bytes, crc32 %08x", kick_aliases[i].dest, kick_aliases[i].candidates[c],
                        file_size(dst), crc32_file(dst));
                break;
            }
        }
    }
    /* relocation / patch tables and keys that the user keeps next to the ROMs */
    DIR *d = opendir(kick_dir);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (has_ext(e->d_name, ".rtb") || has_ext(e->d_name, ".pat") || has_ext(e->d_name, ".key")) {
            char src[MAX_PATH_LEN], dst[MAX_PATH_LEN];
            snprintf(src, sizeof(src), "%s/%s", kick_dir, e->d_name);
            snprintf(dst, sizeof(dst), "%s/%s", dst_dir, e->d_name);
            deploy_file(src, dst);
        }
    }
    closedir(d);
}

/* line that starts with "EndCLI" (the end of a Workbench startup sequence) */
static char *find_endcli(char *text)
{
    for (char *line = text; line && *line;) {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (strncasecmp(p, "endcli", 6) == 0)
            return line;
        line = strchr(line, '\n');
        if (line)
            line++;
    }
    return NULL;
}

/* AmigaDOS string in quotes: '*' is the escape character there */
int whd_kickstart_present(const char *kick_dir, const char *rom_name, const char *fallback)
{
    if (kick_dir && rom_name && rom_name[0]) {
        char path[MAX_PATH_LEN];
        snprintf(path, sizeof(path), "%s/%s", kick_dir, rom_name);
        if (file_size(path) > 0)
            return 1;
    }
    return fallback && fallback[0] && file_size(fallback) > 0;
}

static void append_quoted(char *out, size_t size, const char *text)
{
    size_t n = strlen(out);
    if (n + 1 < size)
        out[n++] = '"';
    for (const char *p = text; *p && n + 3 < size; p++) {
        if (*p == '"' || *p == '*')
            out[n++] = '*';
        out[n++] = ((unsigned char)*p < 0x20) ? '_' : *p;
    }
    if (n + 2 < size)
        out[n++] = '"';
    out[n] = '\0';
}

int whd_prepare_launch(const char *root, const char *game, const char *kick_dir, const char *extra_args,
                       whd_launch_info *info, char *err, size_t err_size)
{
    if (err && err_size)
        err[0] = '\0';
    if (info)
        info->hdf_path[0] = '\0';
    if (!game || !game[0] || strchr(game, '/') || strchr(game, '\\') || strcmp(game, "..") == 0) {
        set_err(err, err_size, "Invalid game name");
        return 0;
    }
    char hdf_path[MAX_PATH_LEN], info_path[MAX_PATH_LEN];
    snprintf(hdf_path, sizeof(hdf_path), "%s/%s.hdf", root, game);
    snprintf(info_path, sizeof(info_path), "%s/%s.whd", root, game);
    if (file_size(hdf_path) <= 0 || file_size(info_path) <= 0) {
        set_err(err, err_size, "Game not found: %s", game);
        return 0;
    }

    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "%s/C/WHDLoad", root);
    if (file_size(path) <= 0) {
        /* none on the SD card: use the copy that ships with the app (a file the user put there is never touched) */
        if (!whd_builtin_whdload || file_size(whd_builtin_whdload) <= 0) {
            set_err(err, err_size, "WHDLoad is missing: copy it to %s", path);
            return 0;
        }
        if (!copy_file(whd_builtin_whdload, path) || file_size(path) != file_size(whd_builtin_whdload)) {
            set_err(err, err_size, "Cannot write %s (SD card full or locked?)", path);
            return 0;
        }
        WHD_LOG("whdload: no C/WHDLoad on the SD card, installed the built-in copy (%ld bytes)", file_size(path));
    }

    deploy_kickstarts(root, kick_dir);

    /* the info file written by the installer names the slave: no scan of the image */
    char slave_rel[MAX_PATH_LEN], game_options[WHD_OPTIONS_MAX];
    slave_rel[0] = '\0';
    game_options[0] = '\0';
    {
        char *text = read_text_file(info_path, 4000);
        info_get(text, "slave", slave_rel, sizeof(slave_rel));
        info_get(text, "options", game_options, sizeof(game_options));
        free(text);
        if (!slave_rel[0]) {
            set_err(err, err_size, "%s.whd is damaged: install the game again", game);
            return 0;
        }
        WHD_LOG("whdload: image %s, slave %s", hdf_path, slave_rel);
    }

    /* split into the directory (relative to the volume) and the slave file name */
    const char *volume = WHD_VOLUME_NAME ":";
    char amiga_dir[MAX_PATH_LEN], slave_file[256];
    const char *slash = strrchr(slave_rel, '/');
    char dir_part[MAX_PATH_LEN];
    dir_part[0] = '\0';
    if (slash) {
        snprintf(dir_part, sizeof(dir_part), "%.*s", (int)(slash - slave_rel), slave_rel);
        snprintf(slave_file, sizeof(slave_file), "%s", slash + 1);
    } else {
        snprintf(slave_file, sizeof(slave_file), "%s", slave_rel);
    }
    snprintf(amiga_dir, sizeof(amiga_dir), "%s%s", volume, dir_part);

    char args[WHD_OPTIONS_MAX + 16];
    if (extra_args && extra_args[0])
        snprintf(args, sizeof(args), "%s", extra_args);
    else if (game_options[0])
        snprintf(args, sizeof(args), "PRELOAD %s", game_options);
    else
        snprintf(args, sizeof(args), "PRELOAD");
    for (char *p = args; *p; p++)
        if (*p == '\n' || *p == '\r')
            *p = ' ';

    char launch[MAX_PATH_LEN * 3];
    snprintf(launch, sizeof(launch), WHD_MARKER " (rewritten for every start)\nCD ");
    append_quoted(launch, sizeof(launch), amiga_dir);
    strncat(launch, "\nC:WHDLoad ", sizeof(launch) - strlen(launch) - 1);
    append_quoted(launch, sizeof(launch), slave_file);
    strncat(launch, " ", sizeof(launch) - strlen(launch) - 1);
    strncat(launch, args, sizeof(launch) - strlen(launch) - 1);
    strncat(launch, "\n", sizeof(launch) - strlen(launch) - 1);

    /* S/Startup-Sequence. A real Workbench startup sequence (it runs SetPatch) found there is kept as
       Startup-Sequence.orig and gets the launch lines before its EndCLI; otherwise a minimal one is written. */
    char startup[MAX_PATH_LEN], backup[MAX_PATH_LEN];
    snprintf(startup, sizeof(startup), "%s/S/Startup-Sequence", root);
    snprintf(backup, sizeof(backup), "%s/S/Startup-Sequence.orig", root);

    char *current = read_text_file(startup, 60000);
    if (current && !strstr(current, WHD_MARKER))
        write_text_file(backup, current);                   /* the user's own file (ours always has the marker): keep it */
    free(current);
    char *original = read_text_file(backup, 60000);

    size_t cap = (original ? strlen(original) : 0) + strlen(launch) + 256;
    char *text = (char *)calloc(1, cap);
    if (!text) {
        free(original);
        set_err(err, err_size, "Out of memory");
        return 0;
    }
    if (original && strstr(original, "SetPatch")) {
        char *endcli = find_endcli(original);
        size_t prefix = endcli ? (size_t)(endcli - original) : strlen(original);
        memcpy(text, original, prefix);
        strcat(text, launch);
        if (endcli)
            strcat(text, endcli);
    } else {
        snprintf(text, cap, "%s", launch);
    }
    free(original);

    int ok = write_text_file(startup, text);
    free(text);
    if (!ok) {
        set_err(err, err_size, "Cannot write %s", startup);
        return 0;
    }
    if (info)
        snprintf(info->hdf_path, sizeof(info->hdf_path), "%s", hdf_path);
    WHD_LOG("whdload: launch %s: CD \"%s\", slave %s, args '%s'", game, amiga_dir, slave_file, args);
    return 1;
}
