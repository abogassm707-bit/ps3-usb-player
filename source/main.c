/* USB File Manager - PS3 (PSL1GHT) - Phase 2: file browser + file operations + image viewer (JPG/PNG) + type filter
 * UNTESTED on real hardware. See README. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <malloc.h>
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#include <sys/stat.h>
#include <ppu-types.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include <rsx/rsx.h>
#include <io/pad.h>
#include <sys/file.h>
#include <setjmp.h>
#include <jpeglib.h>
#include <png.h>
#include "font8x8.h"

#define CB_SIZE   0x100000
#define HOST_SIZE (32*1024*1024)
#define MAXE 2048
#define IOBUF (512*1024)

#define BG    0x0B0B0F
#define PANEL 0x1E1E24
#define BLUE  0x1E6FE8
#define WHITE 0xFFFFFF
#define GRAY  0xA0A0A8
#define RED   0xE04040

/* ---------- video ---------- */
static gcmContextData *ctx;
static u32 *buf[2], *shadow;
static u32 off[2];
static int cb = 0, W, H;

static void logmsg(const char *f, ...) {
    static const char *paths[2] = { "/dev_usb000/usbfm_log.txt", "/dev_hdd0/tmp/usbfm_log.txt" };
    for (int i = 0; i < 2; i++) {
        FILE *fp = fopen(paths[i], "a");
        if (!fp) continue;
        va_list a; va_start(a, f); vfprintf(fp, f, a); va_end(a);
        fputc('\n', fp); fclose(fp);
    }
}

static int init_video(void) {
    int r;
    logmsg("== USB File Manager start ==");
    void *host = memalign(1024 * 1024, HOST_SIZE);
    logmsg("host=%p", host);
    if (!host) return -1;
    r = rsxInit(&ctx, CB_SIZE, HOST_SIZE, host);
    logmsg("rsxInit=%d ctx=%p", r, (void *)ctx);
    if (!ctx) return -2;
    videoState vs; memset(&vs, 0, sizeof vs);
    r = videoGetState(0, 0, &vs);
    logmsg("videoGetState=%d state=%d res=%d aspect=%d", r, (int)vs.state, (int)vs.displayMode.resolution, (int)vs.displayMode.aspect);
    videoResolution vr; memset(&vr, 0, sizeof vr);
    r = videoGetResolution(vs.displayMode.resolution, &vr);
    logmsg("videoGetResolution=%d %dx%d", r, (int)vr.width, (int)vr.height);
    if (r != 0 || vr.width < 100 || vr.height < 100) return -3;
    W = vr.width; H = vr.height;
    videoConfiguration vc; memset(&vc, 0, sizeof vc);
    vc.resolution = vs.displayMode.resolution;
    vc.format = VIDEO_BUFFER_FORMAT_XRGB;
    vc.pitch = W * 4;
    vc.aspect = vs.displayMode.aspect;
    r = videoConfigure(0, &vc, NULL, 0);
    logmsg("videoConfigure=%d", r);
    r = videoGetState(0, 0, &vs);
    logmsg("videoGetState(after)=%d state=%d", r, (int)vs.state);
    gcmSetFlipMode(GCM_FLIP_VSYNC);
    for (int i = 0; i < 2; i++) {
        buf[i] = (u32 *)rsxMemalign(64, W * H * 4);
        logmsg("buf[%d]=%p", i, (void *)buf[i]);
        if (!buf[i]) return -4;
        r = gcmAddressToOffset(buf[i], &off[i]);
        logmsg("gcmAddressToOffset=%d off=%u", r, (unsigned)off[i]);
        r = gcmSetDisplayBuffer(i, off[i], W * 4, W, H);
        logmsg("gcmSetDisplayBuffer=%d", r);
    }
    gcmResetFlipStatus();
    shadow = (u32 *)malloc((size_t)W * H * 4);
    logmsg("shadow=%p", (void *)shadow);
    if (!shadow) return -5;
    logmsg("video init OK");
    return 0;
}

static int first_flip = 1, present_n = 0;
static void present(void) {
    if (!first_flip) {
        int t = 0;
        while (gcmGetFlipStatus() != 0 && t < 5000) { usleep(200); t++; }
        if (t >= 5000) logmsg("flip wait TIMEOUT");
    }
    first_flip = 0;
    gcmResetFlipStatus();
    memcpy(buf[cb], shadow, (size_t)W * H * 4);
    gcmSetFlip(ctx, cb);
    rsxFlushBuffer(ctx);
    gcmSetWaitFlip(ctx);
    cb ^= 1;
    if (present_n < 3) logmsg("present #%d done", present_n);
    present_n++;
}

/* ---------- drawing ---------- */
static void rect(int x, int y, int w, int h, u32 c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    for (int j = 0; j < h; j++) {
        u32 *p = shadow + (size_t)(y + j) * W + x;
        for (int i = 0; i < w; i++) p[i] = c;
    }
}

static void glyph(int x, int y, int ch, u32 c, int s) {
    if (ch < 32 || ch > 126) ch = '?';
    const unsigned char *g = font8x8[ch - 32];
    for (int r = 0; r < 8; r++)
        for (int b = 0; b < 8; b++)
            if (g[r] & (1 << b)) rect(x + b * s, y + r * s, s, s, c);
}

/* maxcols <= 0: unlimited. UTF-8 multi-byte chars are drawn as one '?' */
static void text(int x, int y, const char *t, u32 c, int s, int maxcols) {
    int n = 0;
    for (; *t; t++) {
        unsigned char u = (unsigned char)*t;
        if (u >= 0x80 && u < 0xC0) continue;
        if (maxcols > 0 && n >= maxcols) break;
        glyph(x + n * 8 * s, y, u >= 0x80 ? '?' : u, c, s);
        n++;
    }
}

/* ---------- state ---------- */
typedef struct { char name[256]; char path[512]; int dir; u64 size; long mt; int sel; } Ent;
static Ent ents[MAXE];
static int nent, cur, scroll_, in_root = 1, sortmode = 0, dirty = 1;
static char cwd[512];
static const char *sortname[] = { "Name", "Size", "Date" };
static char tg[256][512], clip[256][512];
static int nt, nclip, clipmove;
enum { P_NONE, P_MENU, P_MSG, P_DEL };
static int pop = P_NONE, mcur;
static char msgtext[300], errbuf[200];
static u8 *iobuf;
static u64 done_b, total_b;
static int cancel_op;

static void msg(const char *f, ...) {
    va_list a; va_start(a, f); vsnprintf(msgtext, sizeof msgtext, f, a); va_end(a);
    pop = P_MSG; dirty = 1;
}
static void err(const char *s) { snprintf(errbuf, sizeof errbuf, "%s", s); }

static void fmt_size(u64 v, char *o) {
    if (v >= (1ULL << 30)) sprintf(o, "%.2f GB", (double)v / (1ULL << 30));
    else if (v >= (1ULL << 20)) sprintf(o, "%.1f MB", (double)v / (1ULL << 20));
    else if (v >= 1024) sprintf(o, "%.1f KB", (double)v / 1024);
    else sprintf(o, "%u B", (unsigned)v);
}


/* ---------- file types ---------- */
static const char *const IMG_EXT[] = { ".jpg", ".jpeg", ".png", NULL };
static const char *const VID_EXT[] = { ".mp4", ".mkv", ".avi", ".mpg", ".mpeg", ".m4v", ".mov", ".wmv", ".ts", ".m2ts", ".vob", NULL };
static const char *const AUD_EXT[] = { ".mp3", ".aac", ".m4a", ".wav", ".ogg", ".flac", ".wma", ".at3", NULL };
static const char *const *const FILTER_EXT[] = { NULL, IMG_EXT, VID_EXT, AUD_EXT };
static const char *filtername[] = { "All", "Images", "Video", "Audio" };
static int filter = 0;
static int ext_in(const char *n, const char *const *L) {
    const char *d = strrchr(n, '.');
    if (!d || !L) return 0;
    for (; *L; L++) if (!strcasecmp(d, *L)) return 1;
    return 0;
}

/* ---------- pad ---------- */
enum { B_UP = 1, B_DN = 2, B_LF = 4, B_RT = 8, B_X = 16, B_O = 32, B_SQ = 64,
       B_TR = 128, B_ST = 256, B_L1 = 512, B_R1 = 1024 };
static u32 read_pad(void) {
    padInfo i; padData d; u32 m = 0;
    ioPadGetInfo(&i);
    if (!i.status[0]) return 0;
    ioPadGetData(0, &d);
    if (d.BTN_UP) m |= B_UP;       if (d.BTN_DOWN) m |= B_DN;
    if (d.BTN_LEFT) m |= B_LF;     if (d.BTN_RIGHT) m |= B_RT;
    if (d.BTN_CROSS) m |= B_X;     if (d.BTN_CIRCLE) m |= B_O;
    if (d.BTN_SQUARE) m |= B_SQ;   if (d.BTN_TRIANGLE) m |= B_TR;
    if (d.BTN_START) m |= B_ST;    if (d.BTN_L1) m |= B_L1;
    if (d.BTN_R1) m |= B_R1;
    return m;
}

/* ---------- file system helpers ---------- */
static u64 get_free(const char *p) {
    u32 bs; u64 fb;
    if (sysFsGetFreeSize(p, &bs, &fb) == 0) return (u64)bs * fb;
    return 0;
}
static void dev_of(const char *p, char *o) {
    const char *s = strchr(p + 1, '/');
    size_t n = s ? (size_t)(s - p) : strlen(p);
    if (n > 63) n = 63;
    memcpy(o, p, n); o[n] = 0;
}
static int is_dot(const char *n) { return !strcmp(n, ".") || !strcmp(n, ".."); }

static int cmp(const void *a, const void *b) {
    const Ent *x = a, *y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
    if (sortmode == 1 && x->size != y->size) return x->size < y->size ? 1 : -1;
    if (sortmode == 2 && x->mt != y->mt) return x->mt < y->mt ? 1 : -1;
    return strcasecmp(x->name, y->name);
}

static const char *devs[] = { "/dev_hdd0", "/dev_usb000", "/dev_usb001", "/dev_usb002",
    "/dev_usb003", "/dev_usb004", "/dev_usb005", "/dev_usb006", "/dev_usb007" };

static void scan_root(void) {
    int old = nent;
    nent = 0; in_root = 1; cwd[0] = 0;
    for (int i = 0; i < 9; i++) {
        DIR *d = opendir(devs[i]);
        if (!d) continue;
        closedir(d);
        Ent *e = &ents[nent++];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, i == 0 ? "Internal HDD (%s)" : "USB Storage (%s)", devs[i]);
        snprintf(e->path, sizeof e->path, "%s", devs[i]);
        e->dir = 1; e->size = get_free(devs[i]);
    }
    if (cur >= nent) cur = nent ? nent - 1 : 0;
    if (old != nent) dirty = 1;
}

static void load_dir(void) {
    nent = 0; cur = 0; scroll_ = 0; in_root = 0;
    DIR *d = opendir(cwd);
    if (!d) { scan_root(); msg("Cannot open folder. Device disconnected or unsupported file system."); return; }
    struct dirent *de;
    while ((de = readdir(d)) && nent < MAXE) {
        if (is_dot(de->d_name)) continue;
        Ent *e = &ents[nent];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", de->d_name);
        snprintf(e->path, sizeof e->path, "%s/%s", cwd, de->d_name);
        struct stat st;
        if (stat(e->path, &st) == 0) {
            e->dir = S_ISDIR(st.st_mode); e->size = st.st_size; e->mt = (long)st.st_mtime;
        }
        if (!e->dir && filter && !ext_in(e->name, FILTER_EXT[filter])) continue;
        nent++;
    }
    closedir(d);
    qsort(ents, nent, sizeof(Ent), cmp);
    dirty = 1;
}

static void enter(const char *p) { snprintf(cwd, sizeof cwd, "%s", p); load_dir(); }
static void go_up(void) {
    if (!strchr(cwd + 1, '/')) { scan_root(); cur = 0; scroll_ = 0; dirty = 1; return; }
    char *s = strrchr(cwd, '/'); *s = 0; load_dir();
}

/* ---------- operations ---------- */
static void progress(const char *what) {
    static int tick;
    if (++tick % 4) return;
    if (read_pad() & B_O) cancel_op = 1;
    char a[32], b[32], l[300];
    fmt_size(done_b, a); fmt_size(total_b, b);
    int pct = total_b ? (int)(done_b * 100 / total_b) : 0;
    snprintf(l, sizeof l, "%s", what);
    int sc = H >= 720 ? 2 : 1, bw = W / 2, bx = (W - bw) / 2, by = H / 2 - 30 * sc;
    rect(bx - 10, by - 10, bw + 20, 80 * sc, PANEL);
    text(bx, by, "Working... (O = cancel)", WHITE, sc, 0);
    text(bx, by + 12 * sc, l, GRAY, sc, bw / (8 * sc));
    rect(bx, by + 28 * sc, bw, 10 * sc, BG);
    rect(bx, by + 28 * sc, bw * pct / 100, 10 * sc, BLUE);
    char t[80]; snprintf(t, sizeof t, "%d%%  %s / %s", pct, a, b);
    text(bx, by + 42 * sc, t, WHITE, sc, 0);
    present();
}

static u64 tree_size(const char *p) {
    struct stat st;
    if (stat(p, &st)) return 0;
    if (!S_ISDIR(st.st_mode)) return st.st_size;
    u64 t = 0; DIR *d = opendir(p); if (!d) return 0;
    struct dirent *e; char c[512];
    while ((e = readdir(d))) {
        if (is_dot(e->d_name)) continue;
        snprintf(c, sizeof c, "%s/%s", p, e->d_name);
        t += tree_size(c);
    }
    closedir(d);
    return t;
}

static int copy_file(const char *s, const char *d) {
    struct stat fst;
    if (!strncmp(d, "/dev_usb", 8) && stat(s, &fst) == 0 && (u64)fst.st_size > 0xFFFFFFFFULL) {
        err("File is over 4 GB: FAT32 cannot store it"); return -1;
    }
    FILE *in = fopen(s, "rb");
    if (!in) { err("Cannot read source file"); return -1; }
    FILE *out = fopen(d, "wb");
    if (!out) { fclose(in); err("Cannot write (read-only or unsupported file system)"); return -1; }
    size_t n; int rc = 0;
    while ((n = fread(iobuf, 1, IOBUF, in)) > 0) {
        if (fwrite(iobuf, 1, n, out) != n) { err("Write failed: disk full or device disconnected"); rc = -1; break; }
        done_b += n;
        progress(s);
        if (cancel_op) { err("Cancelled"); rc = -1; break; }
    }
    if (!rc && ferror(in)) { err("Read failed or device disconnected"); rc = -1; }
    fclose(in);
    if (fclose(out) != 0 && !rc) { err("Close failed"); rc = -1; }
    if (rc) remove(d);
    return rc;
}

static int copy_tree(const char *s, const char *d) {
    struct stat st;
    if (stat(s, &st)) { err("Cannot read source"); return -1; }
    if (!S_ISDIR(st.st_mode)) return copy_file(s, d);
    if (mkdir(d, 0777)) { err("Cannot create folder at destination"); return -1; }
    DIR *dir = opendir(s);
    if (!dir) { err("Cannot open source folder"); return -1; }
    struct dirent *e; char c1[512], c2[512]; int rc = 0;
    while (!rc && (e = readdir(dir))) {
        if (is_dot(e->d_name)) continue;
        snprintf(c1, sizeof c1, "%s/%s", s, e->d_name);
        snprintf(c2, sizeof c2, "%s/%s", d, e->d_name);
        rc = copy_tree(c1, c2);
    }
    closedir(dir);
    return rc;
}

static int del_tree(const char *p) {
    struct stat st;
    if (stat(p, &st)) { err("Cannot access item"); return -1; }
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(p);
        if (!d) { err("Cannot open folder"); return -1; }
        struct dirent *e; char c[512]; int rc = 0;
        while (!rc && (e = readdir(d))) {
            if (is_dot(e->d_name)) continue;
            snprintf(c, sizeof c, "%s/%s", p, e->d_name);
            rc = del_tree(c);
        }
        closedir(d);
        if (rc) return rc;
        if (rmdir(p)) { err("Cannot delete folder (read-only?)"); return -1; }
        return 0;
    }
    if (remove(p)) { err("Cannot delete file (read-only?)"); return -1; }
    return 0;
}

static void unique(char *p) {
    struct stat st;
    if (stat(p, &st)) return;
    char b[512], e[64] = ""; snprintf(b, sizeof b, "%s", p);
    char *dot = strrchr(b, '.'), *sl = strrchr(b, '/');
    if (dot && sl && dot > sl) { snprintf(e, sizeof e, "%s", dot); *dot = 0; }
    for (int i = 1; i < 1000; i++) {
        snprintf(p, 512, "%s_%d%s", b, i, e);
        if (stat(p, &st)) return;
    }
}

static int gather(void) {
    nt = 0;
    for (int i = 0; i < nent && nt < 256; i++)
        if (ents[i].sel) snprintf(tg[nt++], 512, "%s", ents[i].path);
    if (!nt && nent) snprintf(tg[nt++], 512, "%s", ents[cur].path);
    return nt;
}

static void do_paste(void) {
    if (!nclip) { msg("Clipboard is empty. Use Copy or Cut first."); return; }
    char dv[64], sv[64];
    dev_of(cwd, dv);
    u64 need = 0;
    for (int i = 0; i < nclip; i++) {
        dev_of(clip[i], sv);
        if (!clipmove || strcmp(sv, dv)) need += tree_size(clip[i]);
    }
    u64 fr = get_free(dv);
    if (need && fr && need > fr) {
        char a[32], b[32]; fmt_size(need, a); fmt_size(fr, b);
        msg("Not enough space. Needed %s, free %s.", a, b);
        return;
    }
    errbuf[0] = 0; done_b = 0; total_b = need; cancel_op = 0;
    for (int i = 0; i < nclip && !errbuf[0]; i++) {
        const char *base = strrchr(clip[i], '/') + 1;
        char dst[512];
        snprintf(dst, sizeof dst, "%s/%s", cwd, base);
        size_t l = strlen(clip[i]);
        if (!strncmp(dst, clip[i], l) && (dst[l] == '/' || dst[l] == 0) && strcmp(dst, clip[i])) {
            err("Cannot copy a folder into itself"); break;
        }
        unique(dst);
        dev_of(clip[i], sv);
        if (clipmove && !strcmp(sv, dv)) {
            if (rename(clip[i], dst)) err("Move failed");
        } else {
            if (copy_tree(clip[i], dst) == 0 && clipmove) del_tree(clip[i]);
        }
    }
    if (clipmove && !errbuf[0]) nclip = 0;
    load_dir();
    if (errbuf[0]) msg("Error: %s", errbuf); else msg("Done.");
}

static void do_delete(void) {
    errbuf[0] = 0;
    for (int i = 0; i < nt && !errbuf[0]; i++) del_tree(tg[i]);
    load_dir();
    if (errbuf[0]) msg("Error: %s", errbuf); else msg("Deleted.");
}

enum { M_COPY, M_CUT, M_PASTE, M_DEL, M_MKDIR, M_SORT, M_FILTER, M_ALL, M_NONE, M_REFRESH, M_COUNT };
static char sortlabel[40], filterlabel[40];
static const char *mlabel(int i) {
    static const char *l[] = { "Copy", "Cut (move)", "Paste here", "Delete", "New folder", "", "", "Select all",
                               "Deselect all", "Refresh" };
    if (i == M_SORT) { snprintf(sortlabel, sizeof sortlabel, "Sort by: %s", sortname[sortmode]); return sortlabel; }
    if (i == M_FILTER) { snprintf(filterlabel, sizeof filterlabel, "Show: %s", filtername[filter]); return filterlabel; }
    return l[i];
}

static void run_menu(int i) {
    pop = P_NONE; dirty = 1;
    switch (i) {
    case M_COPY: case M_CUT:
        if (!gather()) break;
        for (int k = 0; k < nt; k++) snprintf(clip[k], 512, "%s", tg[k]);
        nclip = nt; clipmove = (i == M_CUT);
        msg("%d item(s) in clipboard (%s).", nclip, clipmove ? "move" : "copy");
        break;
    case M_PASTE: do_paste(); break;
    case M_DEL: if (gather()) pop = P_DEL; break;
    case M_MKDIR: {
        char p[512]; snprintf(p, sizeof p, "%s/New Folder", cwd); unique(p);
        if (mkdir(p, 0777)) msg("Cannot create folder (read-only file system?)");
        else load_dir();
        break; }
    case M_SORT: sortmode = (sortmode + 1) % 3; qsort(ents, nent, sizeof(Ent), cmp); break;
    case M_FILTER: filter = (filter + 1) % 4; load_dir(); break;
    case M_ALL: for (int k = 0; k < nent; k++) ents[k].sel = 1; break;
    case M_NONE: for (int k = 0; k < nent; k++) ents[k].sel = 0; break;
    case M_REFRESH: load_dir(); break;
    }
}

/* ---------- render ---------- */
static void box(int w, int h, int *bx, int *by) {
    *bx = (W - w) / 2; *by = (H - h) / 2;
    rect(*bx - 4, *by - 4, w + 8, h + 8, BLUE);
    rect(*bx, *by, w, h, PANEL);
}

static void render(void) {
    int sc = H >= 720 ? 2 : 1, cw = 8 * sc, rh = 12 * sc + 8, hh = 28 * sc, ft = 22 * sc, m = 12 * sc;
    rect(0, 0, W, H, BG);
    rect(0, 0, W, hh, PANEL); rect(0, hh - 2, W, 2, BLUE);
    int ty = (hh - 8 * sc) / 2;
    text(m, ty, "USB File Manager", BLUE, sc, 0);
    text(m + 18 * cw, ty, in_root ? "Storage devices" : cwd, WHITE, sc, (W - 2 * m) / cw - 18);

    int top = hh + m, rows = (H - top - ft - m) / rh;
    if (cur < scroll_) scroll_ = cur;
    if (cur >= scroll_ + rows) scroll_ = cur - rows + 1;
    if (nent == 0) text(m, top, in_root ? "No storage found. Connect a USB drive, then press START." : "(empty folder)", GRAY, sc, 0);
    int namecols = (W - 2 * m) / cw - 28;
    for (int i = 0; i < rows && scroll_ + i < nent; i++) {
        Ent *e = &ents[scroll_ + i];
        int y = top + i * rh;
        if (scroll_ + i == cur) rect(m / 2, y - 3, W - m, rh, BLUE);
        char pre[16];
        snprintf(pre, sizeof pre, "%s%s ", e->sel ? "[x]" : "   ", e->dir ? "[D]" : "   ");
        text(m, y, pre, e->sel ? 0xFFD040 : GRAY, sc, 0);
        text(m + 8 * cw, y, e->name, WHITE, sc, namecols - 8);
        char sz[48] = "";
        if (in_root) { char t[32]; fmt_size(e->size, t); snprintf(sz, sizeof sz, "%s free", t); }
        else if (e->dir) snprintf(sz, sizeof sz, "<DIR>");
        else fmt_size(e->size, sz);
        text(W - m - 26 * cw, y, sz, WHITE, sc, 12);
        if (!in_root && e->mt) {
            time_t t = e->mt; struct tm *tm = gmtime(&t);
            if (tm) { char d[16]; snprintf(d, sizeof d, "%04d-%02d-%02d", tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday);
                      text(W - m - 11 * cw, y, d, GRAY, sc, 0); }
        }
    }
    rect(0, H - ft, W, ft, PANEL);
    char st[200];
    snprintf(st, sizeof st, in_root ? "X:Open  START:Rescan" :
        "X:Open O:Back SQ:Select TRI:Menu L1/R1:Page START:Devices   [%d/%d] Sort:%s Show:%s Clip:%d",
        nent ? cur + 1 : 0, nent, sortname[sortmode], filtername[filter], nclip);
    text(m, H - ft + (ft - 8 * sc) / 2, st, GRAY, sc, (W - 2 * m) / cw);

    int bx, by;
    if (pop == P_MENU) {
        box(28 * cw, (M_COUNT + 2) * rh, &bx, &by);
        text(bx + cw, by + 4, "Options", BLUE, sc, 0);
        for (int i = 0; i < M_COUNT; i++) {
            int y = by + (i + 1) * rh + 4;
            if (i == mcur) rect(bx + 2, y - 3, 28 * cw - 4, rh, BLUE);
            text(bx + cw, y, mlabel(i), WHITE, sc, 26);
        }
    } else if (pop == P_MSG) {
        int cols = (int)strlen(msgtext) + 4; if (cols > (W - 40) / cw) cols = (W - 40) / cw;
        box(cols * cw, 4 * rh, &bx, &by);
        text(bx + cw, by + rh / 2, msgtext, WHITE, sc, cols - 2);
        text(bx + cw, by + 2 * rh + 8, "Press X to close", GRAY, sc, 0);
    } else if (pop == P_DEL) {
        box(40 * cw, 4 * rh, &bx, &by);
        char t[80]; snprintf(t, sizeof t, "Delete %d item(s)? This cannot be undone.", nt);
        text(bx + cw, by + rh / 2, t, RED, sc, 38);
        text(bx + cw, by + 2 * rh + 8, "X: Yes, delete     O: No", WHITE, sc, 0);
    }
}

/* ---------- image viewer ---------- */
static u32 *vimg;
static int vw, vh, viewer, vzoom, panx, pany, vcenter;

struct jerr { struct jpeg_error_mgr pub; jmp_buf jb; };
static void jerr_exit(j_common_ptr c) { longjmp(((struct jerr *)c->err)->jb, 1); }

static u32 *load_jpeg(const char *p, int *ow, int *oh) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    struct jpeg_decompress_struct ci;
    struct jerr je;
    u32 *volatile out = NULL;
    unsigned char *volatile row = NULL;
    ci.err = jpeg_std_error(&je.pub);
    je.pub.error_exit = jerr_exit;
    if (setjmp(je.jb)) {
        jpeg_destroy_decompress(&ci); fclose(f);
        free(out); free(row);
        return NULL;
    }
    jpeg_create_decompress(&ci);
    jpeg_stdio_src(&ci, f);
    jpeg_read_header(&ci, TRUE);
    ci.out_color_space = JCS_RGB;
    int sd = 1;
    while (sd < 8 && (ci.image_width / sd > 2400 || ci.image_height / sd > 2400)) sd *= 2;
    ci.scale_num = 1; ci.scale_denom = sd;
    jpeg_start_decompress(&ci);
    int w = ci.output_width, h = ci.output_height;
    out = (u32 *)malloc((size_t)w * h * 4);
    row = (unsigned char *)malloc((size_t)w * 3);
    if (!out || !row) longjmp(je.jb, 1);
    while ((int)ci.output_scanline < h) {
        unsigned char *rp = row;
        int y = ci.output_scanline;
        jpeg_read_scanlines(&ci, &rp, 1);
        u32 *d = out + (size_t)y * w;
        for (int i = 0; i < w; i++) d[i] = ((u32)row[3 * i] << 16) | ((u32)row[3 * i + 1] << 8) | row[3 * i + 2];
    }
    jpeg_finish_decompress(&ci);
    jpeg_destroy_decompress(&ci);
    fclose(f); free(row);
    *ow = w; *oh = h;
    return out;
}

static u32 *load_png(const char *p, int *ow, int *oh) {
    /* classic libpng API: works with libpng 1.2 / 1.5 / 1.6 */
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    unsigned char sig[8];
    if (fread(sig, 1, 8, f) != 8 || png_sig_cmp(sig, 0, 8)) { fclose(f); return NULL; }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    if (!png || !info) { if (png) png_destroy_read_struct(&png, NULL, NULL); fclose(f); return NULL; }
    u32 *volatile out = NULL;
    png_bytep *volatile rows = NULL;
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(f); free(out); free(rows);
        return NULL;
    }
    png_init_io(png, f);
    png_set_sig_bytes(png, 8);
    png_read_info(png, info);
    png_uint_32 w = 0, h = 0;
    int depth = 0, ctype = 0;
    png_get_IHDR(png, info, &w, &h, &depth, &ctype, NULL, NULL, NULL);
    if (w == 0 || h == 0 || (u64)w * h > 12000000ULL) longjmp(png_jmpbuf(png), 1);
    if (depth == 16) png_set_strip_16(png);
    if (ctype == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (ctype == PNG_COLOR_TYPE_GRAY && depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (ctype == PNG_COLOR_TYPE_GRAY || ctype == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    png_set_filler(png, 0xFF, PNG_FILLER_AFTER);   /* output bytes: R G B A */
    png_set_interlace_handling(png);
    png_read_update_info(png, info);
    out = (u32 *)malloc((size_t)w * h * 4);
    rows = (png_bytep *)malloc(sizeof(png_bytep) * h);
    if (!out || !rows) longjmp(png_jmpbuf(png), 1);
    for (png_uint_32 y = 0; y < h; y++) rows[y] = (png_bytep)out + (size_t)y * w * 4;
    png_read_image(png, rows);
    png_destroy_read_struct(&png, &info, NULL);
    fclose(f); free(rows);
    unsigned char *bp = (unsigned char *)out;
    size_t n = (size_t)w * h;
    for (size_t i = 0; i < n; i++)
        out[i] = ((u32)bp[4 * i] << 16) | ((u32)bp[4 * i + 1] << 8) | bp[4 * i + 2];
    *ow = (int)w; *oh = (int)h;
    return out;
}

static int open_image(int idx) {
    Ent *e = &ents[idx];
    rect(W / 2 - 150, H / 2 - 20, 300, 40, PANEL);
    text(W / 2 - 130, H / 2 - 8, "Loading image...", WHITE, 2, 0);
    present();
    u32 *im = NULL; int w = 0, h = 0;
    const char *d = strrchr(e->name, '.');
    if (d && !strcasecmp(d, ".png")) im = load_png(e->path, &w, &h);
    else im = load_jpeg(e->path, &w, &h);
    if (!im) { msg("Cannot open image (corrupt, unsupported or too large)"); return -1; }
    free(vimg);
    vimg = im; vw = w; vh = h; viewer = 1; vzoom = 0; vcenter = 1; cur = idx; dirty = 1;
    return 0;
}

static void step_image(int dir) {
    for (int j = cur + dir; j >= 0 && j < nent; j += dir)
        if (!ents[j].dir && ext_in(ents[j].name, IMG_EXT)) { if (open_image(j) != 0) { viewer = 0; free(vimg); vimg = NULL; } return; }
}

static void render_view(void) {
    rect(0, 0, W, H, 0x000000);
    float s = vzoom == 0 ? ((float)W / vw < (float)H / vh ? (float)W / vw : (float)H / vh) : (vzoom == 1 ? 1.0f : 2.0f);
    int dw = (int)(vw * s), dh = (int)(vh * s);
    if (vcenter) { panx = dw > W ? (dw - W) / 2 : 0; pany = dh > H ? (dh - H) / 2 : 0; vcenter = 0; }
    if (panx > dw - W) panx = dw - W;
    if (pany > dh - H) pany = dh - H;
    if (panx < 0) panx = 0;
    if (pany < 0) pany = 0;
    int ox = dw <= W ? (W - dw) / 2 : -panx, oy = dh <= H ? (H - dh) / 2 : -pany;
    int x0 = ox < 0 ? 0 : ox, x1 = ox + dw > W ? W : ox + dw;
    int y0 = oy < 0 ? 0 : oy, y1 = oy + dh > H ? H : oy + dh;
    long inv = (long)(65536.0f / s);
    for (int y = y0; y < y1; y++) {
        int sy = (int)(((long)(y - oy) * inv) >> 16);
        if (sy >= vh) sy = vh - 1;
        const u32 *srow = vimg + (size_t)sy * vw;
        u32 *drow = shadow + (size_t)y * W;
        for (int x = x0; x < x1; x++) {
            int sx = (int)(((long)(x - ox) * inv) >> 16);
            if (sx >= vw) sx = vw - 1;
            drow[x] = srow[sx];
        }
    }
    int sc = H >= 720 ? 2 : 1, cw = 8 * sc, bh = 20 * sc;
    rect(0, 0, W, bh, PANEL);
    char t[300], sz[32];
    fmt_size(ents[cur].size, sz);
    snprintf(t, sizeof t, "%s  %dx%d  %s  [%d%%]", ents[cur].name, vw, vh, sz, (int)(s * 100));
    text(8 * sc, (bh - 8 * sc) / 2, t, WHITE, sc, W / cw - 2);
    rect(0, H - bh, W, bh, PANEL);
    text(8 * sc, H - bh + (bh - 8 * sc) / 2, "O:Back  L1/R1:Prev/Next  X:Zoom  Arrows:Move", GRAY, sc, W / cw - 2);
}

static void view_press(u32 p) {
    dirty = 1;
    if (p & B_O) { viewer = 0; free(vimg); vimg = NULL; return; }
    if (p & B_L1) step_image(-1);
    else if (p & B_R1) step_image(1);
    else if (p & B_X) { vzoom = (vzoom + 1) % 3; vcenter = 1; }
    if (vzoom > 0) {
        if (p & B_UP) pany -= 120;
        if (p & B_DN) pany += 120;
        if (p & B_LF) panx -= 120;
        if (p & B_RT) panx += 120;
    }
}

/* ---------- input ---------- */
static int running = 1;
static void sys_cb(u64 status, u64 param, void *ud) {
    (void)param; (void)ud;
    if (status == SYSUTIL_EXIT_GAME) running = 0;
}

static void on_press(u32 p) {
    dirty = 1;
    if (viewer) { view_press(p); return; }
    if (pop == P_MSG) { if (p & (B_X | B_O)) pop = P_NONE; return; }
    if (pop == P_DEL) { if (p & B_X) { pop = P_NONE; do_delete(); } else if (p & B_O) pop = P_NONE; return; }
    if (pop == P_MENU) {
        if ((p & B_UP) && mcur > 0) mcur--;
        if ((p & B_DN) && mcur < M_COUNT - 1) mcur++;
        if (p & B_X) run_menu(mcur);
        if (p & (B_O | B_TR)) pop = P_NONE;
        return;
    }
    int page = 10;
    if ((p & B_UP) && cur > 0) cur--;
    if ((p & B_DN) && cur < nent - 1) cur++;
    if ((p & B_L1)) cur = cur - page < 0 ? 0 : cur - page;
    if ((p & B_R1)) cur = cur + page >= nent ? (nent ? nent - 1 : 0) : cur + page;
    if ((p & B_X) && nent) {
        Ent *e = &ents[cur];
        if (e->dir) enter(e->path);
        else if (ext_in(e->name, IMG_EXT)) open_image(cur);
        else { char s[32]; fmt_size(e->size, s); msg("%s  (%s)  - video/music players are not in this build yet", e->name, s); }
    }
    if ((p & B_O) && !in_root) go_up();
    if ((p & B_SQ) && !in_root && nent) { ents[cur].sel ^= 1; if (cur < nent - 1) cur++; }
    if ((p & B_TR) && !in_root) { pop = P_MENU; mcur = 0; }
    if (p & B_ST) { scan_root(); cur = 0; scroll_ = 0; }
}

int main(void) {
    iobuf = (u8 *)malloc(IOBUF);
    int vr_ = init_video();
    if (vr_ != 0) { logmsg("init_video FAILED: %d", vr_); return 1; }
    ioPadInit(7);
    logmsg("ioPadInit done, entering main loop");
    sysUtilRegisterCallback(0, sys_cb, NULL);
    scan_root();
    u32 prev = 0; int hold = 0, frame = 0;
    while (running) {
        sysUtilCheckCallback();
        u32 m = read_pad(), pr = m & ~prev;
        if (m & (B_UP | B_DN | B_LF | B_RT)) { hold++; if (hold > 20 && hold % 3 == 0) pr |= (m & (B_UP | B_DN | B_LF | B_RT)); } else hold = 0;
        prev = m;
        if (pr) on_press(pr);
        if (!viewer && in_root && pop == P_NONE && ++frame % 120 == 0) scan_root(); /* hot-plug refresh */
        if (dirty) { if (viewer) render_view(); else render(); present(); dirty = 0; }
        usleep(16000);
    }
    ioPadEnd();
    return 0;
}
 
