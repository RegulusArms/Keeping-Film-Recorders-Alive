/* lfrgui.c - Windows front end for lfrprint: a print queue for a Lasergraphics LFR film recorder.
 *
 * One window: recorder/film/quality settings at the top, the queue of images to expose in the
 * middle, the completed frames below, a log at the bottom. A worker thread exposes one queue
 * item at a time using the same protocol code as the command-line tool (lfr_proto.c).
 *
 * Win32 API only (no MFC), builds with mingw-w64 for Windows XP. */
#define _WIN32_WINNT 0x0501
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include "lfr_dev.h"
#include "lfr_proto.h"
#include "lfc.h"
#include "filmini.h"
#include "lut.h"
#include "image.h"
#include "label.h"
#include "cal.h"
#include "version.h"

#define APP_TITLE "KFRA Print Queue"
#define IDI_KFRA 101
#define MAX_QUEUE 512

/* ---------- control ids ---------- */
enum {
    ID_PORT = 1001, ID_TARGET, ID_DETECT, ID_RECORDER_TEXT,
    ID_FILMINI, ID_PRINTER, ID_FILM, ID_RES,
    ID_BAL_R, ID_BAL_G, ID_BAL_B, ID_GAMMA, ID_FIT, ID_ROTATE, ID_MIRROR, ID_COPIES, ID_DEFAULTS,
    ID_ADD, ID_REMOVE, ID_APPLY, ID_UP, ID_DOWN, ID_START, ID_STOP, ID_ABORT, ID_REQUEUE, ID_CLEARDONE,
    ID_QUEUE, ID_DONE, ID_LOG, ID_STATUS, ID_PREVIEW, ID_TRACE, ID_LABEL, ID_CAL,
    ID_CAL_NAME = 1101, ID_CAL_BASE, ID_CAL_STOPS, ID_CAL_EXP, ID_CAL_COL, ID_CAL_GAM, ID_CAL_IMAGE, ID_CAL_BROWSE, ID_CAL_CREATE,
    ID_CAL_PLAN, ID_CAL_GOOD, ID_CAL_NEWNAME, ID_CAL_MAKE, ID_CAL_RESULT, ID_CAL_CLOSE, ID_CAL_CENTER
};
#define WM_APP_PROGRESS (WM_APP + 1)   /* wParam = item id, lParam = pass<<16 | percent */
#define WM_APP_PHASE    (WM_APP + 2)   /* wParam = item id, lParam = char* (malloc'd) */
#define WM_APP_LOG      (WM_APP + 3)   /* lParam = char* (malloc'd) */
#define WM_APP_DONE     (WM_APP + 4)   /* wParam = item id, lParam = workitem* */

/* ---------- data ---------- */
typedef struct {
    int port, path, target, lun;
    int printer, film;             /* indexes into g_fi */
    char film_display[64], lfc_file[64];
    int res;                       /* 0..3 */
    int balance[3], gamma;
    int fit, rotate_auto, rotate_deg, mirror, copies;
    char label[96];                /* text burned into the bottom of the frame, empty = none */
} job_settings;

enum { ST_PENDING = 0, ST_RUNNING, ST_DONE, ST_FAILED, ST_CANCELLED };

typedef struct {
    int id;
    char path[MAX_PATH];
    job_settings s;
    int state;
    char status[128];
    SYSTEMTIME started, finished;
    DWORD duration_ms;
} queue_item;

typedef struct {               /* copy handed to the worker thread */
    int id;
    char path[MAX_PATH];
    job_settings s;
    char lfc_path[MAX_PATH];
    char trace_path[MAX_PATH];
    int result;                /* 0 ok, -1 failed, -2 cancelled */
    char message[256];
    DWORD duration_ms;
} workitem;

static HINSTANCE g_hinst;
static HWND g_main, g_queue, g_done, g_log, g_status, g_preview;
static HWND g_ctl[64];
static HFONT g_font, g_bold;
static filmini g_fi; static int g_fi_ok;
static char g_ini[MAX_PATH], g_filmini_path[MAX_PATH], g_exe_dir[MAX_PATH];
static queue_item g_items[MAX_QUEUE]; static int g_nitems, g_next_id = 1;
static queue_item g_doneitems[MAX_QUEUE]; static int g_ndone;
static int g_running = 0, g_stop_requested = 0; static volatile int g_abort = 0;
static int g_current_id = -1;
static HANDLE g_thread;
static int g_detected_model = 0;
static int g_trace_enabled = 0, g_label_enabled = 0;
static HWND g_cal; static HWND g_calctl[32];
static uint8_t *g_prev_bits; static int g_prev_w, g_prev_h; static char g_prev_text[256];
static lfc_file g_cur_lfc; static int g_cur_lfc_ok;

/* ---------- helpers ---------- */
static HWND C(int id) { return g_ctl[id - 1001]; }
static void set_text(int id, const char *s) { SetWindowTextA(C(id), s); }
static int get_int(int id, int def) { char b[64]; GetWindowTextA(C(id), b, sizeof b); return b[0] ? atoi(b) : def; }
static void set_int(int id, int v) { char b[32]; sprintf(b, "%d", v); SetWindowTextA(C(id), b); }

static void logf_(const char *fmt, ...) {
    char buf[1024], line[1100]; va_list ap; SYSTEMTIME t; int len;
    va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    GetLocalTime(&t);
    sprintf(line, "%02d:%02d:%02d  %s\r\n", t.wHour, t.wMinute, t.wSecond, buf);
    len = GetWindowTextLengthA(g_log);
    if (len > 200000) { SendMessageA(g_log, EM_SETSEL, 0, 50000); SendMessageA(g_log, EM_REPLACESEL, FALSE, (LPARAM)""); len = GetWindowTextLengthA(g_log); }
    SendMessageA(g_log, EM_SETSEL, len, len);
    SendMessageA(g_log, EM_REPLACESEL, FALSE, (LPARAM)line);
}
static void status(const char *s) { SendMessageA(g_status, SB_SETTEXTA, 0, (LPARAM)s); }

static const char *res_names[] = { "2K (2048 x 1365)", "4K (4096 x 2731)", "8K (8192 x 5461)", "16K (16384 x 10923)" };
static const char *fit_names[] = { "Fit (letterbox)", "Fill (crop)", "Stretch" };
static const char *rot_names[] = { "Auto", "0", "90", "180", "270" };

static void fmt_time(const SYSTEMTIME *t, char *out) { sprintf(out, "%02d:%02d:%02d", t->wHour, t->wMinute, t->wSecond); }
static void fmt_dur(DWORD ms, char *out) { sprintf(out, "%lu:%02lu", (unsigned long)(ms / 60000), (unsigned long)((ms / 1000) % 60)); }
static const char *basename_(const char *p) { const char *s = strrchr(p, '\\'); const char *s2 = strrchr(p, '/'); if (s2 > s) s = s2; return s ? s + 1 : p; }

/* ---------- settings <-> controls ---------- */
static void read_settings(job_settings *s) {
    memset(s, 0, sizeof *s);
    s->port = get_int(ID_PORT, 2); s->target = get_int(ID_TARGET, 4); s->path = 0; s->lun = 0;
    s->printer = (int)SendMessageA(C(ID_PRINTER), CB_GETCURSEL, 0, 0);
    s->film = (int)SendMessageA(C(ID_FILM), CB_GETCURSEL, 0, 0);
    if (g_fi_ok && s->printer >= 0 && s->printer < g_fi.nprinters && s->film >= 0 && s->film < g_fi.printer[s->printer].nfilms) {
        const filmini_film *f = &g_fi.printer[s->printer].film[s->film];
        strcpy(s->film_display, f->display); strcpy(s->lfc_file, f->file);
    }
    { int sel = (int)SendMessageA(C(ID_RES), CB_GETCURSEL, 0, 0); s->res = sel >= 0 ? (int)SendMessageA(C(ID_RES), CB_GETITEMDATA, sel, 0) : 1; }
    s->balance[0] = get_int(ID_BAL_R, 100); s->balance[1] = get_int(ID_BAL_G, 100); s->balance[2] = get_int(ID_BAL_B, 100);
    s->gamma = get_int(ID_GAMMA, 500);
    s->fit = (int)SendMessageA(C(ID_FIT), CB_GETCURSEL, 0, 0); if (s->fit < 0) s->fit = 0;
    { int r = (int)SendMessageA(C(ID_ROTATE), CB_GETCURSEL, 0, 0); s->rotate_auto = r <= 0; s->rotate_deg = r > 0 ? (r - 1) * 90 : 0; }
    s->mirror = SendMessageA(C(ID_MIRROR), BM_GETCHECK, 0, 0) == BST_CHECKED;
    s->copies = get_int(ID_COPIES, 1); if (s->copies < 1) s->copies = 1; if (s->copies > 99) s->copies = 99;
    s->label[0] = 0;   /* filled per image in add_item when 'Label frames' is on */
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int validate_settings(job_settings *s, char *why) {
    if (!s->lfc_file[0]) { strcpy(why, "No film selected. Load a film list and choose a film first."); return 0; }
    if (s->balance[0] < 25 || s->balance[0] > 400 || s->balance[1] < 25 || s->balance[1] > 400 || s->balance[2] < 25 || s->balance[2] > 400) { strcpy(why, "Balance values must be 25..400 (100 = film default)."); return 0; }
    if (s->gamma < 145 || s->gamma > 7000) { strcpy(why, "Gamma must be 145..7000 (500 = film default)."); return 0; }
    return 1;
}

static void fill_res_combo(void) {
    HWND h = C(ID_RES); int i, sel = -1, keep = -1, cur = (int)SendMessageA(h, CB_GETCURSEL, 0, 0);
    if (cur >= 0) keep = (int)SendMessageA(h, CB_GETITEMDATA, cur, 0);
    SendMessageA(h, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < 4; i++) {
        int idx;
        if (g_cur_lfc_ok && !lfc_find_res(&g_cur_lfc, i)) continue;
        idx = (int)SendMessageA(h, CB_ADDSTRING, 0, (LPARAM)res_names[i]); SendMessageA(h, CB_SETITEMDATA, idx, i);
        if (i == keep) sel = idx; if (sel < 0 && i == 1) sel = idx;
    }
    if (sel < 0) sel = 0;
    SendMessageA(h, CB_SETCURSEL, sel, 0);
}

static void film_changed(int reset_quality) {
    int p = (int)SendMessageA(C(ID_PRINTER), CB_GETCURSEL, 0, 0), f = (int)SendMessageA(C(ID_FILM), CB_GETCURSEL, 0, 0);
    g_cur_lfc_ok = 0;
    if (g_fi_ok && p >= 0 && f >= 0 && f < g_fi.printer[p].nfilms) {
        const filmini_film *fm = &g_fi.printer[p].film[f]; char full[MAX_PATH], err[128];
        snprintf(full, sizeof full, "%s\\%s", g_fi.dir, fm->file);
        if (lfc_load(full, &g_cur_lfc, err, sizeof err) == 0) g_cur_lfc_ok = 1; else logf_("film table %s: %s", fm->file, err);
        if (reset_quality) { set_int(ID_BAL_R, fm->balance[0]); set_int(ID_BAL_G, fm->balance[1]); set_int(ID_BAL_B, fm->balance[2]); set_int(ID_GAMMA, fm->gamma); }
        if (g_cur_lfc_ok) {
            char t[200]; snprintf(t, sizeof t, "%s  (%s, model %u, %d resolution%s)", fm->file, g_cur_lfc.desc, g_cur_lfc.hdr_model, g_cur_lfc.nrec, g_cur_lfc.nrec == 1 ? "" : "s");
            status(t);
            if (g_detected_model && g_cur_lfc.nrec && g_cur_lfc.rec[0].model != g_detected_model) logf_("WARNING: %s is for model %u but the recorder is model %d", fm->file, g_cur_lfc.rec[0].model, g_detected_model);
        }
    }
    fill_res_combo();
}

static void fill_film_combo(void) {
    int p = (int)SendMessageA(C(ID_PRINTER), CB_GETCURSEL, 0, 0), i;
    SendMessageA(C(ID_FILM), CB_RESETCONTENT, 0, 0);
    if (g_fi_ok && p >= 0) for (i = 0; i < g_fi.printer[p].nfilms; i++) SendMessageA(C(ID_FILM), CB_ADDSTRING, 0, (LPARAM)g_fi.printer[p].film[i].display);
    SendMessageA(C(ID_FILM), CB_SETCURSEL, 0, 0);
    film_changed(1);
}

static void load_filmini(const char *path) {
    char err[256]; int i;
    g_fi_ok = filmini_load(path, &g_fi, err, sizeof err) == 0;
    SendMessageA(C(ID_PRINTER), CB_RESETCONTENT, 0, 0);
    if (!g_fi_ok) { logf_("film.ini: %s", err); fill_film_combo(); return; }
    strcpy(g_filmini_path, path);
    for (i = 0; i < g_fi.nprinters; i++) {
        char t[100]; snprintf(t, sizeof t, "%s%s", g_fi.printer[i].name, g_fi.printer[i].model ? "" : " (tables missing)");
        SendMessageA(C(ID_PRINTER), CB_ADDSTRING, 0, (LPARAM)t);
    }
    { int sel = g_detected_model ? filmini_find_model(&g_fi, g_detected_model) : -1; if (sel < 0) sel = filmini_find_model(&g_fi, 1008); if (sel < 0) sel = 0; SendMessageA(C(ID_PRINTER), CB_SETCURSEL, sel, 0); }
    logf_("loaded %s: %d recorder types", path, g_fi.nprinters);
    fill_film_combo();
}

/* ---------- ini persistence ---------- */
static void save_ini(void) {
    job_settings s; char b[64]; read_settings(&s);
#define W(k, v) WritePrivateProfileStringA("settings", k, v, g_ini)
#define WI(k, v) (sprintf(b, "%d", (int)(v)), W(k, b))
    WI("port", s.port); WI("target", s.target); W("filmini", g_filmini_path); W("film", s.film_display);
    WI("res", s.res); WI("balR", s.balance[0]); WI("balG", s.balance[1]); WI("balB", s.balance[2]); WI("gamma", s.gamma);
    WI("fit", s.fit); WI("rotate", (int)SendMessageA(C(ID_ROTATE), CB_GETCURSEL, 0, 0)); WI("mirror", s.mirror); WI("copies", s.copies); WI("trace", g_trace_enabled); WI("label", g_label_enabled);
    { RECT r; if (GetWindowRect(g_main, &r) && !IsIconic(g_main)) { WI("x", r.left); WI("y", r.top); WI("w", r.right - r.left); WI("h", r.bottom - r.top); } }
#undef W
#undef WI
}
static void save_queue(void) {
    char path[MAX_PATH]; FILE *f; int i;
    snprintf(path, sizeof path, "%s\\lfrgui-queue.txt", g_exe_dir);
    f = fopen(path, "w"); if (!f) return;
    for (i = 0; i < g_nitems; i++) {
        const queue_item *q = &g_items[i]; if (q->state != ST_PENDING && q->state != ST_RUNNING) continue;
        fprintf(f, "%s|%s|%d|%d|%d|%d|%d|%d|%d|%d|%d|%s|%s\n", q->path, q->s.film_display, q->s.res, q->s.balance[0], q->s.balance[1], q->s.balance[2], q->s.gamma, q->s.fit, q->s.rotate_auto ? -1 : q->s.rotate_deg, q->s.mirror, q->s.copies, q->s.lfc_file, q->s.label);
    }
    fclose(f);
}

/* ---------- list views ---------- */
static void lv_set(HWND lv, int row, int col, const char *text) { LVITEMA it; memset(&it, 0, sizeof it); it.mask = LVIF_TEXT; it.iItem = row; it.iSubItem = col; it.pszText = (char *)text; SendMessageA(lv, LVM_SETITEMA, 0, (LPARAM)&it); }
static int lv_add(HWND lv, const char *text, LPARAM param) { LVITEMA it; memset(&it, 0, sizeof it); it.mask = LVIF_TEXT | LVIF_PARAM; it.iItem = 0x7fffffff; it.pszText = (char *)text; it.lParam = param; return (int)SendMessageA(lv, LVM_INSERTITEMA, 0, (LPARAM)&it); }
static void lv_col(HWND lv, int i, const char *name, int width) { LVCOLUMNA c; memset(&c, 0, sizeof c); c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM; c.pszText = (char *)name; c.cx = width; c.iSubItem = i; SendMessageA(lv, LVM_INSERTCOLUMNA, i, (LPARAM)&c); }

static void queue_row_update(int row) {
    const queue_item *q = &g_items[row]; char b[128];
    sprintf(b, "%d", row + 1); lv_set(g_queue, row, 0, b);
    lv_set(g_queue, row, 1, basename_(q->path));
    lv_set(g_queue, row, 2, q->s.film_display[0] ? q->s.film_display : "(none)");
    lv_set(g_queue, row, 3, lfc_res_name(q->s.res));
    sprintf(b, "%d/%d/%d", q->s.balance[0], q->s.balance[1], q->s.balance[2]); lv_set(g_queue, row, 4, b);
    sprintf(b, "%d", q->s.gamma); lv_set(g_queue, row, 5, b);
    sprintf(b, "%s%s", fit_names[q->s.fit], q->s.rotate_auto ? "" : " rot"); lv_set(g_queue, row, 6, b);
    sprintf(b, "%d", q->s.copies); lv_set(g_queue, row, 7, b);
    lv_set(g_queue, row, 8, q->status);
}
static void queue_rebuild(void) {
    int i; SendMessageA(g_queue, LVM_DELETEALLITEMS, 0, 0);
    for (i = 0; i < g_nitems; i++) { lv_add(g_queue, "", g_items[i].id); queue_row_update(i); }
}
static int queue_find(int id) { int i; for (i = 0; i < g_nitems; i++) if (g_items[i].id == id) return i; return -1; }

static void done_add(const queue_item *q) {
    char b[64], t[64]; int row;
    if (g_ndone >= MAX_QUEUE) { memmove(g_doneitems, g_doneitems + 1, sizeof(queue_item) * (MAX_QUEUE - 1)); g_ndone--; SendMessageA(g_done, LVM_DELETEITEM, 0, 0); }
    g_doneitems[g_ndone++] = *q;
    row = lv_add(g_done, basename_(q->path), q->id);
    lv_set(g_done, row, 1, q->s.film_display); lv_set(g_done, row, 2, lfc_res_name(q->s.res));
    sprintf(b, "%d/%d/%d g%d", q->s.balance[0], q->s.balance[1], q->s.balance[2], q->s.gamma); lv_set(g_done, row, 3, b);
    fmt_time(&q->finished, t); lv_set(g_done, row, 4, t);
    fmt_dur(q->duration_ms, b); lv_set(g_done, row, 5, b);
    lv_set(g_done, row, 6, q->status);
    SendMessageA(g_done, LVM_ENSUREVISIBLE, row, FALSE);
}

static void add_item(const char *path, const job_settings *s) {
    queue_item *q;
    if (g_nitems >= MAX_QUEUE) { logf_("queue is full"); return; }
    q = &g_items[g_nitems++]; memset(q, 0, sizeof *q);
    q->id = g_next_id++; strncpy(q->path, path, MAX_PATH - 1); q->s = *s; q->state = ST_PENDING; strcpy(q->status, "pending");
    if (g_label_enabled && !q->s.label[0]) { char film[64]; strcpy(film, s->film_display); snprintf(q->s.label, sizeof q->s.label, "%.40s  %s %s bal %d/%d/%d gamma %d", basename_(path), film, lfc_res_name(s->res), s->balance[0], s->balance[1], s->balance[2], s->gamma); }
    lv_add(g_queue, "", q->id); queue_row_update(g_nitems - 1);
}

static void load_queue(void) {
    char path[MAX_PATH], line[2048]; FILE *f; int n = 0;
    snprintf(path, sizeof path, "%s\\lfrgui-queue.txt", g_exe_dir);
    f = fopen(path, "r"); if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *fld[13]; int nf = 0; char *s = line; job_settings st; int rot, p, k;
        line[strcspn(line, "\r\n")] = 0;
        while (nf < 13) { fld[nf++] = s; s = strchr(s, '|'); if (!s) break; *s++ = 0; }
        if (nf < 11) continue;
        read_settings(&st);
        strncpy(st.film_display, fld[1], sizeof st.film_display - 1); st.lfc_file[0] = 0;
        if (g_fi_ok) for (p = 0; p < g_fi.nprinters && !st.lfc_file[0]; p++) for (k = 0; k < g_fi.printer[p].nfilms; k++)
            if (!strcmp(g_fi.printer[p].film[k].display, fld[1])) { strcpy(st.lfc_file, g_fi.printer[p].film[k].file); st.printer = p; st.film = k; break; }
        st.res = atoi(fld[2]); st.balance[0] = atoi(fld[3]); st.balance[1] = atoi(fld[4]); st.balance[2] = atoi(fld[5]); st.gamma = atoi(fld[6]); st.fit = clampi(atoi(fld[7]), 0, 2);
        rot = atoi(fld[8]); st.rotate_auto = rot < 0; st.rotate_deg = rot < 0 ? 0 : rot; st.mirror = atoi(fld[9]); st.copies = clampi(atoi(fld[10]), 1, 99);
        if (nf > 11 && fld[11][0]) strncpy(st.lfc_file, fld[11], sizeof st.lfc_file - 1);
        if (nf > 12) strncpy(st.label, fld[12], sizeof st.label - 1);
        add_item(fld[0], &st); n++;
    }
    fclose(f);
    if (n) logf_("restored %d queued image%s from the last session", n, n == 1 ? "" : "s");
}

/* ---------- preview ---------- */
static void preview_compute(const queue_item *q) {
    RECT r; int pw, ph, sw, sh; rgb_planes pl; char err[128]; int x, y;
    free(g_prev_bits); g_prev_bits = NULL; g_prev_text[0] = 0;
    if (!q) { InvalidateRect(g_preview, NULL, TRUE); return; }
    GetClientRect(g_preview, &r); pw = r.right - 4; ph = pw * 2 / 3; if (ph > r.bottom - 24) { ph = r.bottom - 24; pw = ph * 3 / 2; }
    if (pw < 30 || ph < 20) return;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    if (image_load_to_planes(q->path, pw, ph, q->s.fit, q->s.rotate_auto, q->s.rotate_deg, 1.0, &pl, &sw, &sh, err, sizeof err) < 0) {
        snprintf(g_prev_text, sizeof g_prev_text, "%s", err); InvalidateRect(g_preview, NULL, TRUE); return;
    }
    g_prev_w = pw; g_prev_h = ph; g_prev_bits = malloc((size_t)pw * ph * 4);
    for (y = 0; y < ph; y++) for (x = 0; x < pw; x++) {
        uint8_t *d = g_prev_bits + ((size_t)y * pw + x) * 4; size_t i = (size_t)y * pw + x;
        d[0] = pl.plane[2][i]; d[1] = pl.plane[1][i]; d[2] = pl.plane[0][i]; d[3] = 0;
    }
    planes_free(&pl);
    snprintf(g_prev_text, sizeof g_prev_text, "%s  %dx%d", basename_(q->path), sw, sh);
    InvalidateRect(g_preview, NULL, TRUE);
}
static LRESULT CALLBACK preview_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r);
        FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
        if (g_prev_bits) {
            BITMAPINFO bi; memset(&bi, 0, sizeof bi); bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = g_prev_w; bi.bmiHeader.biHeight = -g_prev_h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
            SetDIBitsToDevice(dc, (r.right - g_prev_w) / 2, (r.bottom - g_prev_h) / 2, g_prev_w, g_prev_h, 0, 0, 0, g_prev_h, g_prev_bits, &bi, DIB_RGB_COLORS);
        }
        if (g_prev_text[0]) { SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 0)); SelectObject(dc, g_font); TextOutA(dc, 4, r.bottom - 18, g_prev_text, (int)strlen(g_prev_text)); }
        EndPaint(h, &ps); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

/* ---------- worker thread ---------- */
typedef struct { workitem *wi; int last_pct; int copy; } prog_ctx;
static void post_str(UINT msg, int id, const char *s) { char *c = _strdup(s); PostMessageA(g_main, msg, (WPARAM)id, (LPARAM)c); }
static void worker_log(const char *fmt, ...) { char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); post_str(WM_APP_LOG, 0, b); }
static void worker_progress(void *ctx, int pass, int done, int total, uint32_t bytes) {
    prog_ctx *pc = ctx; int pct = total ? done * 100 / total : 100; (void)bytes;
    if (pct == pc->last_pct) return; pc->last_pct = pct;
    PostMessageA(g_main, WM_APP_PROGRESS, (WPARAM)pc->wi->id, (LPARAM)((pc->copy << 24) | (pass << 16) | pct));
}
static DWORD WINAPI worker_main(LPVOID arg) {
    workitem *wi = arg; char err[256]; lfr_dev *d = NULL; lfr_info info; lfc_file lf; const lfc_record *rec; rgb_planes pl; int sw, sh, copy;
    uint16_t lut[3][256]; lfr_job job; prog_ctx pc; FILE *tf = NULL; DWORD t0 = GetTickCount(); int rc = -1;
    wi->result = -1; wi->message[0] = 0;
    post_str(WM_APP_PHASE, wi->id, "loading film table");
    if (lfc_load(wi->lfc_path, &lf, err, sizeof err) < 0) { snprintf(wi->message, sizeof wi->message, "film table: %s", err); goto out; }
    rec = lfc_find_res(&lf, wi->s.res);
    if (!rec) { snprintf(wi->message, sizeof wi->message, "%s has no %s record", wi->s.lfc_file, lfc_res_name(wi->s.res)); goto out; }
    lut_build(rec, wi->s.gamma, lut);
    post_str(WM_APP_PHASE, wi->id, "loading image");
    if (image_load_to_planes(wi->path, rec->width, rec->height, wi->s.fit, wi->s.rotate_auto, wi->s.rotate_deg, 1.0, &pl, &sw, &sh, err, sizeof err) < 0) { snprintf(wi->message, sizeof wi->message, "image: %s", err); goto out; }
    if (wi->s.label[0]) label_draw(&pl, wi->s.label);
    worker_log("%s: %dx%d -> %ux%u, %s, %s, balance %d/%d/%d gamma %d", basename_(wi->path), sw, sh, rec->width, rec->height, lfc_res_name(wi->s.res), wi->s.film_display, wi->s.balance[0], wi->s.balance[1], wi->s.balance[2], wi->s.gamma);
    post_str(WM_APP_PHASE, wi->id, "connecting");
    { const char *sim = getenv("LFRGUI_SIM");   /* testing without hardware: simulated recorder, raster to <prefix>-passN.bin */
      d = sim ? lfr_open_sim(sim, err, sizeof err) : lfr_open_passthrough(wi->s.port, wi->s.path, wi->s.target, wi->s.lun, err, sizeof err); }
    if (!d) { snprintf(wi->message, sizeof wi->message, "%s", err); planes_free(&pl); goto out; }
    if (wi->trace_path[0]) { tf = fopen(wi->trace_path, "w"); if (tf) lfr_set_trace(d, tf); }
    if (lfr_open_recorder(d, &info, err, sizeof err) < 0) { snprintf(wi->message, sizeof wi->message, "%s", err); planes_free(&pl); goto out; }
    if (info.model != rec->model) worker_log("WARNING: film table is for model %u, recorder is model %lu", rec->model, (unsigned long)info.model);
    if (info.fault) { snprintf(wi->message, sizeof wi->message, "the recorder reports it is not supported by this driver (variable 0x27 = %lu)", (unsigned long)info.fault); lfr_release(d, err, sizeof err); planes_free(&pl); goto out; }
    memset(&job, 0, sizeof job);
    job.width = pl.w; job.height = pl.h; job.plane[0] = pl.plane[0]; job.plane[1] = pl.plane[1]; job.plane[2] = pl.plane[2];
    job.rec = rec; job.res = wi->s.res; job.mirror = wi->s.mirror; job.exp_time = 0; job.block_target = 16384;
    job.progress = worker_progress; job.progress_ctx = &pc; job.lut = lut; job.cancel = &g_abort;
    job.balance[0] = wi->s.balance[0]; job.balance[1] = wi->s.balance[1]; job.balance[2] = wi->s.balance[2];
    pc.wi = wi; pc.last_pct = -1;
    for (copy = 0; copy < wi->s.copies; copy++) {
        char ph[64]; pc.copy = copy; pc.last_pct = -1;
        sprintf(ph, wi->s.copies > 1 ? "exposing %d of %d" : "exposing", copy + 1, wi->s.copies); post_str(WM_APP_PHASE, wi->id, ph);
        rc = lfr_expose(d, &job, err, sizeof err);
        if (rc == -2) { snprintf(wi->message, sizeof wi->message, "%s", err); wi->result = -2; break; }
        if (rc < 0) { snprintf(wi->message, sizeof wi->message, "%s", err); break; }
        worker_log("%s: frame %d done", basename_(wi->path), copy + 1);
    }
    if (rc == 0) { wi->result = 0; snprintf(wi->message, sizeof wi->message, wi->s.copies > 1 ? "done (%d frames)" : "done", wi->s.copies); }
    if (lfr_release(d, err, sizeof err) < 0) worker_log("release: %s", err);
    planes_free(&pl);
out:
    if (d) lfr_close(d);
    if (tf) fclose(tf);
    wi->duration_ms = GetTickCount() - t0;
    PostMessageA(g_main, WM_APP_DONE, (WPARAM)wi->id, (LPARAM)wi);
    return 0;
}

static void start_next(void) {
    int i; queue_item *q = NULL; workitem *wi;
    if (!g_running || g_thread) return;
    if (g_stop_requested) { g_running = 0; g_stop_requested = 0; status("queue stopped"); logf_("queue stopped"); EnableWindow(C(ID_START), TRUE); EnableWindow(C(ID_STOP), FALSE); EnableWindow(C(ID_ABORT), FALSE); return; }
    for (i = 0; i < g_nitems; i++) if (g_items[i].state == ST_PENDING) { q = &g_items[i]; break; }
    if (!q) { g_running = 0; status("queue finished"); logf_("queue finished: nothing left to print"); EnableWindow(C(ID_START), TRUE); EnableWindow(C(ID_STOP), FALSE); EnableWindow(C(ID_ABORT), FALSE); return; }
    wi = calloc(1, sizeof *wi); wi->id = q->id; strcpy(wi->path, q->path); wi->s = q->s;
    if (!g_fi_ok || !q->s.lfc_file[0]) { strcpy(q->status, "FAILED: no film table"); q->state = ST_FAILED; queue_row_update(i); free(wi); start_next(); return; }
    snprintf(wi->lfc_path, sizeof wi->lfc_path, "%s\\%s", g_fi.dir, q->s.lfc_file);
    if (g_trace_enabled) { SYSTEMTIME t; GetLocalTime(&t); snprintf(wi->trace_path, sizeof wi->trace_path, "%s\\trace-%04d%02d%02d-%02d%02d%02d.txt", g_exe_dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); }
    q->state = ST_RUNNING; strcpy(q->status, "starting"); GetLocalTime(&q->started); queue_row_update(i);
    g_current_id = q->id; g_abort = 0;
    logf_("starting %s", basename_(q->path));
    preview_compute(q);
    g_thread = CreateThread(NULL, 0, worker_main, wi, 0, NULL);
    if (!g_thread) { strcpy(q->status, "FAILED: cannot start thread"); q->state = ST_FAILED; queue_row_update(i); free(wi); g_running = 0; }
}

static void on_done(workitem *wi) {
    int i = queue_find(wi->id);
    if (g_thread) { WaitForSingleObject(g_thread, 5000); CloseHandle(g_thread); g_thread = NULL; }
    g_current_id = -1;
    if (i >= 0) {
        queue_item q = g_items[i]; char b[32];
        q.duration_ms = wi->duration_ms; GetLocalTime(&q.finished);
        q.state = wi->result == 0 ? ST_DONE : wi->result == -2 ? ST_CANCELLED : ST_FAILED;
        snprintf(q.status, sizeof q.status, "%s%s", wi->result == 0 ? "" : wi->result == -2 ? "CANCELLED: " : "FAILED: ", wi->message);
        fmt_dur(wi->duration_ms, b);
        logf_("%s: %s (%s)", basename_(q.path), q.status, b);
        done_add(&q);
        memmove(&g_items[i], &g_items[i + 1], sizeof(queue_item) * (g_nitems - i - 1)); g_nitems--;
        queue_rebuild();
        if (wi->result != 0) { if (wi->result == -1) { g_running = 0; status("queue stopped after an error"); EnableWindow(C(ID_START), TRUE); EnableWindow(C(ID_STOP), FALSE); EnableWindow(C(ID_ABORT), FALSE); } }
    }
    free(wi);
    save_queue();
    if (g_running) start_next();
}

/* ---------- commands ---------- */
static void cmd_add(void) {
    static char buf[32768]; OPENFILENAMEA ofn; job_settings s; char why[128];
    read_settings(&s);
    if (!validate_settings(&s, why)) { MessageBoxA(g_main, why, APP_TITLE, MB_ICONWARNING); return; }
    memset(&ofn, 0, sizeof ofn); buf[0] = 0;
    ofn.lStructSize = sizeof ofn; ofn.hwndOwner = g_main; ofn.lpstrFile = buf; ofn.nMaxFile = sizeof buf;
    ofn.lpstrFilter = "Images (*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.gif;*.ppm)\0*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.gif;*.ppm;*.pgm\0All files\0*.*\0";
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY; ofn.lpstrTitle = "Add images to the queue";
    if (!GetOpenFileNameA(&ofn)) return;
    if (buf[ofn.nFileOffset - 1] != 0) add_item(buf, &s);
    else {
        char *dir = buf, *p = buf + strlen(buf) + 1, full[MAX_PATH]; int n = 0;
        while (*p) { snprintf(full, sizeof full, "%s\\%s", dir, p); add_item(full, &s); p += strlen(p) + 1; n++; }
        logf_("added %d images", n);
    }
    save_queue();
}
static void cmd_remove(void) {
    int i = (int)SendMessageA(g_queue, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED), removed = 0;
    while (i >= 0) {
        if (g_items[i].state == ST_RUNNING) { logf_("cannot remove the frame being exposed; use Abort frame"); }
        else { memmove(&g_items[i], &g_items[i + 1], sizeof(queue_item) * (g_nitems - i - 1)); g_nitems--; SendMessageA(g_queue, LVM_DELETEITEM, i, 0); removed++; i--; }
        i = (int)SendMessageA(g_queue, LVM_GETNEXTITEM, i, LVNI_SELECTED);
    }
    if (removed) { queue_rebuild(); save_queue(); preview_compute(NULL); }
}
static void cmd_apply(void) {
    int i = (int)SendMessageA(g_queue, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED), n = 0; job_settings s; char why[128];
    read_settings(&s);
    if (!validate_settings(&s, why)) { MessageBoxA(g_main, why, APP_TITLE, MB_ICONWARNING); return; }
    while (i >= 0) { if (g_items[i].state == ST_PENDING) { g_items[i].s = s; queue_row_update(i); n++; } i = (int)SendMessageA(g_queue, LVM_GETNEXTITEM, i, LVNI_SELECTED); }
    if (n) { logf_("settings applied to %d queued image%s", n, n == 1 ? "" : "s"); save_queue(); }
    else logf_("select one or more pending images in the queue first");
}
static void cmd_move(int dir) {
    int i = (int)SendMessageA(g_queue, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED), j; queue_item t;
    if (i < 0) return; j = i + dir; if (j < 0 || j >= g_nitems) return;
    if (g_items[i].state != ST_PENDING || g_items[j].state != ST_PENDING) return;
    t = g_items[i]; g_items[i] = g_items[j]; g_items[j] = t; queue_rebuild();
    { LVITEMA it; memset(&it, 0, sizeof it); it.stateMask = LVIS_SELECTED | LVIS_FOCUSED; it.state = LVIS_SELECTED | LVIS_FOCUSED; SendMessageA(g_queue, LVM_SETITEMSTATE, j, (LPARAM)&it); }
    save_queue();
}
static void cmd_start(void) {
    int i, pending = 0;
    for (i = 0; i < g_nitems; i++) if (g_items[i].state == ST_PENDING) pending++;
    if (!pending) { logf_("nothing to print: add images first"); return; }
    if (!g_fi_ok) { MessageBoxA(g_main, "No film list loaded. Click 'film.ini...' and pick one: lfc\\film.ini next to this program, or any other .ini film list.", APP_TITLE, MB_ICONWARNING); return; }
    g_running = 1; g_stop_requested = 0; EnableWindow(C(ID_START), FALSE); EnableWindow(C(ID_STOP), TRUE); EnableWindow(C(ID_ABORT), TRUE);
    logf_("queue started: %d image%s", pending, pending == 1 ? "" : "s"); status("queue running");
    save_ini(); start_next();
}
static void cmd_stop(void) {
    if (!g_running) return;
    if (g_thread) { g_stop_requested = 1; status("stopping after the current frame"); logf_("stop requested: the current frame will finish, then the queue stops"); EnableWindow(C(ID_STOP), FALSE); }
    else { g_running = 0; status("queue stopped"); EnableWindow(C(ID_START), TRUE); EnableWindow(C(ID_STOP), FALSE); EnableWindow(C(ID_ABORT), FALSE); }
}
static void cmd_abort(void) {
    if (!g_thread) return;
    if (MessageBoxA(g_main, "Abort the frame being exposed?\n\nThe recorder will finish the pass with the data it has and advance the film, so this frame is lost. The queue stops afterwards.", APP_TITLE, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    g_abort = 1; g_stop_requested = 1; status("aborting the current frame ..."); logf_("abort requested");
}
static void cmd_requeue(void) {
    int i = (int)SendMessageA(g_done, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED), n = 0;
    while (i >= 0) { if (i < g_ndone) { queue_item q = g_doneitems[i]; add_item(q.path, &q.s); n++; } i = (int)SendMessageA(g_done, LVM_GETNEXTITEM, i, LVNI_SELECTED); }
    if (n) { logf_("%d image%s put back in the queue", n, n == 1 ? "" : "s"); save_queue(); }
}
static void cmd_detect(void) {
    int port, t, found = 0; char err[256];
    SetCursor(LoadCursor(NULL, IDC_WAIT)); status("scanning SCSI ports ...");
    if (getenv("LFRGUI_SIM")) { g_detected_model = 1008; set_text(ID_RECORDER_TEXT, "SIMULATED recorder (LFRGUI_SIM is set): model 1008, nothing is exposed"); logf_("simulation mode"); status("ready"); return; }
    for (port = 0; port < 8 && !found; port++) {
        lfr_dev *d = lfr_open_passthrough(port, 0, 0, 0, err, sizeof err);
        if (!d) continue; lfr_close(d);
        for (t = 0; t < 16 && !found; t++) {
            char vendor[9], product[17], rev[5];
            d = lfr_open_passthrough(port, 0, t, 0, err, sizeof err); if (!d) break;
            if (lfr_std_inquiry(d, vendor, product, rev) == 0) {
                logf_("port %d target %d: %s %s %s", port, t, vendor, product, rev);
                if (!strncmp(vendor, "LASERGR", 7)) {
                    lfr_info info; char txt[256];
                    set_int(ID_PORT, port); set_int(ID_TARGET, t); found = 1;
                    if (lfr_open_recorder(d, &info, err, sizeof err) == 0) {
                        snprintf(txt, sizeof txt, "%s %s, firmware %s, model %lu, caps 0x%lx", vendor, product, info.version, (unsigned long)info.model, (unsigned long)info.capabilities);
                        g_detected_model = (int)info.model; lfr_release(d, err, sizeof err);
                        if (g_fi_ok) { int sel = filmini_find_model(&g_fi, g_detected_model); if (sel >= 0 && sel != SendMessageA(C(ID_PRINTER), CB_GETCURSEL, 0, 0)) { SendMessageA(C(ID_PRINTER), CB_SETCURSEL, sel, 0); fill_film_combo(); } }
                    } else snprintf(txt, sizeof txt, "%s %s found, but: %s", vendor, product, err);
                    set_text(ID_RECORDER_TEXT, txt); logf_("%s", txt);
                }
            }
            lfr_close(d);
        }
    }
    if (!found) { set_text(ID_RECORDER_TEXT, "no film recorder found (adapter present? RasterPlus/WinRascol closed? power on?)"); logf_("no film recorder found on ports 0-7"); }
    status("ready");
}
static void cmd_pick_filmini(void) {
    OPENFILENAMEA ofn; char buf[MAX_PATH] = ""; char initdir[MAX_PATH];
    memset(&ofn, 0, sizeof ofn); ofn.lStructSize = sizeof ofn; ofn.hwndOwner = g_main; ofn.lpstrFile = buf; ofn.nMaxFile = sizeof buf;
    ofn.lpstrFilter = "Film lists (*.ini)\0*.ini\0All files\0*.*\0"; ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY; ofn.lpstrTitle = "Choose a film list (.ini); its .LFC tables must be in the same folder"; if (g_fi_ok) strcpy(initdir, g_fi.dir); else snprintf(initdir, sizeof initdir, "%s\\lfc", g_exe_dir); ofn.lpstrInitialDir = initdir;
    if (GetOpenFileNameA(&ofn)) { load_filmini(buf); save_ini(); }
}


/* ---------- calibration window ---------- */
static HWND CC(int id) { return g_calctl[id - 1101]; }
static HWND calmk(const char *cls, const char *text, DWORD style, int id, DWORD ex, int x, int y, int w, int h) {
    HWND hw = CreateWindowExA(ex, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, g_cal, (HMENU)(INT_PTR)id, g_hinst, NULL);
    SendMessageA(hw, WM_SETFONT, (WPARAM)g_font, TRUE);
    if (id >= 1101 && id < 1101 + 32) g_calctl[id - 1101] = hw;
    return hw;
}
static void cal_find_image(char *out, size_t cap) {
    const char *cands[] = { "%s\\testimages\\30_evaluation_chart.png", "%s\\..\\testimages\\30_evaluation_chart.png", "%s\\30_evaluation_chart.png" }; int i;
    for (i = 0; i < 3; i++) { snprintf(out, cap, cands[i], g_exe_dir); if (GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) return; }
    out[0] = 0;
}
static void cal_fill_plans(void) {
    char pat[MAX_PATH]; WIN32_FIND_DATAA fd; HANDLE h; int n = 0;
    SendMessageA(CC(ID_CAL_PLAN), CB_RESETCONTENT, 0, 0);
    if (!g_fi_ok) return;
    snprintf(pat, sizeof pat, "%s\\CAL_*.plan", g_fi.dir);
    h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) { do { SendMessageA(CC(ID_CAL_PLAN), CB_ADDSTRING, 0, (LPARAM)fd.cFileName); n++; } while (FindNextFileA(h, &fd)); FindClose(h); }
    if (n) SendMessageA(CC(ID_CAL_PLAN), CB_SETCURSEL, n - 1, 0);
}
static void cal_create(void) {
    char name[48], stopss[32], image[MAX_PATH], err[256], why[128], base[200], cen[48]; job_settings s; cal_plan p; int stages = 0, i, center[3] = { 100, 100, 100 }; double stops;
    read_settings(&s);
    if (!validate_settings(&s, why)) { MessageBoxA(g_cal, why, APP_TITLE, MB_ICONWARNING); return; }
    GetWindowTextA(CC(ID_CAL_NAME), name, sizeof name); GetWindowTextA(CC(ID_CAL_STOPS), stopss, sizeof stopss); GetWindowTextA(CC(ID_CAL_IMAGE), image, sizeof image);
    if (!name[0]) { MessageBoxA(g_cal, "Give the run a short name (letters/digits), e.g. fuji400.", APP_TITLE, MB_ICONWARNING); return; }
    if (GetFileAttributesA(image) == INVALID_FILE_ATTRIBUTES) { MessageBoxA(g_cal, "Test image not found. Browse to testimages\\30_evaluation_chart.png.", APP_TITLE, MB_ICONWARNING); return; }
    stops = atof(stopss);
    GetWindowTextA(CC(ID_CAL_CENTER), cen, sizeof cen); if (sscanf(cen, "%d,%d,%d", &center[0], &center[1], &center[2]) != 3) { MessageBoxA(g_cal, "Colour centre must be three numbers, e.g. 100,100,100", APP_TITLE, MB_ICONWARNING); return; }
    if (SendMessageA(CC(ID_CAL_EXP), BM_GETCHECK, 0, 0) == BST_CHECKED) stages |= 1;
    if (SendMessageA(CC(ID_CAL_COL), BM_GETCHECK, 0, 0) == BST_CHECKED) stages |= 2;
    if (SendMessageA(CC(ID_CAL_GAM), BM_GETCHECK, 0, 0) == BST_CHECKED) stages |= 4;
    if (cal_plan_create(g_fi.dir, s.lfc_file, name, stops, center, stages, image, s.res, &p, err, sizeof err) < 0) { MessageBoxA(g_cal, err, APP_TITLE, MB_ICONERROR); return; }
    strcpy(s.lfc_file, p.cal_lfc); snprintf(s.film_display, sizeof s.film_display, "CAL %s", p.name); s.fit = FIT_LETTERBOX; s.rotate_auto = 1; s.copies = 1;
    for (i = 0; i < p.nframes; i++) { s.balance[0] = p.frame[i].balance[0]; s.balance[1] = p.frame[i].balance[1]; s.balance[2] = p.frame[i].balance[2]; s.gamma = p.frame[i].gamma; strcpy(s.label, p.frame[i].label); add_item(p.image, &s); }
    save_queue();
    snprintf(base, sizeof base, "%d frames added to the queue. Plan: %s (in the lfc folder). Expose them all, develop, then come back to step 2.", p.nframes, p.plan_file);
    logf_("calibration run %s: %d frames, table %s = %s %+.2f stops", p.name, p.nframes, p.cal_lfc, p.base, p.stops);
    SetWindowTextA(CC(ID_CAL_RESULT), base); cal_fill_plans();
}
static void cal_make(void) {
    char planname[64], planpath[MAX_PATH], goods[256], newname[64], err[256], msg[400]; cal_plan p; cal_result r; int good[64], n = 0; const char *q; char inipath[MAX_PATH];
    int sel = (int)SendMessageA(CC(ID_CAL_PLAN), CB_GETCURSEL, 0, 0);
    if (sel < 0) { MessageBoxA(g_cal, "No plan selected (plans are CAL_*.plan files in the lfc folder).", APP_TITLE, MB_ICONWARNING); return; }
    SendMessageA(CC(ID_CAL_PLAN), CB_GETLBTEXT, sel, (LPARAM)planname);
    GetWindowTextA(CC(ID_CAL_GOOD), goods, sizeof goods); GetWindowTextA(CC(ID_CAL_NEWNAME), newname, sizeof newname);
    if (!newname[0]) { MessageBoxA(g_cal, "Give the new film a display name, e.g. \"35mm Fujifilm 400 C-41\".", APP_TITLE, MB_ICONWARNING); return; }
    for (q = goods; *q && n < 64; ) { char *e; long v = strtol(q, &e, 10); if (e == q) { q++; continue; } good[n++] = (int)v; q = e; }
    if (!n) { MessageBoxA(g_cal, "Enter the numbers of the frames that look right, e.g. 4,13,19 (the number is burned into each frame).", APP_TITLE, MB_ICONWARNING); return; }
    snprintf(planpath, sizeof planpath, "%s\\%s", g_fi.dir, planname);
    if (cal_plan_load(planpath, &p, err, sizeof err) < 0 || cal_fit(&p, good, n, &r, err, sizeof err) < 0) { MessageBoxA(g_cal, err, APP_TITLE, MB_ICONERROR); return; }
    {   char outfile[64], tmp[64]; char *t;
        strncpy(tmp, newname, sizeof tmp - 1); tmp[sizeof tmp - 1] = 0; for (t = tmp; *t; t++) if (!isalnum((unsigned char)*t)) *t = '_';
        snprintf(outfile, sizeof outfile, "J35cal_%.40s.lfc", tmp);
        strcpy(inipath, g_filmini_path);   /* append to the list that is loaded, whatever its name */
        if (cal_write_film(&p, &r, newname, outfile, inipath, err, sizeof err) < 0) { MessageBoxA(g_cal, err, APP_TITLE, MB_ICONERROR); return; }
        snprintf(msg, sizeof msg, "Made %s: exposure x %.2f / %.2f / %.2f versus %s (%+.2f / %+.2f / %+.2f stops), gamma %d baked in. film list updated (old copy kept as .bak). \"%s\" is now in the Film list with defaults 100/100/100 and 500.",
                 outfile, r.factor[0], r.factor[1], r.factor[2], p.base, log(r.factor[0]) / log(2), log(r.factor[1]) / log(2), log(r.factor[2]) / log(2), r.gamma, newname);
    }
    SetWindowTextA(CC(ID_CAL_RESULT), msg); logf_("%s", msg);
    load_filmini(inipath);
    { int idx = (int)SendMessageA(C(ID_FILM), CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)newname); if (idx >= 0) { SendMessageA(C(ID_FILM), CB_SETCURSEL, idx, 0); film_changed(1); } }
}
static LRESULT CALLBACK cal_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        job_settings s; char t[300], img[MAX_PATH]; int y = 10;
        g_cal = h; read_settings(&s);
        calmk("BUTTON", "1. Plan a test roll (frames get their settings burned in)", BS_GROUPBOX, 1199, 0, 8, y, 584, 260); y += 24;
        calmk("STATIC", "Run name", SS_RIGHT | SS_CENTERIMAGE, 1198, 0, 16, y, 110, 22); calmk("EDIT", "", WS_BORDER | WS_TABSTOP, ID_CAL_NAME, WS_EX_CLIENTEDGE, 132, y, 120, 22);
        calmk("STATIC", "short, e.g. fuji400", SS_LEFT | SS_CENTERIMAGE, 1197, 0, 260, y, 320, 22); y += 28;
        snprintf(t, sizeof t, "%s  (%s, %s)", s.film_display[0] ? s.film_display : "(select a film in the main window first)", s.lfc_file, lfc_res_name(s.res));
        calmk("STATIC", "Base film", SS_RIGHT | SS_CENTERIMAGE, 1196, 0, 16, y, 110, 22); calmk("STATIC", t, SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, ID_CAL_BASE, 0, 132, y, 450, 22); y += 28;
        calmk("STATIC", "Exposure offset", SS_RIGHT | SS_CENTERIMAGE, 1195, 0, 16, y, 110, 22); calmk("EDIT", "0", WS_BORDER | WS_TABSTOP, ID_CAL_STOPS, WS_EX_CLIENTEDGE, 132, y, 60, 22);
        calmk("STATIC", "stops vs. the base film: ISO 400 on an ISO 100 table = -2", SS_LEFT | SS_CENTERIMAGE, 1194, 0, 200, y, 390, 22); y += 28;
        calmk("STATIC", "Colour centre", SS_RIGHT | SS_CENTERIMAGE, 1186, 0, 16, y, 110, 22); calmk("EDIT", "100,100,100", WS_BORDER | WS_TABSTOP, ID_CAL_CENTER, WS_EX_CLIENTEDGE, 132, y, 100, 22);
        calmk("STATIC", "R,G,B balance the frames bracket around (100,100,100 = base; tungsten film: try 100,100,60)", SS_LEFT | SS_CENTERIMAGE, 1185, 0, 240, y, 350, 22); y += 28;
        calmk("STATIC", "Frames", SS_RIGHT | SS_CENTERIMAGE, 1193, 0, 16, y, 110, 22);
        calmk("BUTTON", "exposure ladder (9, half stops)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CAL_EXP, 0, 132, y, 200, 22);
        calmk("BUTTON", "colour (6, +-25%)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CAL_COL, 0, 336, y, 130, 22);
        calmk("BUTTON", "gamma (4)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CAL_GAM, 0, 470, y, 110, 22); y += 28;
        SendMessageA(CC(ID_CAL_EXP), BM_SETCHECK, BST_CHECKED, 0); SendMessageA(CC(ID_CAL_COL), BM_SETCHECK, BST_CHECKED, 0); SendMessageA(CC(ID_CAL_GAM), BM_SETCHECK, BST_CHECKED, 0);
        cal_find_image(img, sizeof img);
        calmk("STATIC", "Test image", SS_RIGHT | SS_CENTERIMAGE, 1192, 0, 16, y, 110, 22); calmk("EDIT", img, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, ID_CAL_IMAGE, WS_EX_CLIENTEDGE, 132, y, 370, 22);
        calmk("BUTTON", "Browse...", WS_TABSTOP, ID_CAL_BROWSE, 0, 508, y, 74, 22); y += 32;
        calmk("BUTTON", "Create plan and add the frames to the queue", WS_TABSTOP | BS_DEFPUSHBUTTON, ID_CAL_CREATE, 0, 132, y, 300, 26); y += 44;
        calmk("BUTTON", "2. After development: pick the frames that look right", BS_GROUPBOX, 1191, 0, 8, y, 584, 150); y += 24;
        calmk("STATIC", "Plan", SS_RIGHT | SS_CENTERIMAGE, 1190, 0, 16, y, 110, 22); calmk("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP, ID_CAL_PLAN, 0, 132, y, 250, 200); y += 28;
        calmk("STATIC", "Good frames", SS_RIGHT | SS_CENTERIMAGE, 1189, 0, 16, y, 110, 22); calmk("EDIT", "", WS_BORDER | WS_TABSTOP, ID_CAL_GOOD, WS_EX_CLIENTEDGE, 132, y, 250, 22);
        calmk("STATIC", "numbers burned into the frames, e.g. 4,13,19", SS_LEFT | SS_CENTERIMAGE, 1188, 0, 390, y, 200, 22); y += 28;
        calmk("STATIC", "New film name", SS_RIGHT | SS_CENTERIMAGE, 1187, 0, 16, y, 110, 22); calmk("EDIT", "", WS_BORDER | WS_TABSTOP, ID_CAL_NEWNAME, WS_EX_CLIENTEDGE, 132, y, 250, 22);
        calmk("BUTTON", "Make film", WS_TABSTOP, ID_CAL_MAKE, 0, 390, y, 110, 24); y += 40;
        calmk("STATIC", "", SS_LEFT, ID_CAL_RESULT, 0, 16, y, 576, 60); y += 64;
        calmk("BUTTON", "Close", WS_TABSTOP, ID_CAL_CLOSE, 0, 512, y, 80, 24);
        cal_fill_plans();
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_CAL_BROWSE: { OPENFILENAMEA ofn; char buf[MAX_PATH]; GetWindowTextA(CC(ID_CAL_IMAGE), buf, sizeof buf); memset(&ofn, 0, sizeof ofn); ofn.lStructSize = sizeof ofn; ofn.hwndOwner = h; ofn.lpstrFile = buf; ofn.nMaxFile = sizeof buf; ofn.lpstrFilter = "Images\0*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.ppm\0All files\0*.*\0"; ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY; if (GetOpenFileNameA(&ofn)) SetWindowTextA(CC(ID_CAL_IMAGE), buf); break; }
        case ID_CAL_CREATE: cal_create(); break;
        case ID_CAL_MAKE: cal_make(); break;
        case ID_CAL_CLOSE: DestroyWindow(h); break;
        }
        return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: g_cal = NULL; EnableWindow(g_main, TRUE); SetForegroundWindow(g_main); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static void cal_open(void) {
    RECT r; int x, y;
    if (g_cal) { SetForegroundWindow(g_cal); return; }
    if (!g_fi_ok) { MessageBoxA(g_main, "Load a film list first (the calibration tables are written next to it).", APP_TITLE, MB_ICONWARNING); return; }
    GetWindowRect(g_main, &r); x = r.left + 60; y = r.top + 60;
    CreateWindowExA(WS_EX_DLGMODALFRAME, "LfrCalWin", "Film calibration", WS_CAPTION | WS_SYSMENU | WS_POPUP | WS_VISIBLE, x, y, 610, 530, g_main, NULL, g_hinst, NULL);
    EnableWindow(g_main, FALSE);
}

/* ---------- window ---------- */
static HWND mk(const char *cls, const char *text, DWORD style, int id, DWORD ex) {
    HWND h = CreateWindowExA(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_main, (HMENU)(INT_PTR)id, g_hinst, NULL);
    SendMessageA(h, WM_SETFONT, (WPARAM)g_font, TRUE);
    if (id >= 1001 && id < 1001 + 64) g_ctl[id - 1001] = h;
    return h;
}
static int g_lblid = 2000;
static HWND lbl(const char *t) { return mk("STATIC", t, SS_RIGHT | SS_CENTERIMAGE, g_lblid++, 0); }
static HWND g_lbls[40]; static int g_nlbl;
static HWND L(const char *t) { return g_lbls[g_nlbl++] = lbl(t); }

static void create_controls(void) {
    int i;
    L("SCSI port"); mk("EDIT", "2", ES_NUMBER | WS_BORDER | WS_TABSTOP, ID_PORT, WS_EX_CLIENTEDGE);
    L("target"); mk("EDIT", "4", ES_NUMBER | WS_BORDER | WS_TABSTOP, ID_TARGET, WS_EX_CLIENTEDGE);
    mk("BUTTON", "Detect recorder", WS_TABSTOP, ID_DETECT, 0);
    mk("STATIC", "(click Detect, or set port/target by hand)", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, ID_RECORDER_TEXT, 0);
    mk("BUTTON", "film.ini...", WS_TABSTOP, ID_FILMINI, 0);
    L("Recorder type"); mk("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_PRINTER, 0);
    L("Film"); mk("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_FILM, 0);
    L("Resolution"); mk("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP, ID_RES, 0);
    L("Balance R"); mk("EDIT", "100", ES_NUMBER | WS_BORDER | WS_TABSTOP, ID_BAL_R, WS_EX_CLIENTEDGE);
    L("G"); mk("EDIT", "100", ES_NUMBER | WS_BORDER | WS_TABSTOP, ID_BAL_G, WS_EX_CLIENTEDGE);
    L("B"); mk("EDIT", "100", ES_NUMBER | WS_BORDER | WS_TABSTOP, ID_BAL_B, WS_EX_CLIENTEDGE);
    L("Gamma"); mk("EDIT", "500", ES_NUMBER | WS_BORDER | WS_TABSTOP, ID_GAMMA, WS_EX_CLIENTEDGE);
    mk("BUTTON", "Film defaults", WS_TABSTOP, ID_DEFAULTS, 0);
    L("Image"); mk("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP, ID_FIT, 0);
    L("Rotate"); mk("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP, ID_ROTATE, 0);
    mk("BUTTON", "Mirror", BS_AUTOCHECKBOX | WS_TABSTOP, ID_MIRROR, 0);
    L("Copies"); mk("EDIT", "1", ES_NUMBER | WS_BORDER | WS_TABSTOP, ID_COPIES, WS_EX_CLIENTEDGE);
    mk("BUTTON", "SCSI trace", BS_AUTOCHECKBOX | WS_TABSTOP, ID_TRACE, 0);
    mk("BUTTON", "Label frames", BS_AUTOCHECKBOX | WS_TABSTOP, ID_LABEL, 0);
    mk("BUTTON", "Calibration...", WS_TABSTOP, ID_CAL, 0);
    mk("BUTTON", "Add images...", WS_TABSTOP, ID_ADD, 0);
    mk("BUTTON", "Remove", WS_TABSTOP, ID_REMOVE, 0);
    mk("BUTTON", "Apply settings to selected", WS_TABSTOP, ID_APPLY, 0);
    mk("BUTTON", "Up", WS_TABSTOP, ID_UP, 0);
    mk("BUTTON", "Down", WS_TABSTOP, ID_DOWN, 0);
    mk("BUTTON", "Start queue", WS_TABSTOP | BS_DEFPUSHBUTTON, ID_START, 0);
    mk("BUTTON", "Stop queue", WS_TABSTOP, ID_STOP, 0);
    mk("BUTTON", "Abort frame", WS_TABSTOP, ID_ABORT, 0);
    mk("BUTTON", "Re-queue selected", WS_TABSTOP, ID_REQUEUE, 0);
    mk("BUTTON", "Clear list", WS_TABSTOP, ID_CLEARDONE, 0);
    g_queue = mk(WC_LISTVIEWA, "", LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP, ID_QUEUE, WS_EX_CLIENTEDGE);
    g_done = mk(WC_LISTVIEWA, "", LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP, ID_DONE, WS_EX_CLIENTEDGE);
    g_log = mk("EDIT", "", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, ID_LOG, WS_EX_CLIENTEDGE);
    g_preview = CreateWindowExA(WS_EX_CLIENTEDGE, "LfrPreview", "", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, g_main, (HMENU)ID_PREVIEW, g_hinst, NULL);
    g_status = CreateWindowExA(0, STATUSCLASSNAMEA, "", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, g_main, (HMENU)ID_STATUS, g_hinst, NULL);
    SendMessageA(g_queue, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    SendMessageA(g_done, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    lv_col(g_queue, 0, "#", 32); lv_col(g_queue, 1, "Image", 220); lv_col(g_queue, 2, "Film", 190); lv_col(g_queue, 3, "Res", 44); lv_col(g_queue, 4, "Balance", 80); lv_col(g_queue, 5, "Gamma", 52); lv_col(g_queue, 6, "Fit", 110); lv_col(g_queue, 7, "Copies", 48); lv_col(g_queue, 8, "Status", 260);
    lv_col(g_done, 0, "Image", 220); lv_col(g_done, 1, "Film", 190); lv_col(g_done, 2, "Res", 44); lv_col(g_done, 3, "Settings", 110); lv_col(g_done, 4, "Finished", 70); lv_col(g_done, 5, "Time", 50); lv_col(g_done, 6, "Result", 300);
    for (i = 0; i < 3; i++) SendMessageA(C(ID_FIT), CB_ADDSTRING, 0, (LPARAM)fit_names[i]);
    for (i = 0; i < 5; i++) SendMessageA(C(ID_ROTATE), CB_ADDSTRING, 0, (LPARAM)rot_names[i]);
    SendMessageA(C(ID_FIT), CB_SETCURSEL, 0, 0); SendMessageA(C(ID_ROTATE), CB_SETCURSEL, 0, 0);
    SendMessageA(C(ID_MIRROR), BM_SETCHECK, BST_CHECKED, 0);
    EnableWindow(C(ID_STOP), FALSE); EnableWindow(C(ID_ABORT), FALSE);
    SendMessageA(C(ID_START), WM_SETFONT, (WPARAM)g_bold, TRUE);
}

static void place(HWND h, int x, int y, int w, int hh) { MoveWindow(h, x, y, w, hh, TRUE); }
static void layout(void) {
    RECT r; int W, H, y, x, lh = 24, rowh = 30, qh, dh, logh = 110, prevw, left = 8, rightw;
    GetClientRect(g_main, &r); W = r.right; H = r.bottom;
    SendMessageA(g_status, WM_SIZE, 0, 0);
    prevw = W / 4; if (prevw < 240) prevw = 240; if (prevw > 420) prevw = 420;
    rightw = W - prevw - 24;
    /* row 1: recorder */
    y = 8; x = left;
    place(g_lbls[0], x, y, 60, lh); x += 64; place(C(ID_PORT), x, y, 40, lh); x += 46;
    place(g_lbls[1], x, y, 44, lh); x += 48; place(C(ID_TARGET), x, y, 40, lh); x += 48;
    place(C(ID_DETECT), x, y, 120, lh); x += 126;
    place(C(ID_RECORDER_TEXT), x, y, rightw - x, lh);
    /* row 2: film table */
    y += rowh; x = left;
    place(C(ID_FILMINI), x, y, 80, lh); x += 86;
    place(g_lbls[2], x, y, 90, lh); x += 94; place(C(ID_PRINTER), x, y, 220, 200); x += 226;
    place(g_lbls[3], x, y, 36, lh); x += 40; place(C(ID_FILM), x, y, rightw - x, 300);
    /* row 3: quality + resolution */
    y += rowh; x = left;
    place(g_lbls[5], x, y, 70, lh); x += 74; place(C(ID_BAL_R), x, y, 48, lh); x += 52;
    place(g_lbls[6], x, y, 16, lh); x += 20; place(C(ID_BAL_G), x, y, 48, lh); x += 52;
    place(g_lbls[7], x, y, 16, lh); x += 20; place(C(ID_BAL_B), x, y, 48, lh); x += 52;
    place(g_lbls[8], x, y, 52, lh); x += 56; place(C(ID_GAMMA), x, y, 56, lh); x += 60;
    place(C(ID_DEFAULTS), x, y, 100, lh); x += 112;
    place(g_lbls[4], x, y, 70, lh); x += 74; place(C(ID_RES), x, y, 150, 200);
    /* row 4: image handling */
    y += rowh; x = left;
    place(g_lbls[9], x, y, 46, lh); x += 50; place(C(ID_FIT), x, y, 120, 200); x += 126;
    place(g_lbls[10], x, y, 50, lh); x += 54; place(C(ID_ROTATE), x, y, 64, 200); x += 70;
    place(C(ID_MIRROR), x, y, 64, lh); x += 68;
    place(g_lbls[11], x, y, 52, lh); x += 56; place(C(ID_COPIES), x, y, 40, lh); x += 46;
    place(C(ID_TRACE), x, y, 90, lh); x += 94;
    place(C(ID_LABEL), x, y, 100, lh);
    /* row 5: queue editing */
    y += rowh + 4; x = left;
    place(C(ID_ADD), x, y, 110, lh + 2); x += 116; place(C(ID_REMOVE), x, y, 70, lh + 2); x += 76;
    place(C(ID_APPLY), x, y, 170, lh + 2); x += 176; place(C(ID_UP), x, y, 40, lh + 2); x += 44; place(C(ID_DOWN), x, y, 50, lh + 2);
    /* row 6: queue control */
    y += rowh; x = left;
    place(C(ID_START), x, y, 110, lh + 2); x += 116; place(C(ID_STOP), x, y, 100, lh + 2); x += 106; place(C(ID_ABORT), x, y, 100, lh + 2); x += 120;
    place(C(ID_CAL), x, y, 110, lh + 2);
    /* preview: right of rows 1-6 */
    place(g_preview, W - prevw - 8, 8, prevw, y + lh + 2 - 8);
    /* lists */
    y += rowh + 6;
    { int avail = H - y - logh - 22 - 40; qh = avail * 55 / 100; dh = avail - qh; if (qh < 60) qh = 60; if (dh < 60) dh = 60; }
    place(g_queue, left, y, W - 16, qh);
    y += qh + 4; x = left;
    place(C(ID_REQUEUE), x, y, 130, lh); x += 136; place(C(ID_CLEARDONE), x, y, 80, lh);
    y += lh + 4; place(g_done, left, y, W - 16, dh);
    y += dh + 4; place(g_log, left, y, W - 16, H - y - 22);
}

static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: g_main = h; create_controls(); DragAcceptFiles(h, TRUE); return 0;
    case WM_DROPFILES: {
        HDROP hd = (HDROP)w; int n = (int)DragQueryFileA(hd, 0xFFFFFFFF, NULL, 0), i; job_settings s; char why[128], path[MAX_PATH];
        read_settings(&s);
        if (!validate_settings(&s, why)) MessageBoxA(h, why, APP_TITLE, MB_ICONWARNING);
        else { for (i = 0; i < n; i++) if (DragQueryFileA(hd, i, path, sizeof path)) add_item(path, &s); logf_("added %d dropped file%s", n, n == 1 ? "" : "s"); save_queue(); }
        DragFinish(hd); return 0;
    }
    case WM_SIZE: layout(); return 0;
    case WM_GETMINMAXINFO: { MINMAXINFO *mi = (MINMAXINFO *)l; mi->ptMinTrackSize.x = 1000; mi->ptMinTrackSize.y = 600; return 0; }
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        switch (id) {
        case ID_DETECT: cmd_detect(); break;
        case ID_FILMINI: cmd_pick_filmini(); break;
        case ID_PRINTER: if (code == CBN_SELCHANGE) fill_film_combo(); break;
        case ID_FILM: if (code == CBN_SELCHANGE) film_changed(1); break;
        case ID_DEFAULTS: film_changed(1); break;
        case ID_TRACE: g_trace_enabled = SendMessageA(C(ID_TRACE), BM_GETCHECK, 0, 0) == BST_CHECKED; break;
        case ID_LABEL: g_label_enabled = SendMessageA(C(ID_LABEL), BM_GETCHECK, 0, 0) == BST_CHECKED; break;
        case ID_CAL: cal_open(); break;
        case ID_ADD: cmd_add(); break;
        case ID_REMOVE: cmd_remove(); break;
        case ID_APPLY: cmd_apply(); break;
        case ID_UP: cmd_move(-1); break;
        case ID_DOWN: cmd_move(1); break;
        case ID_START: cmd_start(); break;
        case ID_STOP: cmd_stop(); break;
        case ID_ABORT: cmd_abort(); break;
        case ID_REQUEUE: cmd_requeue(); break;
        case ID_CLEARDONE: SendMessageA(g_done, LVM_DELETEALLITEMS, 0, 0); g_ndone = 0; break;
        }
        return 0;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)l;
        if (nm->idFrom == ID_QUEUE && nm->code == LVN_ITEMCHANGED) {
            NMLISTVIEW *lv = (NMLISTVIEW *)l;
            if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED) && lv->iItem >= 0 && lv->iItem < g_nitems) preview_compute(&g_items[lv->iItem]);
        }
        if (nm->idFrom == ID_DONE && nm->code == LVN_ITEMCHANGED) {
            NMLISTVIEW *lv = (NMLISTVIEW *)l;
            if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED) && lv->iItem >= 0 && lv->iItem < g_ndone) preview_compute(&g_doneitems[lv->iItem]);
        }
        if (nm->idFrom == ID_QUEUE && nm->code == LVN_KEYDOWN) { NMLVKEYDOWN *k = (NMLVKEYDOWN *)l; if (k->wVKey == VK_DELETE) cmd_remove(); }
        return 0;
    }
    case WM_APP_PROGRESS: {
        int i = queue_find((int)w); int copy = (int)(l >> 24) & 0xff, pass = (int)(l >> 16) & 0xff, pct = (int)l & 0xffff;
        static const char *pn[] = { "red", "green", "blue" };
        if (i >= 0) {
            char b[64];
            if (g_items[i].s.copies > 1) sprintf(b, "frame %d: %s pass %d%%", copy + 1, pn[pass & 3], pct); else sprintf(b, "%s pass %d%%", pn[pass & 3], pct);
            strcpy(g_items[i].status, b); lv_set(g_queue, i, 8, b);
            sprintf(b, "%s - %s", basename_(g_items[i].path), g_items[i].status); status(b);
        }
        return 0;
    }
    case WM_APP_PHASE: { int i = queue_find((int)w); char *s = (char *)l; if (i >= 0) { strncpy(g_items[i].status, s, sizeof g_items[i].status - 1); lv_set(g_queue, i, 8, s); } free(s); return 0; }
    case WM_APP_LOG: { char *s = (char *)l; logf_("%s", s); free(s); return 0; }
    case WM_APP_DONE: on_done((workitem *)l); return 0;
    case WM_CLOSE:
        if (g_thread) { if (MessageBoxA(h, "A frame is being exposed. Quit anyway?\n(The recorder will be left mid-frame.)", APP_TITLE, MB_YESNO | MB_ICONWARNING) != IDYES) return 0; }
        save_ini(); save_queue(); DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static void load_ini(void) {
    char b[MAX_PATH]; int i;
    set_int(ID_PORT, GetPrivateProfileIntA("settings", "port", 2, g_ini)); set_int(ID_TARGET, GetPrivateProfileIntA("settings", "target", 4, g_ini));
    GetPrivateProfileStringA("settings", "filmini", "", b, sizeof b, g_ini);
    if (!b[0] || GetFileAttributesA(b) == INVALID_FILE_ATTRIBUTES) { snprintf(b, sizeof b, "%s\\lfc\\film.ini", g_exe_dir); if (GetFileAttributesA(b) == INVALID_FILE_ATTRIBUTES) b[0] = 0; }
    if (b[0]) load_filmini(b); else { logf_("no film list found: click 'film.ini...' and pick one (lfc\\film.ini next to this program, or RasterPlus' Lsrgrfx\\film.ini)"); fill_film_combo(); }
    GetPrivateProfileStringA("settings", "film", "", b, sizeof b, g_ini);
    if (b[0]) { int idx = (int)SendMessageA(C(ID_FILM), CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)b); if (idx >= 0) { SendMessageA(C(ID_FILM), CB_SETCURSEL, idx, 0); film_changed(1); } }
    { int res = GetPrivateProfileIntA("settings", "res", 1, g_ini), n = (int)SendMessageA(C(ID_RES), CB_GETCOUNT, 0, 0); for (i = 0; i < n; i++) if (SendMessageA(C(ID_RES), CB_GETITEMDATA, i, 0) == res) SendMessageA(C(ID_RES), CB_SETCURSEL, i, 0); }
    set_int(ID_BAL_R, GetPrivateProfileIntA("settings", "balR", get_int(ID_BAL_R, 100), g_ini)); set_int(ID_BAL_G, GetPrivateProfileIntA("settings", "balG", get_int(ID_BAL_G, 100), g_ini)); set_int(ID_BAL_B, GetPrivateProfileIntA("settings", "balB", get_int(ID_BAL_B, 100), g_ini));
    set_int(ID_GAMMA, GetPrivateProfileIntA("settings", "gamma", get_int(ID_GAMMA, 500), g_ini));
    SendMessageA(C(ID_FIT), CB_SETCURSEL, clampi(GetPrivateProfileIntA("settings", "fit", 0, g_ini), 0, 2), 0);
    SendMessageA(C(ID_ROTATE), CB_SETCURSEL, clampi(GetPrivateProfileIntA("settings", "rotate", 0, g_ini), 0, 4), 0);
    SendMessageA(C(ID_MIRROR), BM_SETCHECK, GetPrivateProfileIntA("settings", "mirror", 1, g_ini) ? BST_CHECKED : BST_UNCHECKED, 0);
    set_int(ID_COPIES, clampi(GetPrivateProfileIntA("settings", "copies", 1, g_ini), 1, 99));
    g_trace_enabled = GetPrivateProfileIntA("settings", "trace", 0, g_ini) != 0; SendMessageA(C(ID_TRACE), BM_SETCHECK, g_trace_enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    g_label_enabled = GetPrivateProfileIntA("settings", "label", 0, g_ini) != 0; SendMessageA(C(ID_LABEL), BM_SETCHECK, g_label_enabled ? BST_CHECKED : BST_UNCHECKED, 0);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show) {
    WNDCLASSA wc; MSG msg; INITCOMMONCONTROLSEX icc; int x, y, w, h; char *p;
    (void)hp; (void)cmd;
    g_hinst = hi;
    icc.dwSize = sizeof icc; icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES; InitCommonControlsEx(&icc);
    GetModuleFileNameA(NULL, g_exe_dir, sizeof g_exe_dir); p = strrchr(g_exe_dir, '\\'); if (p) *p = 0;
    snprintf(g_ini, sizeof g_ini, "%s\\lfrgui.ini", g_exe_dir);
    g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    { LOGFONTA lf; GetObjectA(g_font, sizeof lf, &lf); lf.lfWeight = FW_BOLD; g_bold = CreateFontIndirectA(&lf); }
    memset(&wc, 0, sizeof wc); wc.lpfnWndProc = preview_proc; wc.hInstance = hi; wc.lpszClassName = "LfrPreview"; wc.hCursor = LoadCursor(NULL, IDC_ARROW); RegisterClassA(&wc);
    memset(&wc, 0, sizeof wc); wc.lpfnWndProc = cal_proc; wc.hInstance = hi; wc.lpszClassName = "LfrCalWin"; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(IDI_KFRA)); RegisterClassA(&wc);
    memset(&wc, 0, sizeof wc); wc.lpfnWndProc = main_proc; wc.hInstance = hi; wc.lpszClassName = "LfrGuiMain"; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(IDI_KFRA)); RegisterClassA(&wc);
    x = GetPrivateProfileIntA("settings", "x", CW_USEDEFAULT, g_ini); y = GetPrivateProfileIntA("settings", "y", CW_USEDEFAULT, g_ini);
    w = GetPrivateProfileIntA("settings", "w", 1200, g_ini); h = GetPrivateProfileIntA("settings", "h", 760, g_ini);
    if (w < 1000) w = 1000; if (h < 600) h = 600;
    g_main = CreateWindowExA(0, "LfrGuiMain", APP_TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, w, h, NULL, NULL, hi, NULL);
    if (!g_main) return 1;
    logf_("KFRA Print Queue (lfrgui) " KFRA_VERSION ". Settings in %s", g_ini);
    load_ini();
    load_queue();
    {   /* command line: image files are added to the queue; --start starts it (handy for shortcuts) */
        int argc = 0, i, autostart = 0; LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc); job_settings s; char why[128];
        read_settings(&s);
        for (i = 1; argv && i < argc; i++) {
            char a[MAX_PATH]; WideCharToMultiByte(CP_ACP, 0, argv[i], -1, a, sizeof a, NULL, NULL);
            if (!strcmp(a, "--start")) autostart = 1;
            else if (!strcmp(a, "--cal")) autostart |= 2;
            else if (a[0] == '-') logf_("unknown option %s", a);
            else if (validate_settings(&s, why)) add_item(a, &s);
            else logf_("cannot add %s: %s", a, why);
        }
        if (argv) LocalFree(argv);
        if (autostart & 1) PostMessageA(g_main, WM_COMMAND, ID_START, 0);
        if (autostart & 2) PostMessageA(g_main, WM_COMMAND, ID_CAL, 0);
    }
    status("ready");
    ShowWindow(g_main, show); UpdateWindow(g_main);
    while (GetMessageA(&msg, NULL, 0, 0) > 0) { if (!(g_cal && IsDialogMessageA(g_cal, &msg)) && !IsDialogMessageA(g_main, &msg)) { TranslateMessage(&msg); DispatchMessageA(&msg); } }
    return 0;
}
