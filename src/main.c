#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <pty.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

static inline void trim_heap_memory(void) {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#include <vterm.h>
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon.h>

#include "xdg-shell-client-protocol.h"
#include "../lib/jsmn.h"

#define DEFAULT_FONT_NAME    "DepartureMono"
#define DEFAULT_FONT_SIZE    12
#define DEFAULT_WIDTH        800
#define DEFAULT_HEIGHT       600

#define MAX_CUSTOM_BINDS     64
#define MAX_ACTIONS_PER_BIND 16

#define MAX_TABS             32
#define MAX_PANES            128
#define TAB_TITLE_LEN        64
#define DIVIDER_SIZE         4

#define SCROLLBAR_WIDTH      6
#define MAX_SCROLLBACK       50000
#define SB_INIT_CAP          256
#define UNICODE_GLYPH_CACHE  512

#define KEY_NEW_TAB          'c'
#define KEY_NEXT_TAB         'n'
#define KEY_PREV_TAB         'p'
#define KEY_CLOSE            'x'
#define KEY_SPLIT_V          'i'
#define KEY_SPLIT_H          'u'
#define KEY_NEXT_PANE        'o'

typedef struct {
    xkb_keysym_t sym;
    uint8_t need_ctrl;
    uint8_t need_shift;
    uint8_t need_alt;
    uint8_t actions_count;
    char **actions;
} KeyBind;

typedef struct {
    uint32_t data_len;
    uint32_t data_cap;
    uint16_t cols;
    uint8_t *data;
} SbLine;

typedef struct {
    uint32_t codepoint;
    unsigned long glyph_index;
    uint8_t valid;
} UnicodeGlyphEntry;

typedef struct {
    int pty_master;
    pid_t pid;
    VTerm *vterm;
    VTermScreen *vtscreen;
    char title[TAB_TITLE_LEN];

    int px, py, pw, ph;
    int cols, rows;

    SbLine *sb_lines;
    int scrollback_cap;
    int scrollback_count;
    int scrollback_head;
    int scrollback_offset;

    int mouse_reporting;
    int is_altscreen;
    int cursor_shape;

    int sel_active;
    int sel_dragging;
    int sel_moved;
    int sel_start_line;
    int sel_start_col;
    int sel_end_line;
    int sel_end_col;

    uint8_t utf8_carry[4];
    uint8_t utf8_carry_len;
    pid_t cached_fg_pid;
    long long cached_title_ms;
    char cached_title[TAB_TITLE_LEN];
    uint8_t *dirty_rows;
    int dirty_rows_cap;
    int full_redraw;
    VTermPos last_cursor_pos;
    int last_cursor_valid;
} Pane;

typedef enum {
    NODE_LEAF = 0,
    NODE_SPLIT_V,
    NODE_SPLIT_H
} NodeType;

typedef struct Node {
    NodeType type;
    int px, py, pw, ph;
    double ratio;
    Pane *pane;
    struct Node *left;
    struct Node *right;
    struct Node *parent;
} Node;

typedef struct {
    Node *root;
    Node *active;
    int bar_x1;
    int bar_x2;
} Tab;

typedef struct {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *xdg_wm_base;
    struct wl_seat *seat;
    struct wl_keyboard *keyboard;
    struct wl_pointer *pointer;
    struct wl_data_device_manager *data_device_manager;
    struct wl_data_device *data_device;
    struct wl_data_source *data_source;

    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *xdg_toplevel;
    struct wl_buffer *buffer;
    struct wl_callback *frame_callback;

    struct wl_cursor_theme *cursor_theme;
    struct wl_cursor *cursor_text;
    struct wl_cursor *cursor_default;
    struct wl_cursor *cursor_h_resize;
    struct wl_cursor *cursor_v_resize;
    struct wl_surface *cursor_surface;
    int current_cursor_mode;

    int shm_fd;
    struct wl_shm_pool *shm_pool;
    void *shm_data;
    size_t shm_size;
    int buf_width, buf_height;
    cairo_surface_t *cairo_surface;
    cairo_t *cr;
    PangoLayout *pango_layout;
    PangoFontDescription *font_desc;
    cairo_scaled_font_t *scaled_font;
    unsigned long ascii_glyphs[128];
    unsigned char ascii_glyph_valid[128];
    UnicodeGlyphEntry unicode_glyphs[UNICODE_GLYPH_CACHE];
    double font_baseline;

    VTermScreenCell *render_row_cells;
    int render_row_cells_cap;
    cairo_glyph_t *render_glyphs;
    int render_glyphs_cap;
    double *render_row_colors;
    uint8_t *render_row_flags;
    int render_row_info_cap;

    uint8_t *sb_encode_buf;
    size_t sb_encode_cap;

    struct xkb_context *xkb_ctx;
    struct xkb_keymap *xkb_keymap;
    struct xkb_state *xkb_state;
    xkb_mod_index_t mod_ctrl_idx;
    xkb_mod_index_t mod_alt_idx;
    xkb_mod_index_t mod_shift_idx;

    int width, height;
    int font_width, font_height;

    char *font_family;
    int font_size;
    char *font_name;
    uint32_t bg_color;
    uint32_t fg_color;
    int padding_x;
    int padding_y;
    char *shell;
    char *execute_cmd;
    char **execute_argv;
    double palette[16][3];
    double palette256[256][3];
    double byte_to_double[256];
    double bg_rgb[3];
    double fg_rgb[3];
    KeyBind *binds;
    int binds_count;
    int binds_cap;

    int configured;
    int needs_render;
    int full_redraw;
    int tabbar_dirty;
    int running;

    double mouse_x, mouse_y;

    int left_button_pressed;
    int middle_button_pressed;
    double middle_drag_start_y;
    int middle_drag_start_offset;
    Pane *middle_drag_pane;
    Pane *dragging_sb_pane;
    double sb_drag_grab_offset;
    Pane *hovered_sb_pane;
    Pane *sel_pane;
    Node *dragging_split;
    Node *hovered_split;

    int alt_pressed;
    int ctrl_pressed;
    int shift_pressed;
    uint32_t last_input_serial;
    long long last_autoscroll_ms;

    char *clipboard_text;

    uint32_t held_keycode;
    char held_bytes[32];
    int held_bytes_len;
    int repeat_delay_ms;
    int repeat_rate_hz;
    long long next_repeat_time_ms;

    uint32_t active_bind_keycode;

    int inotify_fd;
    int inotify_wd;

    Tab *tabs[MAX_TABS];
    int num_tabs;
    int active_tab;
    int prefix_mode;
    char initial_cwd[PATH_MAX];
} Term;

static Term app = { .shm_fd = -1, .inotify_fd = -1, .inotify_wd = -1, .running = 1, .mod_ctrl_idx = XKB_MOD_INVALID, .mod_alt_idx = XKB_MOD_INVALID, .mod_shift_idx = XKB_MOD_INVALID };
static volatile sig_atomic_t g_child_exited = 0;

static void render(void);
static void refresh_ui(void);
static void create_buffer(void);
static void cleanup_buffer(void);
static void cleanup_shm(void);
static void update_font(void);
static void update_cursor_shape(uint32_t serial);
static const struct wl_callback_listener frame_listener;
static void clear_pane_history(Pane *p);
static void pane_mark_all_dirty(Pane *p);
static void layout_all_tabs(void);

static const double default_palette[16][3] = {
    { 0x5c/255.0, 0x4b/255.0, 0x4b/255.0 },
    { 0xe6/255.0, 0x7e/255.0, 0x80/255.0 },
    { 0x5c/255.0, 0x4b/255.0, 0x50/255.0 },
    { 0xe6/255.0, 0xa0/255.0, 0x80/255.0 },
    { 0xe6/255.0, 0x80/255.0, 0xa0/255.0 },
    { 0xe6/255.0, 0x80/255.0, 0xc0/255.0 },
    { 0xe6/255.0, 0x80/255.0, 0x80/255.0 },
    { 0xd3/255.0, 0xc6/255.0, 0xaa/255.0 },
    { 0x72/255.0, 0x5c/255.0, 0x5c/255.0 },
    { 0xf0/255.0, 0x94/255.0, 0x96/255.0 },
    { 0xf0/255.0, 0xa2/255.0, 0x94/255.0 },
    { 0xf0/255.0, 0xb5/255.0, 0x94/255.0 },
    { 0xf0/255.0, 0x94/255.0, 0xb5/255.0 },
    { 0xf0/255.0, 0x94/255.0, 0xd5/255.0 },
    { 0xf0/255.0, 0x94/255.0, 0x94/255.0 },
    { 0xf5/255.0, 0xe6/255.0, 0xe6/255.0 }
};

static inline int get_tabbar_height(void) {
    int fh = app.font_height > 0 ? app.font_height : 16;
    return fh + 6;
}

static inline int get_pane_sb_pad(const Pane *p) {
    return (p && p->pw > SCROLLBAR_WIDTH + 16) ? (SCROLLBAR_WIDTH + 6) : 0;
}

static inline long long get_time_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static void on_sigchld(int sig) {
    (void)sig;
    g_child_exited = 1;
}

static void rebuild_palette256(void) {
    for (int i = 0; i < 256; i++) {
        app.byte_to_double[i] = (double)i / 255.0;
    }
    for (int i = 0; i < 16; i++) {
        app.palette256[i][0] = app.palette[i][0];
        app.palette256[i][1] = app.palette[i][1];
        app.palette256[i][2] = app.palette[i][2];
    }
    for (int idx = 16; idx < 232; idx++) {
        int c = idx - 16;
        int ri = c / 36;
        int gi = (c % 36) / 6;
        int bi = c % 6;
        app.palette256[idx][0] = app.byte_to_double[ri ? ri * 40 + 55 : 0];
        app.palette256[idx][1] = app.byte_to_double[gi ? gi * 40 + 55 : 0];
        app.palette256[idx][2] = app.byte_to_double[bi ? bi * 40 + 55 : 0];
    }
    for (int idx = 232; idx < 256; idx++) {
        double v = app.byte_to_double[(idx - 232) * 10 + 8];
        app.palette256[idx][0] = v;
        app.palette256[idx][1] = v;
        app.palette256[idx][2] = v;
    }
    app.bg_rgb[0] = app.byte_to_double[(app.bg_color >> 16) & 0xFF];
    app.bg_rgb[1] = app.byte_to_double[(app.bg_color >> 8) & 0xFF];
    app.bg_rgb[2] = app.byte_to_double[app.bg_color & 0xFF];
    app.fg_rgb[0] = app.byte_to_double[(app.fg_color >> 16) & 0xFF];
    app.fg_rgb[1] = app.byte_to_double[(app.fg_color >> 8) & 0xFF];
    app.fg_rgb[2] = app.byte_to_double[app.fg_color & 0xFF];
}

static VTermScreenCell *ensure_row_cells(int cols) {
    if (cols <= 0) return NULL;
    if (app.render_row_cells_cap < cols) {
        VTermScreenCell *tmp = realloc(app.render_row_cells, sizeof(VTermScreenCell) * (size_t)cols);
        if (!tmp) return NULL;
        app.render_row_cells = tmp;
        app.render_row_cells_cap = cols;
    }
    return app.render_row_cells;
}

static int ensure_row_render_info(int cols) {
    if (cols <= 0) return 0;
    if (app.render_row_info_cap < cols) {
        double *tc = realloc(app.render_row_colors, sizeof(double) * 6 * (size_t)cols);
        if (!tc) return 0;
        app.render_row_colors = tc;
        uint8_t *tf = realloc(app.render_row_flags, sizeof(uint8_t) * (size_t)cols);
        if (!tf) return 0;
        app.render_row_flags = tf;
        app.render_row_info_cap = cols;
    }
    return 1;
}

static int ensure_sb_encode_buf(size_t needed) {
    if (needed <= app.sb_encode_cap) return 1;
    size_t new_cap = app.sb_encode_cap ? app.sb_encode_cap : 1024;
    while (new_cap < needed) new_cap *= 2;
    uint8_t *tmp = realloc(app.sb_encode_buf, new_cap);
    if (!tmp) return 0;
    app.sb_encode_buf = tmp;
    app.sb_encode_cap = new_cap;
    return 1;
}

static void free_binds(void) {
    if (!app.binds) return;
    for (int i = 0; i < app.binds_count; i++) {
        for (int a = 0; a < app.binds[i].actions_count; a++) {
            free(app.binds[i].actions[a]);
        }
        free(app.binds[i].actions);
    }
    free(app.binds);
    app.binds = NULL;
    app.binds_count = 0;
    app.binds_cap = 0;
}

static void pty_write_fd(int fd, const char *data, size_t len) {
    if (fd < 0 || !data || len == 0) return;
    size_t written = 0;
    int retries = 0;
    while (written < len) {
        ssize_t n = write(fd, data + written, len - written);
        if (n > 0) {
            written += (size_t)n;
            retries = 0;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            if (++retries > 50) break;
            usleep(1000);
        } else {
            break;
        }
    }
}

static Pane *active_pane(void) {
    if (app.num_tabs <= 0 || app.active_tab < 0 || app.active_tab >= app.num_tabs) return NULL;
    Tab *t = app.tabs[app.active_tab];
    if (!t || !t->active || t->active->type != NODE_LEAF) return NULL;
    return t->active->pane;
}

static int node_contains_pane(const Node *node, const Pane *p) {
    if (!node || !p) return 0;
    if (node->type == NODE_LEAF) return node->pane == p;
    return node_contains_pane(node->left, p) || node_contains_pane(node->right, p);
}

static int pane_in_active_tab(const Pane *p) {
    if (!p || app.num_tabs <= 0 || app.active_tab < 0 || app.active_tab >= app.num_tabs) return 0;
    return node_contains_pane(app.tabs[app.active_tab]->root, p);
}

static void get_pane_live_title(Pane *p, char *buf, size_t cap) {
    if (p && p->pty_master >= 0) {
        pid_t fg = tcgetpgrp(p->pty_master);
        if (fg > 0) {
            long long now = get_time_ms();
            if (fg == p->cached_fg_pid && p->cached_title[0] != '\0' && now - p->cached_title_ms < 200) {
                snprintf(buf, cap, "%s", p->cached_title);
                return;
            }
            char path[64], comm[64];
            snprintf(path, sizeof(path), "/proc/%d/comm", (int)fg);
            int fd = open(path, O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                ssize_t n = read(fd, comm, sizeof(comm) - 1);
                close(fd);
                if (n > 0) {
                    comm[n] = '\0';
                    size_t len = (size_t)n;
                    while (len > 0 && (comm[len - 1] == '\n' || comm[len - 1] == '\r')) {
                        comm[--len] = '\0';
                    }
                    if (comm[0] != '\0') {
                        p->cached_fg_pid = fg;
                        p->cached_title_ms = now;
                        snprintf(p->cached_title, sizeof(p->cached_title), "%s", comm);
                        snprintf(buf, cap, "%s", comm);
                        return;
                    }
                }
            }
        }
    }
    snprintf(buf, cap, "%s", (p && p->title[0]) ? p->title : "sh");
}

static void get_pane_cwd(const Pane *p, char *buf, size_t cap) {
    if (p && p->pid > 0) {
        char proc_path[64];
        snprintf(proc_path, sizeof(proc_path), "/proc/%d/cwd", (int)p->pid);
        ssize_t n = readlink(proc_path, buf, cap - 1);
        if (n > 0) {
            buf[n] = '\0';
            return;
        }
    }
    snprintf(buf, cap, "%s", app.initial_cwd);
}

static inline int ucs4_to_utf8(uint32_t ch, char *out) {
    if (ch == 0) {
        out[0] = ' ';
        return 1;
    }
    if (ch < 0x80) {
        out[0] = (char)ch;
        return 1;
    } else if (ch < 0x800) {
        out[0] = (char)(0xC0 | (ch >> 6));
        out[1] = (char)(0x80 | (ch & 0x3F));
        return 2;
    } else if (ch < 0x10000) {
        out[0] = (char)(0xE0 | (ch >> 12));
        out[1] = (char)(0x80 | ((ch >> 6) & 0x3F));
        out[2] = (char)(0x80 | (ch & 0x3F));
        return 3;
    } else if (ch <= 0x10FFFF) {
        out[0] = (char)(0xF0 | (ch >> 18));
        out[1] = (char)(0x80 | ((ch >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((ch >> 6) & 0x3F));
        out[3] = (char)(0x80 | (ch & 0x3F));
        return 4;
    }
    out[0] = ' ';
    return 1;
}

static inline int get_cell_str(const VTermScreenCell *cell, char *out) {
    if (!cell->chars[0]) {
        out[0] = ' ';
        out[1] = '\0';
        return 1;
    }
    int len = 0;
    for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell->chars[i]; i++) {
        if (cell->chars[i] == (uint32_t)-1) break;
        len += ucs4_to_utf8(cell->chars[i], out + len);
    }
    if (len == 0) {
        out[0] = ' ';
        len = 1;
    }
    out[len] = '\0';
    return len;
}

static inline int get_cell_width(const VTermScreenCell *cell) {
    if (!cell->chars[0] || cell->chars[0] == ' ' || cell->chars[0] == (uint32_t)-1) return 1;
    return (cell->width == 2) ? 2 : 1;
}

static inline SbLine *sb_line_at(const Pane *p, int logical_idx) {
    int phys = (p->scrollback_head + logical_idx) % p->scrollback_cap;
    return &p->sb_lines[phys];
}

static void decode_scrollback_line(const SbLine *line, VTermScreenCell *cells_out, int out_cols) {
    VTermScreenCell blank;
    memset(&blank, 0, sizeof(blank));
    blank.chars[0] = ' ';
    blank.width = 1;
    blank.fg.type = VTERM_COLOR_DEFAULT_FG;
    blank.bg.type = VTERM_COLOR_DEFAULT_BG;
    for (int c = 0; c < out_cols; c++) {
        cells_out[c] = blank;
    }
    if (!line || !line->data || line->data_len == 0) return;

    VTermScreenCell cur;
    memset(&cur, 0, sizeof(cur));
    cur.width = 1;
    cur.fg.type = VTERM_COLOR_DEFAULT_FG;
    cur.bg.type = VTERM_COLOR_DEFAULT_BG;

    uint32_t pos = 0;
    int col = 0;
    const uint8_t *d = line->data;
    uint32_t dlen = line->data_len;

    while (pos < dlen && col < out_cols) {
        uint8_t b = d[pos++];
        if (b == 0x01) {
            if (pos >= dlen) break;
            uint8_t flags = d[pos++];
            cur.attrs.reverse   = (flags & 0x01) ? 1 : 0;
            cur.attrs.underline = (flags & 0x02) ? 1 : 0;
            cur.attrs.strike    = (flags & 0x04) ? 1 : 0;
            uint8_t fg_t = (flags >> 3) & 0x03;
            uint8_t bg_t = (flags >> 5) & 0x03;
            if (fg_t == 0) {
                cur.fg.type = VTERM_COLOR_DEFAULT_FG;
            } else if (fg_t == 1) {
                if (pos >= dlen) break;
                cur.fg.type = VTERM_COLOR_INDEXED;
                cur.fg.indexed.idx = d[pos++];
            } else if (fg_t == 2) {
                if (pos + 3 > dlen) break;
                cur.fg.type = VTERM_COLOR_RGB;
                cur.fg.rgb.red   = d[pos++];
                cur.fg.rgb.green = d[pos++];
                cur.fg.rgb.blue  = d[pos++];
            }
            if (bg_t == 0) {
                cur.bg.type = VTERM_COLOR_DEFAULT_BG;
            } else if (bg_t == 1) {
                if (pos >= dlen) break;
                cur.bg.type = VTERM_COLOR_INDEXED;
                cur.bg.indexed.idx = d[pos++];
            } else if (bg_t == 2) {
                if (pos + 3 > dlen) break;
                cur.bg.type = VTERM_COLOR_RGB;
                cur.bg.rgb.red   = d[pos++];
                cur.bg.rgb.green = d[pos++];
                cur.bg.rgb.blue  = d[pos++];
            }
        } else if (b == 0x02) {
            if (pos >= dlen) break;
            uint8_t cnt = d[pos++];
            for (uint8_t k = 0; k < cnt && col < out_cols; k++, col++) {
                cells_out[col] = cur;
                cells_out[col].chars[0] = ' ';
                cells_out[col].width = 1;
            }
        } else if (b == 0x03) {
            if (pos >= dlen) break;
            uint8_t meta = d[pos++];
            if (meta & 0x20) {
                cells_out[col] = cur;
                cells_out[col].chars[0] = (uint32_t)-1;
                cells_out[col].width = 1;
                col++;
            } else {
                int w = (meta & 0x01) ? 2 : 1;
                int nchars = (meta >> 1) & 0x0F;
                if (nchars > VTERM_MAX_CHARS_PER_CELL) nchars = VTERM_MAX_CHARS_PER_CELL;
                cells_out[col] = cur;
                cells_out[col].width = (char)w;
                for (int ci = 0; ci < nchars; ci++) {
                    if (pos + 4 > dlen) break;
                    uint32_t cp;
                    memcpy(&cp, d + pos, 4);
                    pos += 4;
                    cells_out[col].chars[ci] = cp;
                }
                col++;
            }
        } else if (b >= 0x20 && b <= 0x7E) {
            cells_out[col] = cur;
            cells_out[col].chars[0] = b;
            cells_out[col].width = 1;
            col++;
        } else if (b >= 0xC2) {
            uint32_t cp = ' ';
            if ((b & 0xE0) == 0xC0 && pos < dlen) {
                cp = ((uint32_t)(b & 0x1F) << 6) | (d[pos++] & 0x3F);
            } else if ((b & 0xF0) == 0xE0 && pos + 1 < dlen) {
                cp = ((uint32_t)(b & 0x0F) << 12) | ((uint32_t)(d[pos] & 0x3F) << 6) | (d[pos + 1] & 0x3F);
                pos += 2;
            } else if ((b & 0xF8) == 0xF0 && pos + 2 < dlen) {
                cp = ((uint32_t)(b & 0x07) << 18) | ((uint32_t)(d[pos] & 0x3F) << 12) |
                     ((uint32_t)(d[pos + 1] & 0x3F) << 6) | (d[pos + 2] & 0x3F);
                pos += 3;
            }
            cells_out[col] = cur;
            cells_out[col].chars[0] = cp;
            cells_out[col].width = 1;
            col++;
        }
    }
}

static void get_scrollback_line(const Pane *p, int line_idx, VTermScreenCell *cells_out, int out_cols) {
    if (!p || line_idx < 0 || line_idx >= p->scrollback_count || !p->sb_lines) {
        decode_scrollback_line(NULL, cells_out, out_cols);
        return;
    }
    decode_scrollback_line(sb_line_at(p, line_idx), cells_out, out_cols);
}

static void get_abs_line_cells(const Pane *p, int abs_line, VTermScreenCell *cells_out, int out_cols) {
    if (!p || abs_line < 0) {
        get_scrollback_line(p, -1, cells_out, out_cols);
        return;
    }
    if (abs_line < p->scrollback_count) {
        get_scrollback_line(p, abs_line, cells_out, out_cols);
        return;
    }
    int vt_row = abs_line - p->scrollback_count;
    if (vt_row >= 0 && vt_row < p->rows) {
        for (int c = 0; c < out_cols; c++) {
            if (c < p->cols) {
                vterm_screen_get_cell(p->vtscreen, (VTermPos){vt_row, c}, &cells_out[c]);
            } else {
                memset(&cells_out[c], 0, sizeof(VTermScreenCell));
                cells_out[c].chars[0] = ' ';
                cells_out[c].width = 1;
            }
        }
    } else {
        get_scrollback_line(p, -1, cells_out, out_cols);
    }
}

static int pango_x_to_col(const Pane *p, int target_row, double mouse_x_rel) {
    if (!p || p->cols <= 0) return 0;
    if (target_row < 0) target_row = 0;
    if (target_row >= p->rows) target_row = p->rows - 1;
    if (mouse_x_rel < 0) return 0;

    int fw = app.font_width > 0 ? app.font_width : 8;
    int abs_line = p->scrollback_count + (target_row - p->scrollback_offset);
    VTermScreenCell *row_cells = ensure_row_cells(p->cols);
    if (!row_cells) return 0;
    get_abs_line_cells(p, abs_line, row_cells, p->cols);

    double current_x = 0;
    for (int c = 0; c < p->cols; c++) {
        int cell_w = get_cell_width(&row_cells[c]);
        double next_x = current_x + (double)(fw * cell_w);
        if (mouse_x_rel >= current_x && mouse_x_rel < next_x) {
            return c;
        }
        current_x = next_x;
        if (cell_w == 2) c++;
        if (current_x > p->pw) break;
    }
    return p->cols - 1;
}

static void mouse_to_abs_pos(const Pane *p, double mx, double my, int *out_line, int *out_col) {
    int fh = app.font_height > 0 ? app.font_height : 16;
    int row = (int)((my - p->py) / fh);
    if (row < 0) row = 0;
    if (row >= p->rows) row = p->rows - 1;
    int col = pango_x_to_col(p, row, mx - p->px);
    if (col < 0) col = 0;
    if (col >= p->cols) col = p->cols - 1;
    int abs_line = p->scrollback_count + (row - p->scrollback_offset);
    if (abs_line < 0) abs_line = 0;
    int max_line = p->scrollback_count + p->rows - 1;
    if (abs_line > max_line) abs_line = max_line;
    *out_line = abs_line;
    *out_col = col;
}

static void get_normalized_selection(const Pane *p, int *s_line, int *s_col, int *e_line, int *e_col) {
    if (p->sel_start_line < p->sel_end_line ||
        (p->sel_start_line == p->sel_end_line && p->sel_start_col <= p->sel_end_col)) {
        *s_line = p->sel_start_line;
        *s_col  = p->sel_start_col;
        *e_line = p->sel_end_line;
        *e_col  = p->sel_end_col;
    } else {
        *s_line = p->sel_end_line;
        *s_col  = p->sel_end_col;
        *e_line = p->sel_start_line;
        *e_col  = p->sel_start_col;
    }
}

static int is_cell_selected(const Pane *p, int abs_line, int col, int s_line, int s_col, int e_line, int e_col) {
    if (!p->sel_active) return 0;
    if (abs_line < s_line || abs_line > e_line) return 0;
    if (s_line == e_line) return (col >= s_col && col <= e_col);
    if (abs_line == s_line) return (col >= s_col);
    if (abs_line == e_line) return (col <= e_col);
    return 1;
}

static void data_source_target(void *data, struct wl_data_source *source, const char *mime_type) {
    (void)data; (void)source; (void)mime_type;
}

static void data_source_send(void *data, struct wl_data_source *source, const char *mime_type, int32_t fd) {
    (void)data; (void)source; (void)mime_type;
    if (app.clipboard_text) {
        size_t len = strlen(app.clipboard_text);
        size_t sent = 0;
        while (sent < len) {
            ssize_t n = write(fd, app.clipboard_text + sent, len - sent);
            if (n > 0) sent += (size_t)n;
            else if (n < 0 && errno == EINTR) continue;
            else break;
        }
    }
    close(fd);
}

static void data_source_cancelled(void *data, struct wl_data_source *source) {
    (void)data;
    if (app.data_source == source) app.data_source = NULL;
    wl_data_source_destroy(source);
}

static const struct wl_data_source_listener data_source_listener = {
    .target    = data_source_target,
    .send      = data_source_send,
    .cancelled = data_source_cancelled,
};

static void copy_to_clipboard(const char *text, uint32_t serial) {
    if (!text || !*text) return;
    free(app.clipboard_text);
    app.clipboard_text = strdup(text);
    if (!app.data_device_manager || !app.data_device) return;
    if (app.data_source) {
        wl_data_source_destroy(app.data_source);
        app.data_source = NULL;
    }
    app.data_source = wl_data_device_manager_create_data_source(app.data_device_manager);
    if (!app.data_source) return;
    wl_data_source_add_listener(app.data_source, &data_source_listener, NULL);
    wl_data_source_offer(app.data_source, "text/plain;charset=utf-8");
    wl_data_source_offer(app.data_source, "text/plain");
    wl_data_source_offer(app.data_source, "UTF8_STRING");
    wl_data_device_set_selection(app.data_device, app.data_source, serial);
    wl_display_flush(app.display);
}

static void copy_selection_to_clipboard(const Pane *p, uint32_t serial) {
    if (!p || !p->sel_active) return;
    int s_line, s_col, e_line, e_col;
    get_normalized_selection(p, &s_line, &s_col, &e_line, &e_col);
    if (e_line < s_line) return;

    int num_lines = e_line - s_line + 1;
    size_t cap = (size_t)num_lines * (size_t)(p->cols + 2) + 64;
    char *out = malloc(cap);
    if (!out) return;
    size_t out_len = 0;

    VTermScreenCell *row_cells = ensure_row_cells(p->cols);
    if (!row_cells) {
        free(out);
        return;
    }

    for (int line = s_line; line <= e_line; line++) {
        get_abs_line_cells(p, line, row_cells, p->cols);

        int c_start = (line == s_line) ? s_col : 0;
        int c_end   = (line == e_line) ? e_col : (p->cols - 1);
        if (c_start < 0) c_start = 0;
        if (c_end >= p->cols) c_end = p->cols - 1;

        size_t line_start = out_len;
        for (int c = c_start; c <= c_end; c++) {
            if (row_cells[c].chars[0] == (uint32_t)-1) continue;
            char utf8[32] = {0};
            int len = get_cell_str(&row_cells[c], utf8);
            if (out_len + (size_t)len + 4 >= cap) {
                cap *= 2;
                char *tmp = realloc(out, cap);
                if (!tmp) break;
                out = tmp;
            }
            memcpy(out + out_len, utf8, (size_t)len);
            out_len += (size_t)len;
            if (get_cell_width(&row_cells[c]) == 2) c++;
        }

        while (out_len > line_start && out[out_len - 1] == ' ') {
            out_len--;
        }

        if (line < e_line) {
            out[out_len++] = '\n';
        }
    }

    out[out_len] = '\0';

    if (out_len > 0) {
        copy_to_clipboard(out, serial);
    }
    free(out);
}

static inline int jsmntyeq(const char *json, const jsmntok_t *tok, const char *s) {
    return (tok->type == JSMN_STRING && (int)strlen(s) == tok->end - tok->start &&
            strncmp(json + tok->start, s, (size_t)(tok->end - tok->start)) == 0);
}

static inline uint32_t parse_hex_color(const char *str) {
    if (*str == '#') str++;
    return (uint32_t)strtol(str, NULL, 16);
}

static void strip_json_comments(char *buf) {
    int in_string = 0, in_line = 0, in_block = 0;
    for (int i = 0; buf[i] != '\0'; i++) {
        if (in_line) {
            if (buf[i] == '\n') in_line = 0;
            buf[i] = ' ';
            continue;
        }
        if (in_block) {
            if (buf[i] == '*' && buf[i+1] == '/') {
                buf[i] = buf[i+1] = ' ';
                in_block = 0;
                i++;
            } else {
                buf[i] = ' ';
            }
            continue;
        }
        if (!in_string) {
            if (buf[i] == '/' && buf[i+1] == '/') {
                buf[i] = buf[i+1] = ' ';
                in_line = 1;
                i++;
                continue;
            }
            if (buf[i] == '/' && buf[i+1] == '*') {
                buf[i] = buf[i+1] = ' ';
                in_block = 1;
                i++;
                continue;
            }
        }
        if (buf[i] == '"' && (i == 0 || buf[i-1] != '\\')) {
            in_string = !in_string;
        }
    }
}

static void free_pane_scrollback(Pane *p) {
    if (!p || !p->sb_lines) return;
    for (int i = 0; i < p->scrollback_cap; i++) {
        free(p->sb_lines[i].data);
    }
    free(p->sb_lines);
    p->sb_lines = NULL;
    p->scrollback_cap = 0;
    p->scrollback_count = 0;
    p->scrollback_head = 0;
    p->scrollback_offset = 0;
}

static void clear_pane_history(Pane *p) {
    if (!p) return;
    free_pane_scrollback(p);
    p->sel_active = 0;
    p->sel_dragging = 0;
    if (app.sel_pane == p) app.sel_pane = NULL;
    if (p->vtscreen) vterm_screen_reset(p->vtscreen, 1);
    pane_mark_all_dirty(p);
    app.full_redraw = 1;
    trim_heap_memory();
    refresh_ui();
}

static void add_keybind(KeyBind *kb) {
    if (app.binds_count >= MAX_CUSTOM_BINDS) return;
    if (app.binds_count >= app.binds_cap) {
        int new_cap = app.binds_cap == 0 ? 8 : app.binds_cap * 2;
        if (new_cap > MAX_CUSTOM_BINDS) new_cap = MAX_CUSTOM_BINDS;
        KeyBind *tmp = realloc(app.binds, (size_t)new_cap * sizeof(KeyBind));
        if (!tmp) return;
        app.binds = tmp;
        app.binds_cap = new_cap;
    }
    app.binds[app.binds_count++] = *kb;
}

static void load_config(void) {
    char path[1024];
    const char *home = getenv("HOME");
    snprintf(path, sizeof(path), "%s/.config/l/config.json", home ? home : "/root");

    free(app.font_family);
    free(app.font_name);
    free(app.shell);
    free_binds();

    app.font_family = strdup(DEFAULT_FONT_NAME);
    app.font_size = DEFAULT_FONT_SIZE;
    app.bg_color = 0x282828;
    app.fg_color = 0xd3c6aa;
    app.padding_x = 6;
    app.padding_y = 6;
    app.shell = strdup("es");
    memcpy(app.palette, default_palette, sizeof(default_palette));
    rebuild_palette256();

    FILE *f = fopen(path, "r");
    if (!f) {
        char dirpath[1024];
        snprintf(dirpath, sizeof(dirpath), "%s/.config/l", home ? home : "/root");
        mkdir(dirpath, 0755);
        FILE *df = fopen(path, "w");
        if (df) {
            fprintf(df, "{\n  \"font_family\": \"DepartureMono\",\n  \"font_size\": 12,\n  \"bg_color\": \"#282828\",\n  \"fg_color\": \"#d3c6aa\",\n  \"padding_x\": 6,\n  \"padding_y\": 6,\n  \"shell\": \"es\",\n  \"binds\": [\n    { \"key\": \"equal\", \"mods\": \"ctrl\", \"action\": \"font_increase\" },\n    { \"key\": \"minus\", \"mods\": \"ctrl\", \"action\": \"font_decrease\" }\n  ]\n}\n");
            fclose(df);
        }
        f = fopen(path, "r");
        if (!f) {
            char full_font[128];
            snprintf(full_font, sizeof(full_font), "%s %d", app.font_family, app.font_size);
            app.font_name = strdup(full_font);
            return;
        }
    }

    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len <= 0) {
        fclose(f);
        char full_font[128];
        snprintf(full_font, sizeof(full_font), "%s %d", app.font_family, app.font_size);
        app.font_name = strdup(full_font);
        return;
    }
    char *buf = malloc((size_t)len + 1);
    if (!buf) {
        fclose(f);
        char full_font[128];
        snprintf(full_font, sizeof(full_font), "%s %d", app.font_family, app.font_size);
        app.font_name = strdup(full_font);
        return;
    }
    size_t nread = fread(buf, 1, (size_t)len, f);
    buf[nread] = '\0';
    fclose(f);

    strip_json_comments(buf);
    jsmn_parser p;
    jsmntok_t t[1024];
    jsmn_init(&p);
    int r = jsmn_parse(&p, buf, nread, t, sizeof(t) / sizeof(t[0]));

    if (r > 0 && t[0].type == JSMN_OBJECT) {
        for (int i = 1; i < r; i++) {
            if (jsmntyeq(buf, &t[i], "font_family") && i + 1 < r) {
                free(app.font_family);
                app.font_family = strndup(buf + t[i+1].start, (size_t)(t[i+1].end - t[i+1].start));
                i++;
            } else if (jsmntyeq(buf, &t[i], "font_size") && i + 1 < r) {
                app.font_size = atoi(buf + t[i+1].start);
                i++;
            } else if (jsmntyeq(buf, &t[i], "bg_color") && i + 1 < r) {
                char *col = strndup(buf + t[i+1].start, (size_t)(t[i+1].end - t[i+1].start));
                app.bg_color = parse_hex_color(col);
                free(col);
                i++;
            } else if (jsmntyeq(buf, &t[i], "fg_color") && i + 1 < r) {
                char *col = strndup(buf + t[i+1].start, (size_t)(t[i+1].end - t[i+1].start));
                app.fg_color = parse_hex_color(col);
                free(col);
                i++;
            } else if (jsmntyeq(buf, &t[i], "padding_x") && i + 1 < r) {
                app.padding_x = atoi(buf + t[i+1].start);
                i++;
            } else if (jsmntyeq(buf, &t[i], "padding_y") && i + 1 < r) {
                app.padding_y = atoi(buf + t[i+1].start);
                i++;
            } else if (jsmntyeq(buf, &t[i], "shell") && i + 1 < r) {
                free(app.shell);
                app.shell = strndup(buf + t[i+1].start, (size_t)(t[i+1].end - t[i+1].start));
                i++;
            } else if (jsmntyeq(buf, &t[i], "binds") && i + 1 < r && t[i+1].type == JSMN_ARRAY) {
                int array_size = t[i+1].size;
                int idx = i + 2;
                for (int b = 0; b < array_size && app.binds_count < MAX_CUSTOM_BINDS; b++) {
                    if (idx >= r) break;
                    if (t[idx].type == JSMN_OBJECT) {
                        int obj_size = t[idx].size;
                        idx++;
                        char *k_str = NULL;
                        char *m_str = NULL;
                        KeyBind kb = {0};
                        char *tmp_actions[MAX_ACTIONS_PER_BIND];
                        int tmp_count = 0;

                        for (int o = 0; o < obj_size; o++) {
                            if (idx >= r) break;
                            if (jsmntyeq(buf, &t[idx], "key") && idx + 1 < r) {
                                free(k_str);
                                k_str = strndup(buf + t[idx+1].start, (size_t)(t[idx+1].end - t[idx+1].start));
                                idx += 2;
                            } else if (jsmntyeq(buf, &t[idx], "mods") && idx + 1 < r) {
                                free(m_str);
                                m_str = strndup(buf + t[idx+1].start, (size_t)(t[idx+1].end - t[idx+1].start));
                                idx += 2;
                            } else if (jsmntyeq(buf, &t[idx], "action") && idx + 1 < r) {
                                if (t[idx+1].type == JSMN_STRING && tmp_count < MAX_ACTIONS_PER_BIND) {
                                    tmp_actions[tmp_count++] = strndup(buf + t[idx+1].start, (size_t)(t[idx+1].end - t[idx+1].start));
                                }
                                idx += 2;
                            } else if (jsmntyeq(buf, &t[idx], "actions") && idx + 1 < r && t[idx+1].type == JSMN_ARRAY) {
                                int acts_count = t[idx+1].size;
                                idx += 2;
                                for (int a = 0; a < acts_count; a++) {
                                    if (idx < r && t[idx].type == JSMN_STRING && tmp_count < MAX_ACTIONS_PER_BIND) {
                                        tmp_actions[tmp_count++] = strndup(buf + t[idx].start, (size_t)(t[idx].end - t[idx].start));
                                    }
                                    idx++;
                                }
                            } else {
                                idx += 2;
                            }
                        }
                        if (k_str && tmp_count > 0) {
                            kb.sym = xkb_keysym_from_name(k_str, XKB_KEYSYM_NO_FLAGS);
                            if (m_str) {
                                if (strstr(m_str, "ctrl")) kb.need_ctrl = 1;
                                if (strstr(m_str, "shift")) kb.need_shift = 1;
                                if (strstr(m_str, "alt")) kb.need_alt = 1;
                            }
                            kb.actions = malloc((size_t)tmp_count * sizeof(char *));
                            if (kb.actions) {
                                memcpy(kb.actions, tmp_actions, (size_t)tmp_count * sizeof(char *));
                                kb.actions_count = (uint8_t)tmp_count;
                                add_keybind(&kb);
                            } else {
                                for (int a = 0; a < tmp_count; a++) free(tmp_actions[a]);
                            }
                        } else {
                            for (int a = 0; a < tmp_count; a++) free(tmp_actions[a]);
                        }
                        free(k_str);
                        free(m_str);
                    } else {
                        idx++;
                    }
                }
                i = idx - 1;
            }
        }
    }
    rebuild_palette256();
    char full_font[128];
    snprintf(full_font, sizeof(full_font), "%s %d", app.font_family, app.font_size);
    app.font_name = strdup(full_font);
    free(buf);
}

static void pane_ensure_dirty(Pane *p) {
    if (!p || p->rows <= 0) return;
    if (p->dirty_rows_cap < p->rows) {
        uint8_t *tmp = realloc(p->dirty_rows, (size_t)p->rows);
        if (!tmp) return;
        p->dirty_rows = tmp;
        p->dirty_rows_cap = p->rows;
        memset(p->dirty_rows, 1, (size_t)p->rows);
        p->full_redraw = 1;
    }
}

static void pane_mark_all_dirty(Pane *p) {
    if (!p) return;
    pane_ensure_dirty(p);
    if (p->dirty_rows && p->dirty_rows_cap >= p->rows) {
        memset(p->dirty_rows, 1, (size_t)p->rows);
    }
    p->full_redraw = 1;
}

static void pane_mark_row_dirty(Pane *p, int row) {
    if (!p || row < 0 || row >= p->rows) return;
    pane_ensure_dirty(p);
    if (p->dirty_rows && row < p->dirty_rows_cap) {
        p->dirty_rows[row] = 1;
    }
}

static void pane_mark_rect_dirty(Pane *p, int start_row, int end_row) {
    if (!p || p->rows <= 0) return;
    if (start_row < 0) start_row = 0;
    if (end_row > p->rows) end_row = p->rows;
    if (start_row >= end_row) return;
    pane_ensure_dirty(p);
    if (p->dirty_rows && end_row <= p->dirty_rows_cap) {
        memset(p->dirty_rows + start_row, 1, (size_t)(end_row - start_row));
    }
}

static int term_damage(VTermRect rect, void *user) {
    Pane *p = (Pane *)user;
    if (!p) return 1;
    if (p->scrollback_offset == 0) {
        pane_mark_rect_dirty(p, rect.start_row, rect.end_row);
    }
    if (pane_in_active_tab(p)) app.needs_render = 1;
    return 1;
}

static int term_movecursor(VTermPos pos, VTermPos oldpos, int visible, void *user) {
    (void)visible;
    Pane *p = (Pane *)user;
    if (!p) return 1;
    if (p->scrollback_offset == 0) {
        pane_mark_row_dirty(p, oldpos.row);
        pane_mark_row_dirty(p, pos.row);
    }
    if (pane_in_active_tab(p)) app.needs_render = 1;
    return 1;
}

static int term_settermprop(VTermProp prop, VTermValue *val, void *user) {
    Pane *p = (Pane *)user;
    if (!p) return 0;
    if (prop == VTERM_PROP_CURSORSHAPE) {
        p->cursor_shape = (val->number >= 3) ? 2 : (val->number == 2 ? 1 : 0);
        if (p->last_cursor_valid) pane_mark_row_dirty(p, p->last_cursor_pos.row);
        if (pane_in_active_tab(p)) app.needs_render = 1;
        return 1;
    }
    if (prop == VTERM_PROP_ALTSCREEN) {
        p->is_altscreen = val->boolean ? 1 : 0;
        p->scrollback_offset = 0;
        p->sel_active = 0;
        p->sel_dragging = 0;
        if (app.sel_pane == p) app.sel_pane = NULL;
        pane_mark_all_dirty(p);
        if (pane_in_active_tab(p)) {
            app.full_redraw = 1;
            app.needs_render = 1;
        }
        return 1;
    }
    if (prop == VTERM_PROP_MOUSE) {
        p->mouse_reporting = (val->number != 0) ? 1 : 0;
        return 1;
    }
    return 0;
}

static inline uint8_t norm_fg_type(const VTermColor *c) {
    if (c->type == VTERM_COLOR_INDEXED) return 1;
    if (c->type == VTERM_COLOR_RGB) return 2;
    return 0;
}

static inline uint8_t norm_bg_type(const VTermColor *c) {
    if (VTERM_COLOR_IS_DEFAULT_BG(c)) return 0;
    if (c->type == VTERM_COLOR_INDEXED) return 1;
    if (c->type == VTERM_COLOR_RGB) return 2;
    return 0;
}

static inline int same_cell_style(const VTermScreenCell *a, const VTermScreenCell *b) {
    if (a->attrs.reverse != b->attrs.reverse ||
        a->attrs.underline != b->attrs.underline ||
        a->attrs.strike != b->attrs.strike) return 0;
    uint8_t afg = norm_fg_type(&a->fg), bfg = norm_fg_type(&b->fg);
    if (afg != bfg) return 0;
    if (afg == 1 && a->fg.indexed.idx != b->fg.indexed.idx) return 0;
    if (afg == 2 && (a->fg.rgb.red != b->fg.rgb.red || a->fg.rgb.green != b->fg.rgb.green || a->fg.rgb.blue != b->fg.rgb.blue)) return 0;
    uint8_t abg = norm_bg_type(&a->bg), bbg = norm_bg_type(&b->bg);
    if (abg != bbg) return 0;
    if (abg == 1 && a->bg.indexed.idx != b->bg.indexed.idx) return 0;
    if (abg == 2 && (a->bg.rgb.red != b->bg.rgb.red || a->bg.rgb.green != b->bg.rgb.green || a->bg.rgb.blue != b->bg.rgb.blue)) return 0;
    return 1;
}

static int term_sb_pushline(int cols, const VTermScreenCell *cells, void *user) {
    Pane *p = (Pane *)user;
    if (!p || cols <= 0 || !cells) return 0;

    int effective_cols = cols;
    while (effective_cols > 0) {
        const VTermScreenCell *c = &cells[effective_cols - 1];
        int empty_ch = (c->chars[0] == 0 || c->chars[0] == ' ');
        int plain_attrs = (!c->attrs.reverse && !c->attrs.underline && !c->attrs.strike);
        int default_bg = VTERM_COLOR_IS_DEFAULT_BG(&c->bg);
        if (empty_ch && plain_attrs && default_bg) {
            effective_cols--;
        } else {
            break;
        }
    }

    size_t max_bytes = (size_t)effective_cols * (12 + 4 * VTERM_MAX_CHARS_PER_CELL) + 16;
    if (!ensure_sb_encode_buf(max_bytes)) return 0;

    uint8_t *eb = app.sb_encode_buf;
    size_t epos = 0;

    VTermScreenCell cur;
    memset(&cur, 0, sizeof(cur));
    cur.fg.type = VTERM_COLOR_DEFAULT_FG;
    cur.bg.type = VTERM_COLOR_DEFAULT_BG;

    for (int c = 0; c < effective_cols; c++) {
        const VTermScreenCell *cell = &cells[c];
        if (cell->chars[0] == (uint32_t)-1) {
            eb[epos++] = 0x03;
            eb[epos++] = 0x20;
            continue;
        }

        if (!same_cell_style(cell, &cur)) {
            uint8_t fg_t = norm_fg_type(&cell->fg);
            uint8_t bg_t = norm_bg_type(&cell->bg);
            uint8_t flags = (cell->attrs.reverse ? 0x01 : 0) |
                            (cell->attrs.underline ? 0x02 : 0) |
                            (cell->attrs.strike ? 0x04 : 0) |
                            (uint8_t)((fg_t & 0x03) << 3) |
                            (uint8_t)((bg_t & 0x03) << 5);
            eb[epos++] = 0x01;
            eb[epos++] = flags;
            if (fg_t == 1) {
                eb[epos++] = cell->fg.indexed.idx;
            } else if (fg_t == 2) {
                eb[epos++] = cell->fg.rgb.red;
                eb[epos++] = cell->fg.rgb.green;
                eb[epos++] = cell->fg.rgb.blue;
            }
            if (bg_t == 1) {
                eb[epos++] = cell->bg.indexed.idx;
            } else if (bg_t == 2) {
                eb[epos++] = cell->bg.rgb.red;
                eb[epos++] = cell->bg.rgb.green;
                eb[epos++] = cell->bg.rgb.blue;
            }
            cur = *cell;
        }

        uint32_t ch0 = cell->chars[0] ? cell->chars[0] : ' ';
        int w = (cell->width == 2) ? 2 : 1;
        int simple_char = (w == 1 && (cell->chars[1] == 0 || cell->chars[1] == (uint32_t)-1));

        if (simple_char && ch0 == ' ') {
            int run = 1;
            while (c + run < effective_cols && run < 255) {
                const VTermScreenCell *nc = &cells[c + run];
                uint32_t nch = nc->chars[0] ? nc->chars[0] : ' ';
                if (nch != ' ' || nc->width == 2 ||
                    (nc->chars[1] != 0 && nc->chars[1] != (uint32_t)-1) ||
                    !same_cell_style(nc, &cur)) {
                    break;
                }
                run++;
            }
            if (run >= 3) {
                eb[epos++] = 0x02;
                eb[epos++] = (uint8_t)run;
                c += run - 1;
            } else {
                eb[epos++] = ' ';
            }
        } else if (simple_char && ch0 >= 0x21 && ch0 <= 0x7E) {
            eb[epos++] = (uint8_t)ch0;
        } else if (simple_char && ch0 >= 0x80 && ch0 <= 0x10FFFF) {
            epos += (size_t)ucs4_to_utf8(ch0, (char *)(eb + epos));
        } else {
            int nchars = 0;
            while (nchars < VTERM_MAX_CHARS_PER_CELL && cell->chars[nchars] &&
                   cell->chars[nchars] != (uint32_t)-1) {
                nchars++;
            }
            if (nchars == 0) nchars = 1;
            eb[epos++] = 0x03;
            eb[epos++] = (uint8_t)((w == 2 ? 0x01 : 0) | ((nchars & 0x0F) << 1));
            for (int ci = 0; ci < nchars; ci++) {
                uint32_t cp = cell->chars[ci] ? cell->chars[ci] : ' ';
                memcpy(eb + epos, &cp, 4);
                epos += 4;
            }
        }
    }

    SbLine *slot = NULL;
    if (p->scrollback_count >= MAX_SCROLLBACK) {
        slot = &p->sb_lines[p->scrollback_head];
        p->scrollback_head = (p->scrollback_head + 1) % p->scrollback_cap;
        if (p->sel_active) {
            p->sel_start_line--;
            p->sel_end_line--;
            if (p->sel_start_line < 0) p->sel_start_line = 0;
            if (p->sel_end_line < 0) p->sel_end_line = 0;
        }
    } else {
        if (p->scrollback_count >= p->scrollback_cap) {
            int old_cap = p->scrollback_cap;
            int new_cap = old_cap == 0 ? SB_INIT_CAP : old_cap * 2;
            if (new_cap > MAX_SCROLLBACK) new_cap = MAX_SCROLLBACK;
            SbLine *new_lines = malloc((size_t)new_cap * sizeof(SbLine));
            if (!new_lines) return 0;
            if (p->sb_lines && p->scrollback_count > 0) {
                int first_part = old_cap - p->scrollback_head;
                if (first_part >= p->scrollback_count) {
                    memcpy(new_lines, p->sb_lines + p->scrollback_head,
                           (size_t)p->scrollback_count * sizeof(SbLine));
                } else {
                    memcpy(new_lines, p->sb_lines + p->scrollback_head,
                           (size_t)first_part * sizeof(SbLine));
                    memcpy(new_lines + first_part, p->sb_lines,
                           (size_t)(p->scrollback_count - first_part) * sizeof(SbLine));
                }
            }
            memset(new_lines + p->scrollback_count, 0,
                   (size_t)(new_cap - p->scrollback_count) * sizeof(SbLine));
            free(p->sb_lines);
            p->sb_lines = new_lines;
            p->scrollback_cap = new_cap;
            p->scrollback_head = 0;
        }
        int phys = (p->scrollback_head + p->scrollback_count) % p->scrollback_cap;
        slot = &p->sb_lines[phys];
        p->scrollback_count++;
    }

    if (epos == 0) {
        free(slot->data);
        slot->data = NULL;
        slot->data_cap = 0;
        slot->data_len = 0;
        slot->cols = 0;
    } else {
        if (!slot->data || slot->data_cap < epos || slot->data_cap > epos * 4 + 128) {
            uint8_t *tmp = realloc(slot->data, epos);
            if (!tmp) return 0;
            slot->data = tmp;
            slot->data_cap = (uint32_t)epos;
        }
        memcpy(slot->data, eb, epos);
        slot->data_len = (uint32_t)epos;
        slot->cols = (uint16_t)effective_cols;
    }

    if (p->scrollback_offset > 0) {
        p->scrollback_offset++;
        if (p->scrollback_offset > p->scrollback_count) {
            p->scrollback_offset = p->scrollback_count;
        }
        pane_mark_all_dirty(p);
    }
    return 1;
}

static int term_sb_popline(int cols, VTermScreenCell *cells, void *user) {
    Pane *p = (Pane *)user;
    if (!p || p->scrollback_count <= 0 || !p->sb_lines) return 0;
    p->scrollback_count--;
    SbLine *line = sb_line_at(p, p->scrollback_count);
    decode_scrollback_line(line, cells, cols);
    if (line->data_cap > 256) {
        free(line->data);
        line->data = NULL;
        line->data_cap = 0;
    }
    line->data_len = 0;
    line->cols = 0;
    if (p->scrollback_offset > p->scrollback_count) {
        p->scrollback_offset = p->scrollback_count;
    }
    return 1;
}

static void term_output(const char *s, size_t len, void *user) {
    Pane *p = (Pane *)user;
    if (p) pty_write_fd(p->pty_master, s, len);
}

static VTermScreenCallbacks vt_callbacks = {
    .damage      = term_damage,
    .movecursor  = term_movecursor,
    .settermprop = term_settermprop,
    .sb_pushline = term_sb_pushline,
    .sb_popline  = term_sb_popline,
};

static void resize_pane_pty(Pane *p) {
    if (!p || p->pty_master < 0) return;
    struct winsize ws = {0};
    ws.ws_row = (unsigned short)p->rows;
    ws.ws_col = (unsigned short)p->cols;
    int text_w = p->pw - get_pane_sb_pad(p);
    ws.ws_xpixel = (unsigned short)(text_w > 0 ? text_w : 1);
    ws.ws_ypixel = (unsigned short)(p->ph > 0 ? p->ph : 1);
    ioctl(p->pty_master, TIOCSWINSZ, &ws);
}

static Pane *create_pane(int px, int py, int pw, int ph, const char *cwd, const char *cmd, char *const exec_argv[]) {
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;

    Pane *p = calloc(1, sizeof(Pane));
    if (!p) return NULL;

    p->pty_master = -1;
    p->px = px;
    p->py = py;
    p->pw = pw;
    p->ph = ph;

    int fw = app.font_width > 0 ? app.font_width : 8;
    int fh = app.font_height > 0 ? app.font_height : 16;
    int text_w = pw - get_pane_sb_pad(p);
    p->cols = text_w / fw;
    p->rows = ph / fh;
    if (p->cols < 2) p->cols = 2;
    if (p->rows < 1) p->rows = 1;

    p->vterm = vterm_new(p->rows, p->cols);
    vterm_set_utf8(p->vterm, 1);

    VTermState *state = vterm_obtain_state(p->vterm);
    vterm_state_set_bold_highbright(state, 1);

    p->vtscreen = vterm_obtain_screen(p->vterm);
    vterm_screen_enable_altscreen(p->vtscreen, 1);
    vterm_screen_reset(p->vtscreen, 1);

    vterm_output_set_callback(p->vterm, term_output, p);
    vterm_screen_set_callbacks(p->vtscreen, &vt_callbacks, p);

    struct termios term_attr;
    if (tcgetattr(STDIN_FILENO, &term_attr) != 0) {
        memset(&term_attr, 0, sizeof(term_attr));
        term_attr.c_cflag = CS8 | CREAD | CLOCAL;
        term_attr.c_cc[VINTR] = 0x03;
        term_attr.c_cc[VQUIT] = 0x1c;
        term_attr.c_cc[VKILL] = 0x15;
        term_attr.c_cc[VEOF] = 0x04;
        term_attr.c_cc[VSTART] = 0x11;
        term_attr.c_cc[VSTOP] = 0x13;
        term_attr.c_cc[VSUSP] = 0x1a;
        term_attr.c_cc[VMIN] = 1;
        term_attr.c_cc[VTIME] = 0;
    }
    term_attr.c_iflag |= (ICRNL | IXON);
#ifdef IUTF8
    term_attr.c_iflag |= IUTF8;
#endif
    term_attr.c_oflag |= (OPOST | ONLCR);
    term_attr.c_lflag |= (ECHO | ICANON | ISIG | IEXTEN);
    term_attr.c_cc[VERASE] = 0x7f;

    struct winsize ws = {0};
    ws.ws_row = (unsigned short)p->rows;
    ws.ws_col = (unsigned short)p->cols;
    ws.ws_xpixel = (unsigned short)(text_w > 0 ? text_w : 1);
    ws.ws_ypixel = (unsigned short)(ph > 0 ? ph : 1);

    const char *sh = app.shell ? app.shell : "es";
    const char *base = strrchr(sh, '/');
    snprintf(p->title, sizeof(p->title), "%s", base ? base + 1 : sh);

    p->pid = forkpty(&p->pty_master, NULL, &term_attr, &ws);
    if (p->pid < 0) {
        vterm_free(p->vterm);
        free(p);
        return NULL;
    }

    if (p->pid == 0) {
        if (app.inotify_fd >= 0) close(app.inotify_fd);
        if (cwd && cwd[0] != '\0') {
            (void)chdir(cwd);
        } else if (app.initial_cwd[0] != '\0') {
            (void)chdir(app.initial_cwd);
        }
        setenv("TERM", "xterm-256color", 1);
        signal(SIGCHLD, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        if (exec_argv && exec_argv[0]) {
            execvp(exec_argv[0], exec_argv);
            _exit(127);
        } else if (cmd) {
            execlp(sh, sh, "-c", cmd, NULL);
            execlp("/bin/sh", "sh", "-c", cmd, NULL);
        } else {
            execlp(sh, sh, NULL);
            execlp("/bin/sh", "sh", NULL);
        }
        _exit(127);
    }

    fcntl(p->pty_master, F_SETFD, FD_CLOEXEC);
    int pty_flags = fcntl(p->pty_master, F_GETFL, 0);
    if (pty_flags >= 0) {
        fcntl(p->pty_master, F_SETFL, pty_flags | O_NONBLOCK);
    }

    pane_mark_all_dirty(p);
    return p;
}

static void free_pane(Pane *p) {
    if (!p) return;
    if (app.dragging_sb_pane == p) app.dragging_sb_pane = NULL;
    if (app.hovered_sb_pane == p) app.hovered_sb_pane = NULL;
    if (app.middle_drag_pane == p) app.middle_drag_pane = NULL;
    if (app.sel_pane == p) app.sel_pane = NULL;

    if (p->pty_master >= 0) close(p->pty_master);
    if (p->pid > 0) {
        kill(p->pid, SIGHUP);
        waitpid(p->pid, NULL, WNOHANG);
    }
    free_pane_scrollback(p);
    free(p->dirty_rows);
    if (p->vterm) vterm_free(p->vterm);
    free(p);
}

static void layout_node(Node *node, int px, int py, int pw, int ph) {
    if (!node) return;
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;
    node->px = px;
    node->py = py;
    node->pw = pw;
    node->ph = ph;

    if (node->type == NODE_LEAF) {
        Pane *p = node->pane;
        p->px = px;
        p->py = py;
        p->pw = pw;
        p->ph = ph;
        int fw = app.font_width > 0 ? app.font_width : 8;
        int fh = app.font_height > 0 ? app.font_height : 16;
        int text_w = pw - get_pane_sb_pad(p);
        int new_cols = text_w / fw;
        int new_rows = ph / fh;
        if (new_cols < 2) new_cols = 2;
        if (new_rows < 1) new_rows = 1;
        if (new_cols != p->cols || new_rows != p->rows) {
            p->cols = new_cols;
            p->rows = new_rows;
            if (p->vterm) vterm_set_size(p->vterm, p->rows, p->cols);
            resize_pane_pty(p);
        }
    } else if (node->type == NODE_SPLIT_V) {
        double r = (node->ratio > 0.01 && node->ratio < 0.99) ? node->ratio : 0.5;
        int avail = pw - DIVIDER_SIZE;
        if (avail < 2) avail = 2;
        int min_px = (app.font_width > 0 ? app.font_width : 8) * 4;
        if (min_px * 2 > avail) min_px = avail / 4;
        if (min_px < 1) min_px = 1;
        int lw = (int)((double)avail * r + 0.5);
        if (lw < min_px) lw = min_px;
        if (lw > avail - min_px) lw = avail - min_px;
        int rw = avail - lw;
        if (rw < 1) rw = 1;
        layout_node(node->left, px, py, lw, ph);
        layout_node(node->right, px + lw + DIVIDER_SIZE, py, rw, ph);
    } else if (node->type == NODE_SPLIT_H) {
        double r = (node->ratio > 0.01 && node->ratio < 0.99) ? node->ratio : 0.5;
        int avail = ph - DIVIDER_SIZE;
        if (avail < 2) avail = 2;
        int min_px = (app.font_height > 0 ? app.font_height : 16) * 2;
        if (min_px * 2 > avail) min_px = avail / 4;
        if (min_px < 1) min_px = 1;
        int th = (int)((double)avail * r + 0.5);
        if (th < min_px) th = min_px;
        if (th > avail - min_px) th = avail - min_px;
        int bh = avail - th;
        if (bh < 1) bh = 1;
        layout_node(node->left, px, py, pw, th);
        layout_node(node->right, px, py + th + DIVIDER_SIZE, pw, bh);
    }
}

static void layout_all_tabs(void) {
    int ws_x = app.padding_x;
    int ws_y = app.padding_y;
    int ws_w = app.width - app.padding_x * 2;
    int ws_h = app.height - app.padding_y * 2 - get_tabbar_height();
    if (ws_w < 16) ws_w = 16;
    if (ws_h < 16) ws_h = 16;

    for (int i = 0; i < app.num_tabs; i++) {
        layout_node(app.tabs[i]->root, ws_x, ws_y, ws_w, ws_h);
    }
    app.full_redraw = 1;
    app.needs_render = 1;
}

static Node *first_leaf(Node *node) {
    if (!node) return NULL;
    while (node->type != NODE_LEAF) {
        node = node->left;
    }
    return node;
}

static void free_node_tree(Node *node) {
    if (!node) return;
    if (node->type == NODE_LEAF) {
        free_pane(node->pane);
    } else {
        free_node_tree(node->left);
        free_node_tree(node->right);
    }
    free(node);
}

static void collect_tab_leaves(Node *node, Node **out, int *count, int max) {
    if (!node || *count >= max) return;
    if (node->type == NODE_LEAF) {
        out[(*count)++] = node;
    } else {
        collect_tab_leaves(node->left, out, count, max);
        collect_tab_leaves(node->right, out, count, max);
    }
}

static Node *find_leaf_at(Node *node, double mx, double my) {
    if (!node) return NULL;
    if (node->type == NODE_LEAF) {
        if (mx >= node->px && mx < node->px + node->pw &&
            my >= node->py && my < node->py + node->ph) {
            return node;
        }
        return NULL;
    }
    Node *res = find_leaf_at(node->left, mx, my);
    if (res) return res;
    return find_leaf_at(node->right, mx, my);
}

static Node *find_divider_at(Node *node, double mx, double my) {
    if (!node || node->type == NODE_LEAF) return NULL;
    if (node->type == NODE_SPLIT_V && node->left && node->right) {
        double dx1 = (double)(node->left->px + node->left->pw) - 3.0;
        double dx2 = (double)(node->left->px + node->left->pw + DIVIDER_SIZE) + 3.0;
        if (mx >= dx1 && mx <= dx2 && my >= (double)node->py && my < (double)(node->py + node->ph)) {
            return node;
        }
    } else if (node->type == NODE_SPLIT_H && node->left && node->right) {
        double dy1 = (double)(node->left->py + node->left->ph) - 3.0;
        double dy2 = (double)(node->left->py + node->left->ph + DIVIDER_SIZE) + 3.0;
        if (my >= dy1 && my <= dy2 && mx >= (double)node->px && mx < (double)(node->px + node->pw)) {
            return node;
        }
    }
    Node *found = find_divider_at(node->left, mx, my);
    if (found) return found;
    return find_divider_at(node->right, mx, my);
}

static int create_tab(const char *cwd, const char *cmd, char *const exec_argv[]) {
    if (app.num_tabs >= MAX_TABS) return -1;

    int ws_x = app.padding_x;
    int ws_y = app.padding_y;
    int ws_w = app.width - app.padding_x * 2;
    int ws_h = app.height - app.padding_y * 2 - get_tabbar_height();
    if (ws_w < 16) ws_w = 16;
    if (ws_h < 16) ws_h = 16;

    Pane *p = create_pane(ws_x, ws_y, ws_w, ws_h, cwd ? cwd : app.initial_cwd, cmd, exec_argv);
    if (!p) return -1;

    Node *leaf = calloc(1, sizeof(Node));
    Tab *t = calloc(1, sizeof(Tab));
    if (!leaf || !t) {
        free(leaf);
        free(t);
        free_pane(p);
        return -1;
    }

    leaf->type = NODE_LEAF;
    leaf->pane = p;
    leaf->px = ws_x;
    leaf->py = ws_y;
    leaf->pw = ws_w;
    leaf->ph = ws_h;

    t->root = leaf;
    t->active = leaf;

    app.tabs[app.num_tabs] = t;
    app.active_tab = app.num_tabs;
    app.num_tabs++;
    app.full_redraw = 1;
    refresh_ui();
    return 0;
}

static void close_tab(int idx) {
    if (idx < 0 || idx >= app.num_tabs) return;
    app.dragging_split = NULL;
    app.hovered_split = NULL;
    Tab *t = app.tabs[idx];
    free_node_tree(t->root);
    free(t);

    for (int i = idx; i < app.num_tabs - 1; i++) {
        app.tabs[i] = app.tabs[i + 1];
    }
    app.num_tabs--;

    if (app.active_tab >= app.num_tabs) {
        app.active_tab = app.num_tabs - 1;
    }
    if (app.active_tab < 0) {
        app.active_tab = 0;
    }
    trim_heap_memory();
    app.full_redraw = 1;
    app.needs_render = 1;
}

static void split_active_pane(int vertical) {
    if (app.num_tabs <= 0) return;
    Tab *t = app.tabs[app.active_tab];
    Node *cur = t->active;
    if (!cur || cur->type != NODE_LEAF || !cur->pane) return;

    int min_w = (app.font_width > 0 ? app.font_width : 8) * 4 + DIVIDER_SIZE;
    int min_h = (app.font_height > 0 ? app.font_height : 16) * 2 + DIVIDER_SIZE;
    if (vertical && cur->pw < min_w) return;
    if (!vertical && cur->ph < min_h) return;

    char cwd[PATH_MAX];
    get_pane_cwd(cur->pane, cwd, sizeof(cwd));

    Pane *np = create_pane(cur->px, cur->py, cur->pw, cur->ph, cwd, NULL, NULL);
    if (!np) return;

    Node *new_leaf = calloc(1, sizeof(Node));
    Node *old_leaf = calloc(1, sizeof(Node));
    if (!new_leaf || !old_leaf) {
        free(new_leaf);
        free(old_leaf);
        free_pane(np);
        return;
    }

    old_leaf->type = NODE_LEAF;
    old_leaf->pane = cur->pane;
    old_leaf->parent = cur;

    new_leaf->type = NODE_LEAF;
    new_leaf->pane = np;
    new_leaf->parent = cur;

    cur->type = vertical ? NODE_SPLIT_V : NODE_SPLIT_H;
    cur->ratio = 0.5;
    cur->pane = NULL;
    cur->left = old_leaf;
    cur->right = new_leaf;

    app.hovered_sb_pane = NULL;
    app.dragging_sb_pane = NULL;
    app.dragging_split = NULL;
    app.hovered_split = NULL;
    t->active = new_leaf;
    layout_node(cur, cur->px, cur->py, cur->pw, cur->ph);
    app.full_redraw = 1;
    refresh_ui();
}

static void close_node(Tab *t, int tab_idx, Node *leaf) {
    if (!t || !leaf || leaf->type != NODE_LEAF) return;
    app.dragging_split = NULL;
    app.hovered_split = NULL;
    Node *parent = leaf->parent;
    if (!parent) {
        close_tab(tab_idx);
        return;
    }

    Node *sibling = (parent->left == leaf) ? parent->right : parent->left;
    Node *grand = parent->parent;

    if (t->active == leaf) {
        t->active = first_leaf(sibling);
    }
    free_pane(leaf->pane);
    free(leaf);

    sibling->parent = grand;
    if (!grand) {
        t->root = sibling;
    } else if (grand->left == parent) {
        grand->left = sibling;
    } else {
        grand->right = sibling;
    }

    int px = parent->px;
    int py = parent->py;
    int pw = parent->pw;
    int ph = parent->ph;
    free(parent);

    layout_node(sibling, px, py, pw, ph);
    app.full_redraw = 1;
    refresh_ui();
}

static void cycle_active_pane(void) {
    if (app.num_tabs <= 0) return;
    Tab *t = app.tabs[app.active_tab];
    Node *leaves[MAX_PANES];
    int count = 0;
    collect_tab_leaves(t->root, leaves, &count, MAX_PANES);
    if (count <= 1) return;
    for (int i = 0; i < count; i++) {
        if (leaves[i] == t->active) {
            t->active = leaves[(i + 1) % count];
            app.full_redraw = 1;
            refresh_ui();
            return;
        }
    }
}

static void reap_children(void) {
    int status;
    pid_t pid;
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        for (int ti = 0; ti < app.num_tabs; ti++) {
            Node *leaves[MAX_PANES];
            int count = 0;
            collect_tab_leaves(app.tabs[ti]->root, leaves, &count, MAX_PANES);
            int found = 0;
            for (int li = 0; li < count; li++) {
                if (leaves[li]->pane->pid == pid) {
                    leaves[li]->pane->pid = -1;
                    close_node(app.tabs[ti], ti, leaves[li]);
                    found = 1;
                    break;
                }
            }
            if (found) break;
        }
    }
    g_child_exited = 0;
}

static int create_shm_file(off_t size) {
    char template[] = "/tmp/l-term-shm-XXXXXX";
    int fd = mkstemp(template);
    if (fd < 0) return -1;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    unlink(template);
    if (ftruncate(fd, size) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void cleanup_shm(void) {
    if (app.shm_pool) { wl_shm_pool_destroy(app.shm_pool); app.shm_pool = NULL; }
    if (app.shm_data && app.shm_size > 0) { munmap(app.shm_data, app.shm_size); app.shm_data = NULL; app.shm_size = 0; }
    if (app.shm_fd >= 0) { close(app.shm_fd); app.shm_fd = -1; }
}

static void cleanup_buffer(void) {
    if (app.cr) { cairo_destroy(app.cr); app.cr = NULL; }
    if (app.cairo_surface) { cairo_surface_destroy(app.cairo_surface); app.cairo_surface = NULL; }
    if (app.buffer) { wl_buffer_destroy(app.buffer); app.buffer = NULL; }
    app.buf_width = 0;
    app.buf_height = 0;
}

static void update_font(void) {
    if (!app.cr) return;

    if (!app.pango_layout) {
        app.pango_layout = pango_cairo_create_layout(app.cr);
    } else {
        pango_cairo_update_layout(app.cr, app.pango_layout);
    }

    if (app.font_desc) {
        pango_font_description_free(app.font_desc);
        app.font_desc = NULL;
    }
    app.font_desc = pango_font_description_from_string(app.font_name);
    pango_layout_set_font_description(app.pango_layout, app.font_desc);

    PangoContext *context = pango_layout_get_context(app.pango_layout);
    PangoFontMetrics *metrics = pango_context_get_metrics(context, app.font_desc, NULL);
    app.font_width = pango_font_metrics_get_approximate_char_width(metrics) / PANGO_SCALE;
    app.font_height = (pango_font_metrics_get_ascent(metrics) + pango_font_metrics_get_descent(metrics)) / PANGO_SCALE;
    pango_font_metrics_unref(metrics);
    if (app.font_width <= 0) app.font_width = 8;
    if (app.font_height <= 0) app.font_height = 16;

    pango_layout_set_text(app.pango_layout, "Mg", 2);
    app.font_baseline = (double)pango_layout_get_baseline(app.pango_layout) / (double)PANGO_SCALE;

    if (app.scaled_font) {
        cairo_scaled_font_destroy(app.scaled_font);
        app.scaled_font = NULL;
    }
    memset(app.ascii_glyph_valid, 0, sizeof(app.ascii_glyph_valid));
    memset(app.unicode_glyphs, 0, sizeof(app.unicode_glyphs));

    PangoFont *pfont = pango_context_load_font(context, app.font_desc);
    if (pfont) {
        cairo_scaled_font_t *sf = pango_cairo_font_get_scaled_font(PANGO_CAIRO_FONT(pfont));
        if (sf) {
            app.scaled_font = cairo_scaled_font_reference(sf);
            for (int c = 33; c <= 126; c++) {
                char ch = (char)c;
                cairo_glyph_t *glyphs = NULL;
                int num_glyphs = 0;
                if (cairo_scaled_font_text_to_glyphs(app.scaled_font, 0.0, 0.0, &ch, 1,
                                                     &glyphs, &num_glyphs, NULL, NULL, NULL) == CAIRO_STATUS_SUCCESS) {
                    if (num_glyphs == 1 && glyphs && glyphs[0].index != 0) {
                        app.ascii_glyphs[c] = glyphs[0].index;
                        app.ascii_glyph_valid[c] = 1;
                    }
                    if (glyphs) cairo_glyph_free(glyphs);
                }
            }
        }
        g_object_unref(pfont);
    }
}

static inline int lookup_cached_glyph(uint32_t cp, unsigned long *out_idx) {
    if (!app.scaled_font) return 0;
    if (cp >= 33 && cp <= 126) {
        if (app.ascii_glyph_valid[cp]) {
            *out_idx = app.ascii_glyphs[cp];
            return 1;
        }
        return 0;
    }
    if (cp < 0x80 || cp > 0xFFFF) return 0;
    uint32_t slot = cp % UNICODE_GLYPH_CACHE;
    UnicodeGlyphEntry *e = &app.unicode_glyphs[slot];
    if (e->valid && e->codepoint == cp) {
        if (e->glyph_index == 0) return 0;
        *out_idx = e->glyph_index;
        return 1;
    }
    char utf8[8];
    int len = ucs4_to_utf8(cp, utf8);
    cairo_glyph_t *glyphs = NULL;
    int num_glyphs = 0;
    unsigned long found_idx = 0;
    if (cairo_scaled_font_text_to_glyphs(app.scaled_font, 0.0, 0.0, utf8, len,
                                         &glyphs, &num_glyphs, NULL, NULL, NULL) == CAIRO_STATUS_SUCCESS) {
        if (num_glyphs == 1 && glyphs && glyphs[0].index != 0) {
            cairo_text_extents_t ext;
            cairo_scaled_font_glyph_extents(app.scaled_font, glyphs, 1, &ext);
            if (ext.width <= (double)(app.font_width > 0 ? app.font_width : 8) * 1.15) {
                found_idx = glyphs[0].index;
            }
        }
        if (glyphs) cairo_glyph_free(glyphs);
    }
    e->codepoint = cp;
    e->glyph_index = found_idx;
    e->valid = 1;
    if (found_idx != 0) {
        *out_idx = found_idx;
        return 1;
    }
    return 0;
}

static void create_buffer(void) {
    if (app.width <= 0 || app.height <= 0) return;
    cleanup_buffer();

    int stride = app.width * 4;
    size_t needed_size = (size_t)stride * (size_t)app.height;

    if (!app.shm_pool || needed_size > app.shm_size || app.shm_size > needed_size * 2) {
        cleanup_shm();
        size_t alloc_size = (needed_size + 4095) & ~(size_t)4095;
        int fd = create_shm_file((off_t)alloc_size);
        if (fd < 0) return;
        void *data = mmap(NULL, alloc_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (data == MAP_FAILED) {
            close(fd);
            return;
        }
        app.shm_fd = fd;
        app.shm_data = data;
        app.shm_size = alloc_size;
        app.shm_pool = wl_shm_create_pool(app.shm, fd, (int32_t)alloc_size);
    }

    app.buffer = wl_shm_pool_create_buffer(app.shm_pool, 0, app.width, app.height, stride, WL_SHM_FORMAT_ARGB8888);
    app.buf_width = app.width;
    app.buf_height = app.height;
    app.cairo_surface = cairo_image_surface_create_for_data(app.shm_data, CAIRO_FORMAT_ARGB32, app.width, app.height, stride);
    app.cr = cairo_create(app.cairo_surface);

    if (!app.pango_layout) {
        update_font();
    } else {
        pango_cairo_update_layout(app.cr, app.pango_layout);
    }
    app.full_redraw = 1;
}

static inline void indexed_color_to_rgb(int idx, double *r, double *g, double *b) {
    if (idx >= 0 && idx < 256) {
        *r = app.palette256[idx][0];
        *g = app.palette256[idx][1];
        *b = app.palette256[idx][2];
    }
}

static inline void get_cell_colors(const VTermScreenCell *cell, double default_r, double default_g, double default_b,
                                   double bg_r, double bg_g, double bg_b,
                                   double *out_r, double *out_g, double *out_b,
                                   double *out_bg_r, double *out_bg_g, double *out_bg_b, int *has_bg) {
    double fg_r = default_r, fg_g = default_g, fg_b = default_b;
    double cell_bg_r = bg_r, cell_bg_g = bg_g, cell_bg_b = bg_b;
    int custom_bg = 0;

    if (cell->fg.type == VTERM_COLOR_RGB) {
        fg_r = app.byte_to_double[cell->fg.rgb.red];
        fg_g = app.byte_to_double[cell->fg.rgb.green];
        fg_b = app.byte_to_double[cell->fg.rgb.blue];
    } else if (cell->fg.type == VTERM_COLOR_INDEXED) {
        int idx = cell->fg.indexed.idx;
        fg_r = app.palette256[idx][0];
        fg_g = app.palette256[idx][1];
        fg_b = app.palette256[idx][2];
    }

    if (cell->bg.type == VTERM_COLOR_RGB) {
        cell_bg_r = app.byte_to_double[cell->bg.rgb.red];
        cell_bg_g = app.byte_to_double[cell->bg.rgb.green];
        cell_bg_b = app.byte_to_double[cell->bg.rgb.blue];
        custom_bg = 1;
    } else if (cell->bg.type == VTERM_COLOR_INDEXED) {
        int idx = cell->bg.indexed.idx;
        cell_bg_r = app.palette256[idx][0];
        cell_bg_g = app.palette256[idx][1];
        cell_bg_b = app.palette256[idx][2];
        custom_bg = 1;
    }

    if (cell->attrs.reverse) {
        double tmp_r = fg_r, tmp_g = fg_g, tmp_b = fg_b;
        fg_r = cell_bg_r;
        fg_g = cell_bg_g;
        fg_b = cell_bg_b;
        cell_bg_r = tmp_r;
        cell_bg_g = tmp_g;
        cell_bg_b = tmp_b;
        custom_bg = 1;
    }

    *out_r = fg_r; *out_g = fg_g; *out_b = fg_b;
    *out_bg_r = cell_bg_r; *out_bg_g = cell_bg_g; *out_bg_b = cell_bg_b;
    *has_bg = custom_bg;
}

static void update_cursor_shape(uint32_t serial) {
    if (!app.pointer) return;
    struct wl_cursor *cursor = app.cursor_default;
    int mode = 0;
    Node *div_node = app.dragging_split;
    if (!div_node && app.num_tabs > 0 && app.active_tab >= 0 && app.active_tab < app.num_tabs) {
        div_node = find_divider_at(app.tabs[app.active_tab]->root, app.mouse_x, app.mouse_y);
    }
    if (div_node) {
        if (div_node->type == NODE_SPLIT_V) {
            mode = 2;
            cursor = app.cursor_h_resize ? app.cursor_h_resize : app.cursor_default;
        } else if (div_node->type == NODE_SPLIT_H) {
            mode = 3;
            cursor = app.cursor_v_resize ? app.cursor_v_resize : app.cursor_default;
        }
    } else {
        Pane *hp = NULL;
        if (app.num_tabs > 0 && app.active_tab >= 0 && app.active_tab < app.num_tabs) {
            Node *leaf = find_leaf_at(app.tabs[app.active_tab]->root, app.mouse_x, app.mouse_y);
            if (leaf) hp = leaf->pane;
        }
        if (hp && (!hp->is_altscreen || app.alt_pressed)) {
            double text_right_bound = (double)(hp->px + hp->pw - get_pane_sb_pad(hp));
            if (app.mouse_x >= hp->px && app.mouse_x < text_right_bound &&
                app.mouse_y >= hp->py && app.mouse_y < hp->py + hp->ph) {
                mode = 1;
                cursor = app.cursor_text ? app.cursor_text : app.cursor_default;
            }
        }
    }
    app.current_cursor_mode = mode;
    if (cursor && cursor->image_count > 0) {
        struct wl_cursor_image *image = cursor->images[0];
        if (!app.cursor_surface) app.cursor_surface = wl_compositor_create_surface(app.compositor);
        wl_surface_attach(app.cursor_surface, wl_cursor_image_get_buffer(image), 0, 0);
        wl_surface_damage(app.cursor_surface, 0, 0, (int32_t)image->width, (int32_t)image->height);
        wl_surface_commit(app.cursor_surface);
        wl_pointer_set_cursor(app.pointer, serial, app.cursor_surface,
                              (int32_t)image->hotspot_x, (int32_t)image->hotspot_y);
    }
}

static void sync_size_and_buffer(void) {
    if (!app.buffer || app.buf_width != app.width || app.buf_height != app.height) {
        create_buffer();
        layout_all_tabs();
    }
}

static void render_pane_cairo(Pane *p, int is_active, double bg_r, double bg_g, double bg_b,
                              double default_fg_r, double default_fg_g, double default_fg_b,
                              int only_dirty, int *dmg_x1, int *dmg_y1, int *dmg_x2, int *dmg_y2) {
    if (!p || !p->vtscreen || p->cols <= 0 || p->rows <= 0 || p->pw <= 0 || p->ph <= 0) return;

    VTermScreenCell *row_cells = ensure_row_cells(p->cols);
    if (!row_cells || !ensure_row_render_info(p->cols)) return;
    if (app.render_glyphs_cap < p->cols) {
        cairo_glyph_t *tmp = realloc(app.render_glyphs, sizeof(cairo_glyph_t) * (size_t)p->cols);
        if (!tmp) return;
        app.render_glyphs = tmp;
        app.render_glyphs_cap = p->cols;
    }

    cairo_glyph_t *glyphs = app.render_glyphs;
    double *row_colors = app.render_row_colors;
    uint8_t *row_flags = app.render_row_flags;

    int s_line = 0, s_col = 0, e_line = 0, e_col = 0;
    if (p->sel_active) {
        get_normalized_selection(p, &s_line, &s_col, &e_line, &e_col);
    }

    double fw_unit = (double)(app.font_width > 0 ? app.font_width : 8);
    double fh_unit = (double)(app.font_height > 0 ? app.font_height : 16);

    pane_ensure_dirty(p);
    int pane_full = (!only_dirty || p->full_redraw || !p->dirty_rows);
    VTermPos cursor_pos = { -1, -1 };
    if (p->scrollback_offset == 0) {
        vterm_state_get_cursorpos(vterm_obtain_state(p->vterm), &cursor_pos);
        if (!pane_full && p->last_cursor_valid &&
            (p->last_cursor_pos.row != cursor_pos.row || p->last_cursor_pos.col != cursor_pos.col)) {
            pane_mark_row_dirty(p, p->last_cursor_pos.row);
            pane_mark_row_dirty(p, cursor_pos.row);
        }
    }

    int any_drawn = 0;
    int cursor_row_drawn = pane_full;

    cairo_save(app.cr);
    cairo_rectangle(app.cr, (double)p->px, (double)p->py, (double)p->pw, (double)p->ph);
    cairo_clip(app.cr);
    cairo_translate(app.cr, (double)p->px, (double)p->py);
    if (only_dirty && pane_full) {
        cairo_set_source_rgb(app.cr, bg_r, bg_g, bg_b);
        cairo_rectangle(app.cr, 0.0, 0.0, (double)p->pw, (double)p->ph);
        cairo_fill(app.cr);
        if (dmg_x1 && p->px < *dmg_x1) *dmg_x1 = p->px;
        if (dmg_y1 && p->py < *dmg_y1) *dmg_y1 = p->py;
        if (dmg_x2 && p->px + p->pw > *dmg_x2) *dmg_x2 = p->px + p->pw;
        if (dmg_y2 && p->py + p->ph > *dmg_y2) *dmg_y2 = p->py + p->ph;
    }
    if (app.scaled_font) {
        cairo_set_scaled_font(app.cr, app.scaled_font);
    }

    for (int row = 0; row < p->rows; row++) {
        if (!pane_full && !p->dirty_rows[row]) continue;
        if (p->dirty_rows && row < p->dirty_rows_cap) p->dirty_rows[row] = 0;
        any_drawn = 1;
        if (row == cursor_pos.row) cursor_row_drawn = 1;

        int target_row = row - p->scrollback_offset;
        if (target_row >= p->rows) target_row = p->rows - 1;
        int abs_line = p->scrollback_count + target_row;
        double y = (double)row * fh_unit;

        if (!pane_full) {
            cairo_set_source_rgb(app.cr, bg_r, bg_g, bg_b);
            cairo_rectangle(app.cr, 0.0, y, (double)p->pw, fh_unit);
            cairo_fill(app.cr);
            int rx1 = p->px;
            int ry1 = p->py + (int)y;
            int rx2 = p->px + p->pw;
            int ry2 = p->py + (int)(y + fh_unit) + 1;
            if (dmg_x1 && rx1 < *dmg_x1) *dmg_x1 = rx1;
            if (dmg_y1 && ry1 < *dmg_y1) *dmg_y1 = ry1;
            if (dmg_x2 && rx2 > *dmg_x2) *dmg_x2 = rx2;
            if (dmg_y2 && ry2 > *dmg_y2) *dmg_y2 = ry2;
        }

        if (target_row < 0) {
            get_scrollback_line(p, p->scrollback_count + target_row, row_cells, p->cols);
        } else {
            for (int c = 0; c < p->cols; c++) {
                vterm_screen_get_cell(p->vtscreen, (VTermPos){target_row, c}, &row_cells[c]);
            }
        }

        int bg_run_start = -1;
        int bg_run_cols = 0;
        double bg_run_r = 0.0, bg_run_g = 0.0, bg_run_b = 0.0;
        int row_has_underline = 0;

        for (int col = 0; col < p->cols; col++) {
            const VTermScreenCell *cell = &row_cells[col];
            int cell_w = get_cell_width(cell);
            int selected = is_cell_selected(p, abs_line, col, s_line, s_col, e_line, e_col);
            if (cell->attrs.underline != 0) row_has_underline = 1;

            double cr, cg, cb, cbg_r, cbg_g, cbg_b;
            int has_bg = 0;
            get_cell_colors(cell, default_fg_r, default_fg_g, default_fg_b, bg_r, bg_g, bg_b,
                            &cr, &cg, &cb, &cbg_r, &cbg_g, &cbg_b, &has_bg);

            double *rc = row_colors + (size_t)col * 6;
            rc[0] = cr; rc[1] = cg; rc[2] = cb;
            rc[3] = cbg_r; rc[4] = cbg_g; rc[5] = cbg_b;
            row_flags[col] = (uint8_t)((selected ? 1 : 0) | (has_bg ? 2 : 0) | (cell_w == 2 ? 4 : 0));

            if (selected || has_bg) {
                double er = selected ? default_fg_r : cbg_r;
                double eg = selected ? default_fg_g : cbg_g;
                double eb = selected ? default_fg_b : cbg_b;
                if (bg_run_start >= 0 && er == bg_run_r && eg == bg_run_g && eb == bg_run_b) {
                    bg_run_cols += cell_w;
                } else {
                    if (bg_run_start >= 0) {
                        cairo_set_source_rgb(app.cr, bg_run_r, bg_run_g, bg_run_b);
                        cairo_rectangle(app.cr, (double)bg_run_start * fw_unit, y, (double)bg_run_cols * fw_unit, fh_unit);
                        cairo_fill(app.cr);
                    }
                    bg_run_start = col;
                    bg_run_cols = cell_w;
                    bg_run_r = er;
                    bg_run_g = eg;
                    bg_run_b = eb;
                }
            } else if (bg_run_start >= 0) {
                cairo_set_source_rgb(app.cr, bg_run_r, bg_run_g, bg_run_b);
                cairo_rectangle(app.cr, (double)bg_run_start * fw_unit, y, (double)bg_run_cols * fw_unit, fh_unit);
                cairo_fill(app.cr);
                bg_run_start = -1;
            }

            if (cell_w == 2) col++;
        }
        if (bg_run_start >= 0) {
            cairo_set_source_rgb(app.cr, bg_run_r, bg_run_g, bg_run_b);
            cairo_rectangle(app.cr, (double)bg_run_start * fw_unit, y, (double)bg_run_cols * fw_unit, fh_unit);
            cairo_fill(app.cr);
        }

        int glyph_count = 0;
        double cur_fg_r = -1.0, cur_fg_g = -1.0, cur_fg_b = -1.0;

        for (int col = 0; col < p->cols; col++) {
            const VTermScreenCell *cell = &row_cells[col];
            uint8_t rf = row_flags[col];
            int cell_w = (rf & 4) ? 2 : 1;
            int has_char = (cell->chars[0] && cell->chars[0] != ' ' && cell->chars[0] != (uint32_t)-1);
            if (!has_char) {
                if (cell_w == 2) col++;
                continue;
            }

            int selected = (rf & 1) != 0;
            int has_bg = (rf & 2) != 0;
            const double *rc = row_colors + (size_t)col * 6;
            double cr = rc[0], cg = rc[1], cb = rc[2];
            double cbg_r = rc[3], cbg_g = rc[4], cbg_b = rc[5];

            double fg_r, fg_g, fg_b;
            if (selected) {
                fg_r = bg_r; fg_g = bg_g; fg_b = bg_b;
            } else {
                double e_bg_r = has_bg ? cbg_r : bg_r;
                double e_bg_g = has_bg ? cbg_g : bg_g;
                double e_bg_b = has_bg ? cbg_b : bg_b;
                double diff = (cr - e_bg_r) * (cr - e_bg_r) + (cg - e_bg_g) * (cg - e_bg_g) + (cb - e_bg_b) * (cb - e_bg_b);
                if (diff < 0.05) {
                    fg_r = default_fg_r; fg_g = default_fg_g; fg_b = default_fg_b;
                } else {
                    fg_r = cr; fg_g = cg; fg_b = cb;
                }
            }

            uint32_t ch0 = cell->chars[0];
            unsigned long gidx = 0;
            int is_cached_glyph = (cell_w == 1 &&
                                   (cell->chars[1] == 0 || cell->chars[1] == (uint32_t)-1) &&
                                   lookup_cached_glyph(ch0, &gidx));

            if (is_cached_glyph) {
                if (glyph_count > 0 && (fg_r != cur_fg_r || fg_g != cur_fg_g || fg_b != cur_fg_b)) {
                    cairo_set_source_rgb(app.cr, cur_fg_r, cur_fg_g, cur_fg_b);
                    cairo_show_glyphs(app.cr, glyphs, glyph_count);
                    glyph_count = 0;
                }
                cur_fg_r = fg_r; cur_fg_g = fg_g; cur_fg_b = fg_b;
                glyphs[glyph_count].index = gidx;
                glyphs[glyph_count].x = (double)col * fw_unit;
                glyphs[glyph_count].y = y + app.font_baseline;
                glyph_count++;
            } else {
                if (glyph_count > 0) {
                    cairo_set_source_rgb(app.cr, cur_fg_r, cur_fg_g, cur_fg_b);
                    cairo_show_glyphs(app.cr, glyphs, glyph_count);
                    glyph_count = 0;
                }
                char utf8[32] = {0};
                int len = get_cell_str(cell, utf8);
                double x = (double)col * fw_unit;
                double cell_fw = fw_unit * (double)cell_w;
                cairo_set_source_rgb(app.cr, fg_r, fg_g, fg_b);
                pango_layout_set_text(app.pango_layout, utf8, len);
                if ((unsigned char)utf8[0] >= 0x80) {
                    int pw = 0, ph = 0;
                    pango_layout_get_pixel_size(app.pango_layout, &pw, &ph);
                    if (pw > (int)cell_fw || ph > (int)fh_unit) {
                        cairo_save(app.cr);
                        cairo_rectangle(app.cr, x, y, cell_fw, fh_unit);
                        cairo_clip(app.cr);
                        cairo_move_to(app.cr, x, y);
                        pango_cairo_show_layout(app.cr, app.pango_layout);
                        cairo_restore(app.cr);
                    } else {
                        cairo_move_to(app.cr, x, y);
                        pango_cairo_show_layout(app.cr, app.pango_layout);
                    }
                } else {
                    cairo_move_to(app.cr, x, y);
                    pango_cairo_show_layout(app.cr, app.pango_layout);
                }
                if (app.scaled_font) {
                    cairo_set_scaled_font(app.cr, app.scaled_font);
                }
            }

            if (cell_w == 2) col++;
        }

        if (glyph_count > 0) {
            cairo_set_source_rgb(app.cr, cur_fg_r, cur_fg_g, cur_fg_b);
            cairo_show_glyphs(app.cr, glyphs, glyph_count);
        }

        if (row_has_underline) {
            int ul_start = -1, ul_cols = 0;
            double ul_r = 0.0, ul_g = 0.0, ul_b = 0.0;
            cairo_set_line_width(app.cr, 1.2);
            for (int col = 0; col < p->cols; col++) {
                const VTermScreenCell *cell = &row_cells[col];
                int cell_w = get_cell_width(cell);
                if (cell->attrs.underline != 0) {
                    uint8_t rf = row_flags[col];
                    int selected = (rf & 1) != 0;
                    const double *rc = row_colors + (size_t)col * 6;
                    double er = selected ? bg_r : rc[0];
                    double eg = selected ? bg_g : rc[1];
                    double eb = selected ? bg_b : rc[2];
                    if (ul_start >= 0 && er == ul_r && eg == ul_g && eb == ul_b) {
                        ul_cols += cell_w;
                    } else {
                        if (ul_start >= 0) {
                            cairo_set_source_rgb(app.cr, ul_r, ul_g, ul_b);
                            cairo_move_to(app.cr, (double)ul_start * fw_unit, y + fh_unit - 1.0);
                            cairo_line_to(app.cr, (double)(ul_start + ul_cols) * fw_unit, y + fh_unit - 1.0);
                            cairo_stroke(app.cr);
                        }
                        ul_start = col; ul_cols = cell_w;
                        ul_r = er; ul_g = eg; ul_b = eb;
                    }
                } else if (ul_start >= 0) {
                    cairo_set_source_rgb(app.cr, ul_r, ul_g, ul_b);
                    cairo_move_to(app.cr, (double)ul_start * fw_unit, y + fh_unit - 1.0);
                    cairo_line_to(app.cr, (double)(ul_start + ul_cols) * fw_unit, y + fh_unit - 1.0);
                    cairo_stroke(app.cr);
                    ul_start = -1;
                }
                if (cell_w == 2) col++;
            }
            if (ul_start >= 0) {
                cairo_set_source_rgb(app.cr, ul_r, ul_g, ul_b);
                cairo_move_to(app.cr, (double)ul_start * fw_unit, y + fh_unit - 1.0);
                cairo_line_to(app.cr, (double)(ul_start + ul_cols) * fw_unit, y + fh_unit - 1.0);
                cairo_stroke(app.cr);
            }
        }
    }

    if (p->scrollback_offset == 0 && cursor_row_drawn) {
        if (cursor_pos.row >= 0 && cursor_pos.row < p->rows && cursor_pos.col >= 0 && cursor_pos.col < p->cols) {
            VTermScreenCell cursor_cell;
            vterm_screen_get_cell(p->vtscreen, cursor_pos, &cursor_cell);

            double cursor_x = (double)cursor_pos.col * fw_unit;
            double cursor_y = (double)cursor_pos.row * fh_unit;

            if (!is_active) {
                cairo_set_source_rgba(app.cr, app.palette[1][0], app.palette[1][1], app.palette[1][2], 0.45);
                cairo_set_line_width(app.cr, 1.0);
                cairo_rectangle(app.cr, cursor_x + 0.5, cursor_y + 0.5, fw_unit - 1.0, fh_unit - 1.0);
                cairo_stroke(app.cr);
            } else {
                cairo_set_source_rgb(app.cr, app.palette[1][0], app.palette[1][1], app.palette[1][2]);
                if (p->cursor_shape == 2) {
                    cairo_rectangle(app.cr, cursor_x, cursor_y, 2.0, fh_unit);
                    cairo_fill(app.cr);
                } else if (p->cursor_shape == 1) {
                    cairo_rectangle(app.cr, cursor_x, cursor_y + fh_unit - 3.0, fw_unit, 3.0);
                    cairo_fill(app.cr);
                } else {
                    cairo_rectangle(app.cr, cursor_x, cursor_y, fw_unit, fh_unit);
                    cairo_fill(app.cr);
                    if (cursor_cell.chars[0] && cursor_cell.chars[0] != ' ' && cursor_cell.chars[0] != (uint32_t)-1) {
                        cairo_set_source_rgb(app.cr, bg_r, bg_g, bg_b);
                        uint32_t ch0 = cursor_cell.chars[0];
                        unsigned long gidx = 0;
                        if (get_cell_width(&cursor_cell) == 1 &&
                            (cursor_cell.chars[1] == 0 || cursor_cell.chars[1] == (uint32_t)-1) &&
                            lookup_cached_glyph(ch0, &gidx)) {
                            cairo_glyph_t cg_one = { gidx, cursor_x, cursor_y + app.font_baseline };
                            cairo_show_glyphs(app.cr, &cg_one, 1);
                        } else {
                            char ch_buf[32] = {0};
                            int ch_len = get_cell_str(&cursor_cell, ch_buf);
                            cairo_move_to(app.cr, cursor_x, cursor_y);
                            pango_layout_set_text(app.pango_layout, ch_buf, ch_len);
                            pango_cairo_show_layout(app.cr, app.pango_layout);
                        }
                    }
                }
            }
        }
    }

    if (p->scrollback_offset == 0) {
        p->last_cursor_pos = cursor_pos;
        p->last_cursor_valid = 1;
    }
    p->full_redraw = 0;

    cairo_restore(app.cr);

    if ((pane_full || any_drawn) && !p->is_altscreen && p->scrollback_count > 0 && p->pw > SCROLLBAR_WIDTH + 16) {
        double content_height = (double)(p->rows * app.font_height);
        if (content_height > 0.0) {
            double total_lines = (double)(p->rows + p->scrollback_count);
            double thumb_height = (double)p->rows / total_lines * content_height;
            if (thumb_height < 20.0) thumb_height = 20.0;
            if (thumb_height > content_height) thumb_height = content_height;
            double scroll_ratio = (double)p->scrollback_offset / (double)p->scrollback_count;
            double thumb_y = (content_height - thumb_height) * (1.0 - scroll_ratio);
            double sb_w = SCROLLBAR_WIDTH;
            double sb_x = (double)(p->px + p->pw) - sb_w - 4;
            int is_hovered = (app.dragging_sb_pane == p) || (app.hovered_sb_pane == p) ||
                             (app.mouse_x >= sb_x - 4 && app.mouse_x <= (double)(p->px + p->pw) &&
                              app.mouse_y >= p->py && app.mouse_y <= p->py + content_height);
            double active_sb_width = is_hovered ? (sb_w + 2) : sb_w;
            double render_sb_x = (double)(p->px + p->pw) - active_sb_width - 2;

            double clear_sb_w = sb_w + 4.0;
            double clear_sb_x = (double)(p->px + p->pw) - clear_sb_w;
            double track_a = is_hovered ? 0.35 : 0.15;
            double thumb_a = is_hovered ? 0.9 : 0.5;
            double tr_r = bg_r * (1.0 - track_a) + 0.5 * track_a;
            double tr_g = bg_g * (1.0 - track_a) + 0.5 * track_a;
            double tr_b = bg_b * (1.0 - track_a) + 0.5 * track_a;
            double th_r = tr_r * (1.0 - thumb_a) + 0.9 * thumb_a;
            double th_g = tr_g * (1.0 - thumb_a) + 0.9 * thumb_a;
            double th_b = tr_b * (1.0 - thumb_a) + 0.9 * thumb_a;

            cairo_save(app.cr);
            cairo_set_operator(app.cr, CAIRO_OPERATOR_SOURCE);
            cairo_set_source_rgb(app.cr, bg_r, bg_g, bg_b);
            cairo_rectangle(app.cr, clear_sb_x, (double)p->py, clear_sb_w, content_height);
            cairo_fill(app.cr);
            cairo_set_source_rgb(app.cr, tr_r, tr_g, tr_b);
            cairo_rectangle(app.cr, render_sb_x, (double)p->py, active_sb_width, content_height);
            cairo_fill(app.cr);
            cairo_set_source_rgb(app.cr, th_r, th_g, th_b);
            cairo_rectangle(app.cr, render_sb_x, (double)p->py + thumb_y, active_sb_width, thumb_height);
            cairo_fill(app.cr);
            cairo_restore(app.cr);

            if (only_dirty) {
                int sbx1 = (int)clear_sb_x;
                int sby1 = p->py;
                int sbx2 = p->px + p->pw;
                int sby2 = p->py + (int)content_height + 1;
                if (dmg_x1 && sbx1 < *dmg_x1) *dmg_x1 = sbx1;
                if (dmg_y1 && sby1 < *dmg_y1) *dmg_y1 = sby1;
                if (dmg_x2 && sbx2 > *dmg_x2) *dmg_x2 = sbx2;
                if (dmg_y2 && sby2 > *dmg_y2) *dmg_y2 = sby2;
            }
        }
    }
}

static void render_node_cairo(Node *node, const Node *active_leaf,
                              double bg_r, double bg_g, double bg_b,
                              double default_fg_r, double default_fg_g, double default_fg_b,
                              int only_dirty, int *dmg_x1, int *dmg_y1, int *dmg_x2, int *dmg_y2) {
    if (!node) return;
    if (node->type == NODE_LEAF) {
        render_pane_cairo(node->pane, node == active_leaf, bg_r, bg_g, bg_b,
                          default_fg_r, default_fg_g, default_fg_b,
                          only_dirty, dmg_x1, dmg_y1, dmg_x2, dmg_y2);
        return;
    }

    render_node_cairo(node->left, active_leaf, bg_r, bg_g, bg_b, default_fg_r, default_fg_g, default_fg_b,
                      only_dirty, dmg_x1, dmg_y1, dmg_x2, dmg_y2);
    render_node_cairo(node->right, active_leaf, bg_r, bg_g, bg_b, default_fg_r, default_fg_g, default_fg_b,
                      only_dirty, dmg_x1, dmg_y1, dmg_x2, dmg_y2);

    if (only_dirty) return;
    int div_active = (node == app.hovered_split || node == app.dragging_split);
    cairo_set_source_rgba(app.cr, default_fg_r, default_fg_g, default_fg_b, div_active ? 0.65 : 0.25);
    double div_thick = div_active ? 2.0 : 1.0;
    if (node->type == NODE_SPLIT_V) {
        double dx = (double)(node->left->px + node->left->pw) + (DIVIDER_SIZE / 2.0) - (div_thick / 2.0);
        cairo_rectangle(app.cr, dx, (double)node->py, div_thick, (double)node->ph);
        cairo_fill(app.cr);
    } else if (node->type == NODE_SPLIT_H) {
        double dy = (double)(node->left->py + node->left->ph) + (DIVIDER_SIZE / 2.0) - (div_thick / 2.0);
        cairo_rectangle(app.cr, (double)node->px, dy, (double)node->pw, div_thick);
        cairo_fill(app.cr);
    }
}

static void render_tabbar(double bg_r, double bg_g, double bg_b,
                          double fg_r, double fg_g, double fg_b) {
    int tb_h = get_tabbar_height();
    double tb_y = (double)(app.height - tb_h);

    cairo_set_source_rgb(app.cr, bg_r * 0.85, bg_g * 0.85, bg_b * 0.85);
    cairo_rectangle(app.cr, 0.0, tb_y, (double)app.width, (double)tb_h);
    cairo_fill(app.cr);

    cairo_set_source_rgba(app.cr, fg_r, fg_g, fg_b, 0.18);
    cairo_rectangle(app.cr, 0.0, tb_y, (double)app.width, 1.0);
    cairo_fill(app.cr);

    double cur_x = (double)app.padding_x;
    double text_y = tb_y + 3.0;

    for (int i = 0; i < app.num_tabs; i++) {
        Tab *t = app.tabs[i];
        Pane *tp = (t && t->active && t->active->type == NODE_LEAF) ? t->active->pane : NULL;
        char title[TAB_TITLE_LEN];
        get_pane_live_title(tp, title, sizeof(title));

        char label[96];
        int len;
        if (i == app.active_tab) {
            len = snprintf(label, sizeof(label), "[%d:%s]", i + 1, title);
        } else {
            len = snprintf(label, sizeof(label), " %d:%s ", i + 1, title);
        }
        if (len <= 0) continue;

        pango_layout_set_text(app.pango_layout, label, len);
        int pw = 0, ph = 0;
        pango_layout_get_pixel_size(app.pango_layout, &pw, &ph);
        if (cur_x + pw > app.width - app.padding_x - 20) {
            t->bar_x1 = -1;
            t->bar_x2 = -1;
            continue;
        }

        t->bar_x1 = (int)cur_x;
        t->bar_x2 = (int)(cur_x + pw);

        if (i == app.active_tab) {
            cairo_set_source_rgb(app.cr, fg_r, fg_g, fg_b);
        } else {
            cairo_set_source_rgba(app.cr, fg_r, fg_g, fg_b, 0.45);
        }
        cairo_move_to(app.cr, cur_x, text_y);
        pango_cairo_show_layout(app.cr, app.pango_layout);
        cur_x += (double)pw + (double)(app.font_width > 0 ? app.font_width : 8);
    }

    if (app.prefix_mode) {
        pango_layout_set_text(app.pango_layout, "*", 1);
        int pw = 0, ph = 0;
        pango_layout_get_pixel_size(app.pango_layout, &pw, &ph);
        cairo_set_source_rgb(app.cr, app.palette[1][0], app.palette[1][1], app.palette[1][2]);
        cairo_move_to(app.cr, (double)(app.width - app.padding_x - pw), text_y);
        pango_cairo_show_layout(app.cr, app.pango_layout);
    }
}

static void render(void) {
    if (!app.configured || !app.surface || app.num_tabs <= 0) return;

    sync_size_and_buffer();
    if (!app.cr || !app.buffer || !app.pango_layout) return;

    double bg_r = app.bg_rgb[0];
    double bg_g = app.bg_rgb[1];
    double bg_b = app.bg_rgb[2];

    double default_fg_r = app.fg_rgb[0];
    double default_fg_g = app.fg_rgb[1];
    double default_fg_b = app.fg_rgb[2];

    int full = app.full_redraw;
    Tab *t = app.tabs[app.active_tab];
    if (full) {
        cairo_save(app.cr);
        cairo_set_operator(app.cr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_rgb(app.cr, bg_r, bg_g, bg_b);
        cairo_paint(app.cr);
        cairo_restore(app.cr);

        if (t && t->root) {
            render_node_cairo(t->root, t->active, bg_r, bg_g, bg_b,
                              default_fg_r, default_fg_g, default_fg_b,
                              0, NULL, NULL, NULL, NULL);
        }

        render_tabbar(bg_r, bg_g, bg_b, default_fg_r, default_fg_g, default_fg_b);
        wl_surface_attach(app.surface, app.buffer, 0, 0);
        wl_surface_damage_buffer(app.surface, 0, 0, app.buf_width, app.buf_height);
        app.full_redraw = 0;
        app.tabbar_dirty = 0;
    } else {
        int dmg_x1 = app.buf_width;
        int dmg_y1 = app.buf_height;
        int dmg_x2 = 0;
        int dmg_y2 = 0;

        if (t && t->root) {
            render_node_cairo(t->root, t->active, bg_r, bg_g, bg_b,
                              default_fg_r, default_fg_g, default_fg_b,
                              1, &dmg_x1, &dmg_y1, &dmg_x2, &dmg_y2);
        }

        if (app.tabbar_dirty) {
            render_tabbar(bg_r, bg_g, bg_b, default_fg_r, default_fg_g, default_fg_b);
            int tb_y = app.height - get_tabbar_height();
            if (0 < dmg_x1) dmg_x1 = 0;
            if (tb_y < dmg_y1) dmg_y1 = tb_y;
            if (app.buf_width > dmg_x2) dmg_x2 = app.buf_width;
            if (app.buf_height > dmg_y2) dmg_y2 = app.buf_height;
            app.tabbar_dirty = 0;
        }

        if (dmg_x2 <= dmg_x1 || dmg_y2 <= dmg_y1) {
            app.needs_render = 0;
            return;
        }
        if (dmg_x1 < 0) dmg_x1 = 0;
        if (dmg_y1 < 0) dmg_y1 = 0;
        if (dmg_x2 > app.buf_width) dmg_x2 = app.buf_width;
        if (dmg_y2 > app.buf_height) dmg_y2 = app.buf_height;

        wl_surface_attach(app.surface, app.buffer, 0, 0);
        wl_surface_damage_buffer(app.surface, dmg_x1, dmg_y1, dmg_x2 - dmg_x1, dmg_y2 - dmg_y1);
    }

    if (!app.frame_callback) {
        app.frame_callback = wl_surface_frame(app.surface);
        wl_callback_add_listener(app.frame_callback, &frame_listener, NULL);
    }
    wl_surface_commit(app.surface);
    app.needs_render = 0;
}

static void frame_handle_done(void *data, struct wl_callback *callback, uint32_t time) {
    (void)data; (void)time;
    wl_callback_destroy(callback);
    app.frame_callback = NULL;
    if (app.needs_render) {
        render();
    }
}

static const struct wl_callback_listener frame_listener = {
    .done = frame_handle_done,
};

static void refresh_ui(void) {
    app.needs_render = 1;
    if (app.pointer && app.last_input_serial) {
        update_cursor_shape(app.last_input_serial);
    }
    if (app.configured && !app.frame_callback && app.num_tabs > 0 && app.display) {
        render();
        wl_display_flush(app.display);
    }
}

static void send_mouse_report(Pane *p, int button, int release, int col, int row) {
    if (!p || !p->mouse_reporting) return;
    char seq[32];
    int cb = release ? 3 : button;
    int sgr_btn = (button == 64) ? 64 : (button == 65) ? 65 : cb;
    snprintf(seq, sizeof(seq), "\033[<%d;%d;%d%c", sgr_btn, col + 1, row + 1, release ? 'm' : 'M');
    pty_write_fd(p->pty_master, seq, strlen(seq));
}

static void change_font_size(int delta) {
    app.font_size += delta;
    if (app.font_size < 6) app.font_size = 6;
    if (app.font_size > 72) app.font_size = 72;
    char new_font[128];
    snprintf(new_font, sizeof(new_font), "%s %d", app.font_family, app.font_size);
    free(app.font_name);
    app.font_name = strdup(new_font);
    update_font();
    layout_all_tabs();
    if (!app.frame_callback) render();
}

static void xdg_surface_handle_configure(void *data, struct xdg_surface *xdg_surface, uint32_t serial) {
    (void)data;
    xdg_surface_ack_configure(xdg_surface, serial);
    app.configured = 1;
    app.full_redraw = 1;
    app.needs_render = 1;
    if (app.num_tabs > 0) {
        int size_changed = (!app.buffer || app.buf_width != app.width || app.buf_height != app.height);
        if (size_changed) {
            sync_size_and_buffer();
            if (app.frame_callback) {
                wl_callback_destroy(app.frame_callback);
                app.frame_callback = NULL;
            }
        }
        if (!app.frame_callback) {
            render();
            wl_display_flush(app.display);
        }
    }
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_handle_configure,
};

static void xdg_toplevel_handle_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height, struct wl_array *states) {
    (void)data; (void)toplevel; (void)states;
    if (width > 0 && height > 0) {
        app.width = width;
        app.height = height;
    } else if (app.width == 0 || app.height == 0) {
        app.width = DEFAULT_WIDTH;
        app.height = DEFAULT_HEIGHT;
    }
}

static void xdg_toplevel_handle_close(void *data, struct xdg_toplevel *toplevel) {
    (void)data; (void)toplevel;
    app.running = 0;
}

static const struct xdg_toplevel_listener xdg_toplevel_listener = {
    .configure = xdg_toplevel_handle_configure,
    .close     = xdg_toplevel_handle_close,
};

static void xdg_wm_base_ping(void *data, struct xdg_wm_base *shell, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(shell, serial);
}

static const struct xdg_wm_base_listener xdg_wm_base_listener = {
    .ping = xdg_wm_base_ping,
};

static void pointer_handle_enter(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface, wl_fixed_t sx, wl_fixed_t sy) {
    (void)data; (void)pointer; (void)surface;
    app.last_input_serial = serial;
    app.mouse_x = wl_fixed_to_double(sx);
    app.mouse_y = wl_fixed_to_double(sy);
    update_cursor_shape(serial);
}

static void pointer_handle_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface) {
    (void)data; (void)pointer; (void)serial; (void)surface;
    if (app.hovered_sb_pane) {
        app.hovered_sb_pane = NULL;
        app.needs_render = 1;
    }
    if (app.sel_pane && app.sel_pane->sel_dragging) {
        Pane *sp = app.sel_pane;
        sp->sel_dragging = 0;
        if (!sp->sel_moved &&
            sp->sel_start_line == sp->sel_end_line &&
            sp->sel_start_col == sp->sel_end_col) {
            sp->sel_active = 0;
            app.sel_pane = NULL;
            pane_mark_all_dirty(sp);
        }
        app.needs_render = 1;
    }
    app.left_button_pressed = 0;
    app.middle_button_pressed = 0;
    app.middle_drag_pane = NULL;
    app.dragging_sb_pane = NULL;
    if (app.dragging_split || app.hovered_split) {
        app.dragging_split = NULL;
        app.hovered_split = NULL;
        app.needs_render = 1;
    }
}

static void scrollbar_metrics(const Pane *p, double *out_content_h, double *out_thumb_h, double *out_thumb_y) {
    double content_height = (double)(p->rows * app.font_height);
    if (content_height < 0.0) content_height = 0.0;
    double total_lines = (double)(p->rows + p->scrollback_count);
    double thumb_height = total_lines > 0.0 ? ((double)p->rows / total_lines * content_height) : content_height;
    if (thumb_height < 20.0) thumb_height = 20.0;
    if (thumb_height > content_height) thumb_height = content_height;
    double scroll_ratio = p->scrollback_count > 0 ? ((double)p->scrollback_offset / (double)p->scrollback_count) : 0.0;
    double thumb_y = (content_height - thumb_height) * (1.0 - scroll_ratio);
    if (out_content_h) *out_content_h = content_height;
    if (out_thumb_h) *out_thumb_h = thumb_height;
    if (out_thumb_y) *out_thumb_y = thumb_y;
}

static void pointer_handle_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t sx, wl_fixed_t sy) {
    (void)data; (void)pointer;
    app.mouse_x = wl_fixed_to_double(sx);
    app.mouse_y = wl_fixed_to_double(sy);

    if (app.dragging_split) {
        Node *sn = app.dragging_split;
        if (sn->type == NODE_SPLIT_V) {
            int avail = sn->pw - DIVIDER_SIZE;
            if (avail > 0) {
                double new_lw = app.mouse_x - (double)sn->px - (DIVIDER_SIZE / 2.0);
                double min_px = (double)((app.font_width > 0 ? app.font_width : 8) * 4);
                if (min_px * 2.0 > (double)avail) min_px = (double)avail / 4.0;
                if (new_lw < min_px) new_lw = min_px;
                if (new_lw > (double)avail - min_px) new_lw = (double)avail - min_px;
                sn->ratio = new_lw / (double)avail;
                layout_node(sn, sn->px, sn->py, sn->pw, sn->ph);
                app.full_redraw = 1;
                app.needs_render = 1;
            }
        } else if (sn->type == NODE_SPLIT_H) {
            int avail = sn->ph - DIVIDER_SIZE;
            if (avail > 0) {
                double new_th = app.mouse_y - (double)sn->py - (DIVIDER_SIZE / 2.0);
                double min_px = (double)((app.font_height > 0 ? app.font_height : 16) * 2);
                if (min_px * 2.0 > (double)avail) min_px = (double)avail / 4.0;
                if (new_th < min_px) new_th = min_px;
                if (new_th > (double)avail - min_px) new_th = (double)avail - min_px;
                sn->ratio = new_th / (double)avail;
                layout_node(sn, sn->px, sn->py, sn->pw, sn->ph);
                app.full_redraw = 1;
                app.needs_render = 1;
            }
        }
        return;
    }

    Node *div_hover = NULL;
    Node *hover_leaf = NULL;
    if (app.num_tabs > 0 && app.active_tab >= 0 && app.active_tab < app.num_tabs) {
        div_hover = find_divider_at(app.tabs[app.active_tab]->root, app.mouse_x, app.mouse_y);
        if (!div_hover) {
            hover_leaf = find_leaf_at(app.tabs[app.active_tab]->root, app.mouse_x, app.mouse_y);
        }
    }
    if (div_hover != app.hovered_split) {
        app.hovered_split = div_hover;
        app.full_redraw = 1;
        app.needs_render = 1;
    }
    Pane *hp = hover_leaf ? hover_leaf->pane : NULL;

    int desired_mode = 0;
    if (div_hover) {
        desired_mode = (div_hover->type == NODE_SPLIT_V) ? 2 : 3;
    } else if (hp && (!hp->is_altscreen || app.alt_pressed)) {
        double text_right_bound = (double)(hp->px + hp->pw - get_pane_sb_pad(hp));
        if (app.mouse_x >= hp->px && app.mouse_x < text_right_bound &&
            app.mouse_y >= hp->py && app.mouse_y < hp->py + hp->ph) {
            desired_mode = 1;
        }
    }
    if (desired_mode != app.current_cursor_mode) update_cursor_shape(time);

    Pane *new_hover_sb = NULL;
    if (hp && !hp->is_altscreen && hp->scrollback_count > 0 && hp->pw > SCROLLBAR_WIDTH + 16) {
        double content_height = (double)(hp->rows * app.font_height);
        double sb_x = (double)(hp->px + hp->pw) - SCROLLBAR_WIDTH - 4;
        if (app.mouse_x >= sb_x - 4 && app.mouse_x <= (double)(hp->px + hp->pw) &&
            app.mouse_y >= hp->py && app.mouse_y <= hp->py + content_height) {
            new_hover_sb = hp;
        }
    }
    if (app.dragging_sb_pane) new_hover_sb = app.dragging_sb_pane;
    if (new_hover_sb != app.hovered_sb_pane) {
        app.hovered_sb_pane = new_hover_sb;
        app.full_redraw = 1;
        app.needs_render = 1;
    }

    if (app.dragging_sb_pane) {
        Pane *dp = app.dragging_sb_pane;
        if (!dp->is_altscreen && dp->scrollback_count > 0) {
            double content_height, thumb_height, thumb_y;
            scrollbar_metrics(dp, &content_height, &thumb_height, &thumb_y);
            double track_space = content_height - thumb_height;
            if (track_space > 0.0) {
                double new_thumb_y = (app.mouse_y - (double)dp->py) - app.sb_drag_grab_offset;
                if (new_thumb_y < 0.0) new_thumb_y = 0.0;
                if (new_thumb_y > track_space) new_thumb_y = track_space;
                int new_offset = (int)((1.0 - (new_thumb_y / track_space)) * (double)dp->scrollback_count + 0.5);
                if (new_offset < 0) new_offset = 0;
                if (new_offset > dp->scrollback_count) new_offset = dp->scrollback_count;
                if (new_offset != dp->scrollback_offset) {
                    dp->scrollback_offset = new_offset;
                    pane_mark_all_dirty(dp);
                    app.needs_render = 1;
                }
            }
        }
        return;
    }

    if (app.sel_pane && app.sel_pane->sel_dragging) {
        Pane *sp = app.sel_pane;
        double content_height = (double)(sp->rows * app.font_height);
        if (!sp->is_altscreen && sp->scrollback_count > 0) {
            if (app.mouse_y < sp->py && sp->scrollback_offset < sp->scrollback_count) {
                sp->scrollback_offset++;
            } else if (app.mouse_y > sp->py + content_height && sp->scrollback_offset > 0) {
                sp->scrollback_offset--;
            }
        }
        int line, col;
        mouse_to_abs_pos(sp, app.mouse_x, app.mouse_y, &line, &col);
        if (line != sp->sel_end_line || col != sp->sel_end_col) {
            sp->sel_end_line = line;
            sp->sel_end_col = col;
            sp->sel_moved = 1;
            sp->sel_active = 1;
            pane_mark_all_dirty(sp);
        }
        app.needs_render = 1;
        return;
    }

    if (app.middle_button_pressed && app.middle_drag_pane) {
        Pane *mp = app.middle_drag_pane;
        if (!mp->is_altscreen && mp->scrollback_count > 0) {
            int fh = app.font_height > 0 ? app.font_height : 16;
            int new_offset = app.middle_drag_start_offset + (int)((app.mouse_y - app.middle_drag_start_y) / (double)fh);
            if (new_offset < 0) new_offset = 0;
            if (new_offset > mp->scrollback_count) new_offset = mp->scrollback_count;
            if (new_offset != mp->scrollback_offset) {
                mp->scrollback_offset = new_offset;
                pane_mark_all_dirty(mp);
                app.needs_render = 1;
            }
        }
        return;
    }

    if (hp && hp->mouse_reporting && app.left_button_pressed) {
        int fh = app.font_height > 0 ? app.font_height : 16;
        int row = (int)((app.mouse_y - hp->py) / fh);
        if (row < 0) row = 0;
        if (row >= hp->rows) row = hp->rows - 1;
        int col = pango_x_to_col(hp, row, app.mouse_x - hp->px);
        if (col < 0) col = 0;
        if (col >= hp->cols) col = hp->cols - 1;
        send_mouse_report(hp, 32, 0, col, row);
    }
}

static void pointer_handle_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time, uint32_t button, uint32_t state) {
    (void)data; (void)pointer; (void)time;
    app.last_input_serial = serial;

    if (app.num_tabs <= 0 || app.active_tab < 0 || app.active_tab >= app.num_tabs) return;
    Tab *t = app.tabs[app.active_tab];

    if (button == 0x110 && state == WL_POINTER_BUTTON_STATE_PRESSED) {
        int tb_y = app.height - get_tabbar_height();
        if (app.mouse_y >= tb_y) {
            for (int i = 0; i < app.num_tabs; i++) {
                if (app.tabs[i]->bar_x1 >= 0 &&
                    app.mouse_x >= app.tabs[i]->bar_x1 &&
                    app.mouse_x <= app.tabs[i]->bar_x2) {
                    app.active_tab = i;
                    app.full_redraw = 1;
                    app.needs_render = 1;
                    break;
                }
            }
            return;
        }
    }

    if (button == 0x110 && state == WL_POINTER_BUTTON_STATE_PRESSED) {
        Node *div_node = find_divider_at(t->root, app.mouse_x, app.mouse_y);
        if (div_node) {
            app.left_button_pressed = 1;
            app.dragging_split = div_node;
            app.hovered_split = div_node;
            update_cursor_shape(serial);
            app.needs_render = 1;
            return;
        }
    }

    Node *target = find_leaf_at(t->root, app.mouse_x, app.mouse_y);
    Pane *p = target ? target->pane : NULL;

    if (button == 0x110) {
        if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
            app.left_button_pressed = 1;
            if (!p) return;

            if (target != t->active) {
                t->active = target;
                app.full_redraw = 1;
                app.needs_render = 1;
            }

            int fh = app.font_height > 0 ? app.font_height : 16;
            int row = (int)((app.mouse_y - p->py) / fh);
            if (row < 0) row = 0;
            if (row >= p->rows) row = p->rows - 1;
            int col = pango_x_to_col(p, row, app.mouse_x - p->px);
            if (col < 0) col = 0;
            if (col >= p->cols) col = p->cols - 1;

            if (!p->is_altscreen && p->scrollback_count > 0 && p->pw > SCROLLBAR_WIDTH + 16 &&
                app.mouse_x >= (double)(p->px + p->pw) - SCROLLBAR_WIDTH - 10) {
                double content_height, thumb_height, thumb_y;
                scrollbar_metrics(p, &content_height, &thumb_height, &thumb_y);
                double rel_y = app.mouse_y - (double)p->py;
                if (rel_y >= 0.0 && rel_y <= content_height) {
                    app.dragging_sb_pane = p;
                    if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_height) {
                        app.sb_drag_grab_offset = rel_y - thumb_y;
                    } else {
                        app.sb_drag_grab_offset = thumb_height * 0.5;
                        double track_space = content_height - thumb_height;
                        if (track_space > 0.0) {
                            double new_thumb_y = rel_y - app.sb_drag_grab_offset;
                            if (new_thumb_y < 0.0) new_thumb_y = 0.0;
                            if (new_thumb_y > track_space) new_thumb_y = track_space;
                            int new_offset = (int)((1.0 - (new_thumb_y / track_space)) * (double)p->scrollback_count + 0.5);
                            if (new_offset < 0) new_offset = 0;
                            if (new_offset > p->scrollback_count) new_offset = p->scrollback_count;
                            if (new_offset != p->scrollback_offset) {
                                p->scrollback_offset = new_offset;
                                pane_mark_all_dirty(p);
                            }
                        }
                    }
                    app.needs_render = 1;
                    return;
                }
            }

            if (app.alt_pressed) {
                if (app.sel_pane) {
                    if (app.sel_pane->sel_active) {
                        pane_mark_all_dirty(app.sel_pane);
                    }
                    app.sel_pane->sel_active = 0;
                    app.sel_pane->sel_dragging = 0;
                }
                int abs_line;
                mouse_to_abs_pos(p, app.mouse_x, app.mouse_y, &abs_line, &col);
                p->sel_active = 0;
                p->sel_dragging = 1;
                p->sel_moved = 0;
                p->sel_start_line = abs_line;
                p->sel_start_col = col;
                p->sel_end_line = abs_line;
                p->sel_end_col = col;
                app.sel_pane = p;
                app.last_autoscroll_ms = get_time_ms();
                app.needs_render = 1;
                return;
            }

            if (app.sel_pane && !p->mouse_reporting) {
                pane_mark_all_dirty(app.sel_pane);
                app.sel_pane->sel_active = 0;
                app.sel_pane->sel_dragging = 0;
                app.sel_pane = NULL;
                app.needs_render = 1;
            }
            if (p->mouse_reporting) {
                send_mouse_report(p, 0, 0, col, row);
            }
        } else if (state == WL_POINTER_BUTTON_STATE_RELEASED) {
            app.left_button_pressed = 0;
            app.dragging_sb_pane = NULL;
            if (app.dragging_split) {
                app.dragging_split = NULL;
                update_cursor_shape(serial);
                app.needs_render = 1;
                return;
            }
            if (app.sel_pane && app.sel_pane->sel_dragging) {
                Pane *sp = app.sel_pane;
                sp->sel_dragging = 0;
                if (!sp->sel_moved && sp->sel_start_line == sp->sel_end_line && sp->sel_start_col == sp->sel_end_col) {
                    sp->sel_active = 0;
                    app.sel_pane = NULL;
                    pane_mark_all_dirty(sp);
                }
                app.needs_render = 1;
                return;
            }
            if (p && p->mouse_reporting) {
                int fh = app.font_height > 0 ? app.font_height : 16;
                int row = (int)((app.mouse_y - p->py) / fh);
                if (row < 0) row = 0;
                if (row >= p->rows) row = p->rows - 1;
                int col = pango_x_to_col(p, row, app.mouse_x - p->px);
                if (col < 0) col = 0;
                if (col >= p->cols) col = p->cols - 1;
                send_mouse_report(p, 0, 1, col, row);
            }
        }
        app.needs_render = 1;
    } else if (button == 0x111) {
        if (state == WL_POINTER_BUTTON_STATE_PRESSED && p) {
            app.middle_button_pressed = 1;
            app.middle_drag_pane = p;
            app.middle_drag_start_y = app.mouse_y;
            app.middle_drag_start_offset = p->scrollback_offset;
        } else if (state == WL_POINTER_BUTTON_STATE_RELEASED) {
            app.middle_button_pressed = 0;
            app.middle_drag_pane = NULL;
        }
        app.needs_render = 1;
    }
}

static void pointer_handle_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis, wl_fixed_t value) {
    (void)data; (void)pointer; (void)time; (void)axis;
    double delta = wl_fixed_to_double(value);
    if (delta == 0 || app.num_tabs <= 0) return;

    Node *target = find_leaf_at(app.tabs[app.active_tab]->root, app.mouse_x, app.mouse_y);
    Pane *p = target ? target->pane : active_pane();
    if (!p) return;

    if (p->is_altscreen && p->mouse_reporting && !(app.sel_pane && app.sel_pane->sel_dragging)) {
        int fh = app.font_height > 0 ? app.font_height : 16;
        int row = (int)((app.mouse_y - p->py) / fh);
        int col = pango_x_to_col(p, row, app.mouse_x - p->px);
        send_mouse_report(p, (delta > 0) ? 65 : 64, 0, col, row);
        return;
    }
    if (!p->is_altscreen) {
        int new_offset = p->scrollback_offset + (delta > 0 ? -3 : 3);
        if (new_offset < 0) new_offset = 0;
        if (new_offset > p->scrollback_count) new_offset = p->scrollback_count;
        if (new_offset != p->scrollback_offset) {
            p->scrollback_offset = new_offset;
            pane_mark_all_dirty(p);
        }
        if (app.sel_pane == p && p->sel_dragging) {
            int line, col;
            mouse_to_abs_pos(p, app.mouse_x, app.mouse_y, &line, &col);
            p->sel_end_line = line;
            p->sel_end_col = col;
            p->sel_moved = 1;
            p->sel_active = 1;
        }
        app.needs_render = 1;
    }
}

static void pointer_handle_frame(void *data, struct wl_pointer *pointer) { (void)data; (void)pointer; }
static void pointer_handle_axis_source(void *data, struct wl_pointer *pointer, uint32_t axis_source) { (void)data; (void)pointer; (void)axis_source; }
static void pointer_handle_axis_stop(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis) { (void)data; (void)pointer; (void)time; (void)axis; }

static void pointer_handle_axis_discrete(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t discrete) {
    (void)data; (void)pointer; (void)axis;
    if (discrete == 0 || app.num_tabs <= 0) return;

    Node *target = find_leaf_at(app.tabs[app.active_tab]->root, app.mouse_x, app.mouse_y);
    Pane *p = target ? target->pane : active_pane();
    if (!p) return;

    if (p->is_altscreen && p->mouse_reporting && !(app.sel_pane && app.sel_pane->sel_dragging)) {
        int fh = app.font_height > 0 ? app.font_height : 16;
        int row = (int)((app.mouse_y - p->py) / fh);
        int col = pango_x_to_col(p, row, app.mouse_x - p->px);
        int btn = (discrete > 0) ? 65 : 64;
        for (int i = 0; i < abs(discrete); i++) send_mouse_report(p, btn, 0, col, row);
        return;
    }
    if (!p->is_altscreen) {
        int new_offset = p->scrollback_offset + (discrete * -3);
        if (new_offset < 0) new_offset = 0;
        if (new_offset > p->scrollback_count) new_offset = p->scrollback_count;
        if (new_offset != p->scrollback_offset) {
            p->scrollback_offset = new_offset;
            pane_mark_all_dirty(p);
        }
        if (app.sel_pane == p && p->sel_dragging) {
            int line, col;
            mouse_to_abs_pos(p, app.mouse_x, app.mouse_y, &line, &col);
            p->sel_end_line = line;
            p->sel_end_col = col;
            p->sel_moved = 1;
            p->sel_active = 1;
        }
        app.needs_render = 1;
    }
}

static const struct wl_pointer_listener pointer_listener = {
    .enter          = pointer_handle_enter,
    .leave          = pointer_handle_leave,
    .motion         = pointer_handle_motion,
    .button         = pointer_handle_button,
    .axis           = pointer_handle_axis,
    .frame          = pointer_handle_frame,
    .axis_source    = pointer_handle_axis_source,
    .axis_stop      = pointer_handle_axis_stop,
    .axis_discrete  = pointer_handle_axis_discrete,
};

static void keyboard_keymap(void *data, struct wl_keyboard *kb, uint32_t format, int fd, uint32_t size) {
    (void)data; (void)kb;
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { close(fd); return; }
    char *map_str = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (map_str == MAP_FAILED) { close(fd); return; }
    if (app.xkb_state) {
        xkb_state_unref(app.xkb_state);
        app.xkb_state = NULL;
    }
    if (app.xkb_keymap) {
        xkb_keymap_unref(app.xkb_keymap);
        app.xkb_keymap = NULL;
    }
    app.xkb_keymap = xkb_keymap_new_from_string(app.xkb_ctx, map_str, XKB_KEYMAP_FORMAT_TEXT_V1, 0);
    munmap(map_str, size);
    close(fd);
    if (app.xkb_keymap) {
        app.xkb_state = xkb_state_new(app.xkb_keymap);
        app.mod_ctrl_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_CTRL);
        app.mod_alt_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_ALT);
        app.mod_shift_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_SHIFT);
    } else {
        app.mod_ctrl_idx = XKB_MOD_INVALID;
        app.mod_alt_idx = XKB_MOD_INVALID;
        app.mod_shift_idx = XKB_MOD_INVALID;
    }
}

static xkb_keysym_t get_latin_sym(uint32_t keycode, int shift) {
    if (!app.xkb_keymap) return XKB_KEY_NoSymbol;
    xkb_layout_index_t num_layouts = xkb_keymap_num_layouts(app.xkb_keymap);
    for (xkb_layout_index_t g = 0; g < num_layouts; g++) {
        const xkb_keysym_t *syms = NULL;
        int n = xkb_keymap_key_get_syms_by_level(app.xkb_keymap, keycode, g, shift ? 1 : 0, &syms);
        if (n > 0 && syms && syms[0] >= 0x20 && syms[0] <= 0x7e) {
            return syms[0];
        }
        if (shift) {
            n = xkb_keymap_key_get_syms_by_level(app.xkb_keymap, keycode, g, 0, &syms);
            if (n > 0 && syms && syms[0] >= 0x20 && syms[0] <= 0x7e) {
                return syms[0];
            }
        }
    }
    return XKB_KEY_NoSymbol;
}

static int ctrl_sym_to_byte(xkb_keysym_t sym, char *out) {
    xkb_keysym_t lo = xkb_keysym_to_lower(sym);
    if (lo >= 'a' && lo <= 'z') {
        *out = (char)(lo - 'a' + 1);
        return 1;
    }
    if (sym == '@' || sym == ' ') {
        *out = 0x00;
        return 1;
    }
    if (sym == '[') { *out = 0x1b; return 1; }
    if (sym == '\\') { *out = 0x1c; return 1; }
    if (sym == ']') { *out = 0x1d; return 1; }
    if (sym == '^' || sym == '6') { *out = 0x1e; return 1; }
    if (sym == '_' || sym == '/') { *out = 0x1f; return 1; }
    if (sym == '?') { *out = 0x7f; return 1; }
    return 0;
}

static int handle_prefix_command(xkb_keysym_t sym, xkb_keysym_t latin_sym, int ctrl, char utf8_ch) {
    app.prefix_mode = 0;
    app.tabbar_dirty = 1;
    app.needs_render = 1;

    Pane *ap = active_pane();

    if (sym == XKB_KEY_Escape) {
        return 1;
    }
    xkb_keysym_t eff_sym = (sym >= 0x20 && sym <= 0x7e) ? sym : ((latin_sym != XKB_KEY_NoSymbol) ? latin_sym : sym);
    xkb_keysym_t eff_lo = xkb_keysym_to_lower(eff_sym);
    if (ctrl && (eff_lo == XKB_KEY_s || sym == XKB_KEY_Cyrillic_yeru || sym == XKB_KEY_Cyrillic_YERU)) {
        if (ap) pty_write_fd(ap->pty_master, "\x13", 1);
        return 1;
    }

    char cmd = (eff_lo >= '0' && eff_lo <= '9') ? (char)eff_lo : (char)tolower((unsigned char)utf8_ch);
    if (eff_lo == XKB_KEY_c || sym == XKB_KEY_Cyrillic_es || sym == XKB_KEY_Cyrillic_ES) cmd = KEY_NEW_TAB;
    else if (sym == XKB_KEY_n || sym == XKB_KEY_N || sym == XKB_KEY_Cyrillic_te || sym == XKB_KEY_Cyrillic_TE) cmd = KEY_NEXT_TAB;
    else if (sym == XKB_KEY_p || sym == XKB_KEY_P || sym == XKB_KEY_Cyrillic_ze || sym == XKB_KEY_Cyrillic_ZE) cmd = KEY_PREV_TAB;
    else if (sym == XKB_KEY_x || sym == XKB_KEY_X || sym == XKB_KEY_Cyrillic_che || sym == XKB_KEY_Cyrillic_CHE) cmd = KEY_CLOSE;
    else if (sym == XKB_KEY_i || sym == XKB_KEY_I || sym == XKB_KEY_Cyrillic_sha || sym == XKB_KEY_Cyrillic_SHA) cmd = KEY_SPLIT_V;
    else if (sym == XKB_KEY_u || sym == XKB_KEY_U || sym == XKB_KEY_Cyrillic_ghe || sym == XKB_KEY_Cyrillic_GHE) cmd = KEY_SPLIT_H;
    else if (sym == XKB_KEY_o || sym == XKB_KEY_O || sym == XKB_KEY_Cyrillic_shcha || sym == XKB_KEY_Cyrillic_SHCHA) cmd = KEY_NEXT_PANE;

    if (cmd == KEY_NEW_TAB) {
        char cwd[PATH_MAX];
        get_pane_cwd(ap, cwd, sizeof(cwd));
        (void)create_tab(cwd, NULL, NULL);
    } else if (cmd == KEY_NEXT_TAB) {
        if (app.num_tabs > 1) {
            app.active_tab = (app.active_tab + 1) % app.num_tabs;
            app.full_redraw = 1;
            refresh_ui();
        }
    } else if (cmd == KEY_PREV_TAB) {
        if (app.num_tabs > 1) {
            app.active_tab = (app.active_tab - 1 + app.num_tabs) % app.num_tabs;
            app.full_redraw = 1;
            refresh_ui();
        }
    } else if (cmd >= '1' && cmd <= '9') {
        int target = cmd - '1';
        if (target < app.num_tabs) {
            app.active_tab = target;
            app.full_redraw = 1;
            refresh_ui();
        }
    } else if (cmd == '0') {
        if (app.num_tabs >= 10) {
            app.active_tab = 9;
            app.full_redraw = 1;
            refresh_ui();
        }
    } else if (cmd == KEY_SPLIT_V) {
        split_active_pane(1);
    } else if (cmd == KEY_SPLIT_H) {
        split_active_pane(0);
    } else if (cmd == KEY_NEXT_PANE) {
        cycle_active_pane();
    } else if (cmd == KEY_CLOSE) {
        if (app.num_tabs > 0 && app.tabs[app.active_tab]->active) {
            close_node(app.tabs[app.active_tab], app.active_tab, app.tabs[app.active_tab]->active);
            if (app.num_tabs == 0) app.running = 0;
        }
    }
    return 1;
}

static void keyboard_key(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
    (void)data; (void)kb; (void)time;
    app.last_input_serial = serial;
    uint32_t keycode = key + 8;
    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        if (app.held_keycode == keycode) { app.held_keycode = 0; app.held_bytes_len = 0; }
        if (app.active_bind_keycode == keycode) { app.active_bind_keycode = 0; }
        return;
    }

    if (state == WL_KEYBOARD_KEY_STATE_PRESSED && app.xkb_state && app.xkb_keymap) {
        uint32_t mods = xkb_state_serialize_mods(app.xkb_state, XKB_STATE_MODS_DEPRESSED | XKB_STATE_MODS_LATCHED | XKB_STATE_MODS_EFFECTIVE);
        int ctrl = (app.mod_ctrl_idx != XKB_MOD_INVALID && (mods & (1 << app.mod_ctrl_idx))) ? 1 : 0;
        int alt = (app.mod_alt_idx != XKB_MOD_INVALID && (mods & (1 << app.mod_alt_idx))) ? 1 : 0;
        int shift = (app.mod_shift_idx != XKB_MOD_INVALID && (mods & (1 << app.mod_shift_idx))) ? 1 : 0;

        xkb_keysym_t sym = xkb_state_key_get_one_sym(app.xkb_state, keycode);
        if (sym == XKB_KEY_Shift_L || sym == XKB_KEY_Shift_R || sym == XKB_KEY_Control_L || sym == XKB_KEY_Control_R ||
            sym == XKB_KEY_Alt_L || sym == XKB_KEY_Alt_R || sym == XKB_KEY_Super_L || sym == XKB_KEY_Super_R) return;
        xkb_keysym_t latin_sym = (sym >= 0x20 && sym <= 0x7e) ? sym : get_latin_sym(keycode, shift);
        xkb_keysym_t bind_sym = xkb_keysym_to_lower(sym);
        xkb_keysym_t latin_lo = (latin_sym != XKB_KEY_NoSymbol) ? xkb_keysym_to_lower(latin_sym) : XKB_KEY_NoSymbol;

        Pane *ap = active_pane();

        if (ctrl && shift && !alt &&
            (bind_sym == XKB_KEY_c || latin_lo == XKB_KEY_c ||
             sym == XKB_KEY_Cyrillic_es || sym == XKB_KEY_Cyrillic_ES)) {
            Pane *cp = (app.sel_pane && app.sel_pane->sel_active) ? app.sel_pane : ap;
            if (cp && cp->sel_active) {
                copy_selection_to_clipboard(cp, serial);
                return;
            }
        }

        if (app.prefix_mode) {
            char tmp[16] = {0};
            xkb_state_key_get_utf8(app.xkb_state, keycode, tmp, sizeof(tmp));
            handle_prefix_command(sym, latin_sym, ctrl, tmp[0]);
            app.held_keycode = 0;
            app.held_bytes_len = 0;
            return;
        }

        if (ctrl && !alt && !shift &&
            (bind_sym == XKB_KEY_s || latin_lo == XKB_KEY_s ||
             sym == XKB_KEY_Cyrillic_yeru || sym == XKB_KEY_Cyrillic_YERU)) {
            app.prefix_mode = 1;
            app.tabbar_dirty = 1;
            app.needs_render = 1;
            app.held_keycode = 0;
            app.held_bytes_len = 0;
            return;
        }

        for (int i = 0; i < app.binds_count; i++) {
            xkb_keysym_t cfg_sym = xkb_keysym_to_lower(app.binds[i].sym);
            if ((cfg_sym == bind_sym || (latin_lo != XKB_KEY_NoSymbol && cfg_sym == latin_lo)) &&
                app.binds[i].need_ctrl == ctrl && app.binds[i].need_shift == shift && app.binds[i].need_alt == alt) {
                if (app.active_bind_keycode == keycode) return;
                app.active_bind_keycode = keycode;
                app.held_keycode = 0;
                app.held_bytes_len = 0;

                for (int a = 0; a < app.binds[i].actions_count; a++) {
                    const char *action = app.binds[i].actions[a];
                    if (strcmp(action, "font_increase") == 0) change_font_size(1);
                    else if (strcmp(action, "font_decrease") == 0) change_font_size(-1);
                    else if (ap && (strcasecmp(action, "Return") == 0 || strcasecmp(action, "Enter") == 0)) pty_write_fd(ap->pty_master, "\r", 1);
                    else if (ap) {
                        for (int j = 0; action[j] != '\0'; j++) {
                            if (action[j] == '\\' && action[j+1] != '\0') {
                                char next = action[j+1];
                                if (next == 'n' || next == 'r') { pty_write_fd(ap->pty_master, "\r", 1); j++; }
                                else if (next == 't') { pty_write_fd(ap->pty_master, "\t", 1); j++; }
                                else if (next == 'b') { pty_write_fd(ap->pty_master, "\x7f", 1); j++; }
                                else if (next == 'e') { pty_write_fd(ap->pty_master, "\x1b", 1); j++; }
                                else pty_write_fd(ap->pty_master, &action[j], 1);
                            } else if (action[j] == '\n') {
                                pty_write_fd(ap->pty_master, "\r", 1);
                            } else {
                                pty_write_fd(ap->pty_master, &action[j], 1);
                            }
                        }
                    }
                }
                return;
            }
        }

        if (!ap) return;

        if ((keycode == 36 || sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) && shift && !ap->is_altscreen) {
            if (app.sel_pane) {
                app.sel_pane->sel_active = 0;
                app.sel_pane->sel_dragging = 0;
                app.sel_pane = NULL;
            }
            pty_write_fd(ap->pty_master, "\\\n", 2);
            ap->scrollback_offset = 0;
            app.needs_render = 1;
            app.held_keycode = keycode;
            app.held_bytes_len = 2;
            memcpy(app.held_bytes, "\\\n", 2);
            app.next_repeat_time_ms = get_time_ms() + (app.repeat_delay_ms > 0 ? app.repeat_delay_ms : 250);
            return;
        }

        if (ctrl && !alt && !shift &&
            (bind_sym == XKB_KEY_l || latin_lo == XKB_KEY_l ||
             sym == XKB_KEY_Cyrillic_de || sym == XKB_KEY_Cyrillic_DE) &&
            !ap->is_altscreen) {
            clear_pane_history(ap);
            pty_write_fd(ap->pty_master, "\x0c", 1);
            return;
        }

        if (ctrl && !alt && !shift && (bind_sym == XKB_KEY_c || latin_lo == XKB_KEY_c || sym == XKB_KEY_Cyrillic_es || sym == XKB_KEY_Cyrillic_ES)) {
            if (app.sel_pane) {
                pane_mark_all_dirty(app.sel_pane);
                app.sel_pane->sel_active = 0;
                app.sel_pane->sel_dragging = 0;
                app.sel_pane = NULL;
                app.needs_render = 1;
            }
            ap->scrollback_offset = 0;
            if (ap->is_altscreen) {
                pty_write_fd(ap->pty_master, "\x03", 1);
            } else {
                pid_t fg_pgrp = tcgetpgrp(ap->pty_master);
                if (fg_pgrp > 1) kill(-fg_pgrp, SIGINT);
                else if (ap->pid > 0) kill(-ap->pid, SIGINT);
                pty_write_fd(ap->pty_master, "\x03", 1);
                app.needs_render = 1;
            }
            return;
        }

        if (ap->scrollback_offset > 0 && !ctrl && !alt) {
            ap->scrollback_offset = 0;
            pane_mark_all_dirty(ap);
            app.needs_render = 1;
        }

        char buf[32] = {0};
        int len = 0;

        if (keycode == 22 || sym == 65288 || sym == XKB_KEY_BackSpace) {
            buf[0] = ctrl ? 0x17 : 0x7f;
            len = 1;
        } else if (sym == XKB_KEY_Delete || sym == XKB_KEY_KP_Delete) { memcpy(buf, "\033[3~", 4); len = 4; }
        else if (sym == XKB_KEY_Insert || sym == XKB_KEY_KP_Insert) { memcpy(buf, "\033[2~", 4); len = 4; }
        else if (sym == XKB_KEY_Home || sym == XKB_KEY_KP_Home) { memcpy(buf, "\033[H", 3); len = 3; }
        else if (sym == XKB_KEY_End || sym == XKB_KEY_KP_End) { memcpy(buf, "\033[F", 3); len = 3; }
        else if (sym == XKB_KEY_Page_Up || sym == XKB_KEY_KP_Page_Up) { memcpy(buf, "\033[5~", 4); len = 4; }
        else if (sym == XKB_KEY_Page_Down || sym == XKB_KEY_KP_Page_Down) { memcpy(buf, "\033[6~", 4); len = 4; }
        else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) { buf[0] = '\r'; len = 1; }
        else if (sym == XKB_KEY_Tab) { buf[0] = '\t'; len = 1; }
        else if (sym == XKB_KEY_Escape) { buf[0] = '\x1b'; len = 1; }
        else if (sym == XKB_KEY_Up) { memcpy(buf, "\033[A", 3); len = 3; }
        else if (sym == XKB_KEY_Down) { memcpy(buf, "\033[B", 3); len = 3; }
        else if (sym == XKB_KEY_Right) {
            if (ctrl) { memcpy(buf, "\033[1;5C", 6); len = 6; }
            else { memcpy(buf, "\033[C", 3); len = 3; }
        } else if (sym == XKB_KEY_Left) {
            if (ctrl) { memcpy(buf, "\033[1;5D", 6); len = 6; }
            else { memcpy(buf, "\033[D", 3); len = 3; }
        } else if (ctrl && !alt && latin_sym != XKB_KEY_NoSymbol && ctrl_sym_to_byte(latin_sym, &buf[0])) {
            len = 1;
        } else if (ctrl && alt && latin_sym != XKB_KEY_NoSymbol && ctrl_sym_to_byte(latin_sym, &buf[1])) {
            buf[0] = '\033';
            len = 2;
        } else if (alt && !ctrl && sym > 0x7f && latin_sym >= 0x20 && latin_sym <= 0x7e) {
            buf[0] = '\033';
            buf[1] = (char)latin_sym;
            len = 2;
        } else {
            len = xkb_state_key_get_utf8(app.xkb_state, keycode, buf, sizeof(buf));
        }

        if (len > 0) {
            if (app.sel_pane) {
                pane_mark_all_dirty(app.sel_pane);
                app.sel_pane->sel_active = 0;
                app.sel_pane->sel_dragging = 0;
                app.sel_pane = NULL;
                app.needs_render = 1;
            }
            if (alt && buf[0] != '\033' && len < (int)sizeof(buf) - 1) {
                memmove(buf + 1, buf, (size_t)len);
                buf[0] = '\033';
                len++;
            }
            pty_write_fd(ap->pty_master, buf, (size_t)len);
            app.held_keycode = keycode;
            app.held_bytes_len = len;
            memcpy(app.held_bytes, buf, (size_t)len);
            app.next_repeat_time_ms = get_time_ms() + (app.repeat_delay_ms > 0 ? app.repeat_delay_ms : 250);
        }
    }
}

static void keyboard_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf) {
    (void)d; (void)k; (void)s; (void)sf;
    app.held_keycode = 0;
    app.held_bytes_len = 0;
    app.active_bind_keycode = 0;
    app.alt_pressed = 0;
    app.ctrl_pressed = 0;
    app.shift_pressed = 0;
    if (app.sel_pane && app.sel_pane->sel_dragging) {
        Pane *sp = app.sel_pane;
        sp->sel_dragging = 0;
        if (!sp->sel_moved && sp->sel_start_line == sp->sel_end_line && sp->sel_start_col == sp->sel_end_col) {
            sp->sel_active = 0;
            app.sel_pane = NULL;
            pane_mark_all_dirty(sp);
        }
        app.needs_render = 1;
    }
    app.left_button_pressed = 0;
    app.middle_button_pressed = 0;
    app.middle_drag_pane = NULL;
    app.dragging_sb_pane = NULL;
}

static void keyboard_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *k2) {
    (void)d; (void)k; (void)sf; (void)k2;
    app.last_input_serial = s;
    app.full_redraw = 1;
    refresh_ui();
}

static void keyboard_modifiers(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t md, uint32_t ml, uint32_t mk, uint32_t g) {
    (void)d; (void)k; (void)serial;
    if (app.xkb_state && app.xkb_keymap) {
        xkb_state_update_mask(app.xkb_state, md, ml, mk, 0, 0, g);
        uint32_t mods = xkb_state_serialize_mods(app.xkb_state, XKB_STATE_MODS_DEPRESSED | XKB_STATE_MODS_LATCHED | XKB_STATE_MODS_EFFECTIVE);
        app.ctrl_pressed = (app.mod_ctrl_idx != XKB_MOD_INVALID && (mods & (1 << app.mod_ctrl_idx))) ? 1 : 0;
        app.alt_pressed = (app.mod_alt_idx != XKB_MOD_INVALID && (mods & (1 << app.mod_alt_idx))) ? 1 : 0;
        app.shift_pressed = (app.mod_shift_idx != XKB_MOD_INVALID && (mods & (1 << app.mod_shift_idx))) ? 1 : 0;
    }
}

static void keyboard_repeat_info(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    (void)d; (void)k;
    app.repeat_rate_hz = rate > 0 ? rate : 30;
    app.repeat_delay_ms = delay > 0 ? delay : 250;
}

static const struct wl_keyboard_listener keyboard_keyboard_listener = {
    .keymap       = keyboard_keymap,
    .enter        = keyboard_enter,
    .leave        = keyboard_leave,
    .key          = keyboard_key,
    .modifiers    = keyboard_modifiers,
    .repeat_info  = keyboard_repeat_info,
};

static void seat_handle_capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
    (void)data;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !app.keyboard) {
        app.keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(app.keyboard, &keyboard_keyboard_listener, NULL);
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !app.pointer) {
        app.pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(app.pointer, &pointer_listener, NULL);
        app.cursor_theme = wl_cursor_theme_load(NULL, 24, app.shm);
        if (app.cursor_theme) {
            app.cursor_text = wl_cursor_theme_get_cursor(app.cursor_theme, "xterm");
            if (!app.cursor_text) app.cursor_text = wl_cursor_theme_get_cursor(app.cursor_theme, "text");
            app.cursor_default = wl_cursor_theme_get_cursor(app.cursor_theme, "left_ptr");
            app.cursor_h_resize = wl_cursor_theme_get_cursor(app.cursor_theme, "ew-resize");
            if (!app.cursor_h_resize) app.cursor_h_resize = wl_cursor_theme_get_cursor(app.cursor_theme, "sb_h_double_arrow");
            app.cursor_v_resize = wl_cursor_theme_get_cursor(app.cursor_theme, "ns-resize");
            if (!app.cursor_v_resize) app.cursor_v_resize = wl_cursor_theme_get_cursor(app.cursor_theme, "sb_v_double_arrow");
        }
    }
    if (app.data_device_manager && !app.data_device) {
        app.data_device = wl_data_device_manager_get_data_device(app.data_device_manager, app.seat);
    }
}

static void seat_handle_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data; (void)seat; (void)name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_handle_capabilities,
    .name         = seat_handle_name,
};

static void registry_global(void *data, struct wl_registry *reg, uint32_t id, const char *interface, uint32_t ver) {
    (void)data; (void)ver;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        app.compositor = wl_registry_bind(reg, id, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        app.shm = wl_registry_bind(reg, id, &wl_shm_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        app.xdg_wm_base = wl_registry_bind(reg, id, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(app.xdg_wm_base, &xdg_wm_base_listener, NULL);
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        app.seat = wl_registry_bind(reg, id, &wl_seat_interface, 5);
        wl_seat_add_listener(app.seat, &seat_listener, NULL);
    } else if (strcmp(interface, wl_data_device_manager_interface.name) == 0) {
        app.data_device_manager = wl_registry_bind(reg, id, &wl_data_device_manager_interface, 1);
        if (app.seat && !app.data_device) {
            app.data_device = wl_data_device_manager_get_data_device(app.data_device_manager, app.seat);
        }
    }
}

static void registry_global_remove(void *data, struct wl_registry *reg, uint32_t id) {
    (void)data; (void)reg; (void)id;
}

static const struct wl_registry_listener registry_listener = {
    .global        = registry_global,
    .global_remove = registry_global_remove,
};

static char *join_args(const char *first, int argc, char *argv[], int start_idx) {
    size_t total_len = 0;
    if (first) total_len += strlen(first);
    for (int i = start_idx; i < argc; i++) {
        if (total_len > 0 || i > start_idx) total_len += 1;
        total_len += strlen(argv[i]);
    }
    char *res = malloc(total_len + 1);
    if (!res) return NULL;
    char *p = res;
    if (first) {
        size_t len = strlen(first);
        memcpy(p, first, len);
        p += len;
    }
    for (int i = start_idx; i < argc; i++) {
        if (p != res) *p++ = ' ';
        size_t len = strlen(argv[i]);
        memcpy(p, argv[i], len);
        p += len;
    }
    *p = '\0';
    return res;
}

int main(int argc, char *argv[]) {
    int opt;
    const char *cmd_first = NULL;
    int has_c_opt = 0;
    int has_e_opt = 0;
    while ((opt = getopt(argc, argv, "+c:e:")) != -1) {
        switch (opt) {
            case 'c':
                cmd_first = optarg;
                has_c_opt = 1;
                break;
            case 'e':
                cmd_first = optarg;
                has_e_opt = 1;
                break;
            default:
                fprintf(stderr, "Usage: %s [-c command] [-e command [args...]] [command [args...]]\n", argv[0]);
                exit(EXIT_FAILURE);
        }
        if (has_c_opt || has_e_opt) break;
    }

    if (has_c_opt) {
        app.execute_cmd = join_args(cmd_first, argc, argv, optind);
    } else if (has_e_opt && optind < argc) {
        int n = 1 + (argc - optind);
        app.execute_argv = calloc((size_t)(n + 1), sizeof(char *));
        if (app.execute_argv) {
            app.execute_argv[0] = (char *)cmd_first;
            for (int i = optind; i < argc; i++) {
                app.execute_argv[1 + (i - optind)] = argv[i];
            }
            app.execute_argv[n] = NULL;
        }
    } else if (has_e_opt) {
        app.execute_cmd = join_args(cmd_first, argc, argv, optind);
    } else if (optind < argc) {
        int n = argc - optind;
        app.execute_argv = calloc((size_t)(n + 1), sizeof(char *));
        if (app.execute_argv) {
            for (int i = optind; i < argc; i++) {
                app.execute_argv[i - optind] = argv[i];
            }
            app.execute_argv[n] = NULL;
        }
    }

    if (!getcwd(app.initial_cwd, sizeof(app.initial_cwd))) {
        app.initial_cwd[0] = '\0';
    }

    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigchld;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGCHLD, &sa, NULL);

    setlocale(LC_ALL, "");
    load_config();

    app.inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (app.inotify_fd >= 0) {
        char path[1024];
        const char *home = getenv("HOME");
        snprintf(path, sizeof(path), "%s/.config/l", home ? home : "/root");
        mkdir(path, 0755);
        app.inotify_wd = inotify_add_watch(app.inotify_fd, path, IN_CLOSE_WRITE | IN_MOVED_TO);
    }

    app.width = DEFAULT_WIDTH;
    app.height = DEFAULT_HEIGHT;

    app.display = wl_display_connect(NULL);
    if (!app.display) {
        fprintf(stderr, "Error: failed to connect to Wayland compositor\n");
        return 1;
    }

    app.xkb_ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    app.registry = wl_display_get_registry(app.display);
    wl_registry_add_listener(app.registry, &registry_listener, NULL);
    wl_display_roundtrip(app.display);

    if (!app.compositor || !app.shm || !app.xdg_wm_base) {
        fprintf(stderr, "Error: required Wayland interfaces not found\n");
        return 1;
    }

    create_buffer();

    app.surface = wl_compositor_create_surface(app.compositor);
    app.xdg_surface = xdg_wm_base_get_xdg_surface(app.xdg_wm_base, app.surface);
    xdg_surface_add_listener(app.xdg_surface, &xdg_surface_listener, NULL);

    app.xdg_toplevel = xdg_surface_get_toplevel(app.xdg_surface);
    xdg_toplevel_add_listener(app.xdg_toplevel, &xdg_toplevel_listener, NULL);
    xdg_toplevel_set_title(app.xdg_toplevel, "l");
    xdg_toplevel_set_app_id(app.xdg_toplevel, "l");

    wl_surface_commit(app.surface);
    wl_display_roundtrip(app.display);

    while (!app.configured) wl_display_dispatch(app.display);

    sync_size_and_buffer();
    if (create_tab(app.initial_cwd, app.execute_cmd, app.execute_argv) < 0) {
        fprintf(stderr, "Error: failed to create initial tab\n");
        return 1;
    }

    int wl_fd = wl_display_get_fd(app.display);
    fd_set fds;

    while (app.running && app.num_tabs > 0) {
        if (g_child_exited) {
            reap_children();
            if (app.num_tabs == 0) break;
        }

        while (wl_display_prepare_read(app.display) != 0) {
            if (wl_display_dispatch_pending(app.display) < 0) {
                app.running = 0;
                break;
            }
        }
        if (!app.running) break;

        if (app.held_keycode != 0) {
            Pane *ap = active_pane();
            long long now = get_time_ms();
            if (ap && now >= app.next_repeat_time_ms) {
                pty_write_fd(ap->pty_master, app.held_bytes, (size_t)app.held_bytes_len);
                app.next_repeat_time_ms = now + (1000 / (app.repeat_rate_hz > 0 ? app.repeat_rate_hz : 30));
            }
        }

        if (app.sel_pane && app.sel_pane->sel_dragging && !app.sel_pane->is_altscreen && app.sel_pane->scrollback_count > 0) {
            Pane *sp = app.sel_pane;
            long long now = get_time_ms();
            if (now - app.last_autoscroll_ms >= 40) {
                double content_height = (double)(sp->rows * app.font_height);
                int scrolled = 0;
                if (app.mouse_y < sp->py && sp->scrollback_offset < sp->scrollback_count) {
                    sp->scrollback_offset++;
                    scrolled = 1;
                } else if (app.mouse_y > sp->py + content_height && sp->scrollback_offset > 0) {
                    sp->scrollback_offset--;
                    scrolled = 1;
                }
                if (scrolled) {
                    int line, col;
                    mouse_to_abs_pos(sp, app.mouse_x, app.mouse_y, &line, &col);
                    sp->sel_end_line = line;
                    sp->sel_end_col = col;
                    sp->sel_moved = 1;
                    sp->sel_active = 1;
                    pane_mark_all_dirty(sp);
                    app.needs_render = 1;
                }
                app.last_autoscroll_ms = now;
            }
        }

        if (app.needs_render && !app.frame_callback && app.configured) {
            render();
        }

        if (wl_display_flush(app.display) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(app.display);
            break;
        }

        Node *all_leaves[MAX_PANES];
        int leaf_tab_idx[MAX_PANES];
        int nleaves = 0;
        for (int ti = 0; ti < app.num_tabs && nleaves < MAX_PANES; ti++) {
            int prev_n = nleaves;
            collect_tab_leaves(app.tabs[ti]->root, all_leaves, &nleaves, MAX_PANES);
            for (int k = prev_n; k < nleaves; k++) leaf_tab_idx[k] = ti;
        }

        FD_ZERO(&fds);
        FD_SET(wl_fd, &fds);
        int max_fd = wl_fd;

        for (int i = 0; i < nleaves; i++) {
            int pfd = all_leaves[i]->pane->pty_master;
            if (pfd >= 0 && pfd < FD_SETSIZE) {
                FD_SET(pfd, &fds);
                if (pfd > max_fd) max_fd = pfd;
            }
        }
        if (app.inotify_fd >= 0 && app.inotify_fd < FD_SETSIZE) {
            FD_SET(app.inotify_fd, &fds);
            if (app.inotify_fd > max_fd) max_fd = app.inotify_fd;
        }

        struct timeval tv = { .tv_sec = 0, .tv_usec = 10000 };
        struct timeval *tv_ptr = (app.held_keycode != 0 || (app.sel_pane && app.sel_pane->sel_dragging)) ? &tv : NULL;
        int ret = select(max_fd + 1, &fds, NULL, NULL, tv_ptr);
        if (ret < 0) {
            wl_display_cancel_read(app.display);
            if (errno == EINTR) continue;
            break;
        }

        if (FD_ISSET(wl_fd, &fds)) {
            if (wl_display_read_events(app.display) < 0) break;
            if (wl_display_dispatch_pending(app.display) < 0) break;
        } else {
            wl_display_cancel_read(app.display);
        }

        if (app.inotify_fd >= 0 && FD_ISSET(app.inotify_fd, &fds)) {
            char event_buf[4096] __attribute__ ((aligned(__alignof__(struct inotify_event))));
            ssize_t len = read(app.inotify_fd, event_buf, sizeof(event_buf));
            if (len > 0) {
                for (char *ptr = event_buf; ptr < event_buf + len; ) {
                    struct inotify_event *event = (struct inotify_event *)ptr;
                    if (event->len > 0 && strcmp(event->name, "config.json") == 0) {
                        load_config();
                        update_font();
                        layout_all_tabs();
                        if (!app.frame_callback) render();
                    }
                    ptr += sizeof(struct inotify_event) + event->len;
                }
            }
        }

        for (int i = nleaves - 1; i >= 0; i--) {
            Node *leaf_ptr = all_leaves[i];
            int cur_ti = leaf_tab_idx[i];
            if (cur_ti < 0 || cur_ti >= app.num_tabs || !leaf_ptr->pane) continue;
            Pane *p = leaf_ptr->pane;
            if (p->pty_master < 0 || p->pty_master >= FD_SETSIZE) continue;
            if (!FD_ISSET(p->pty_master, &fds)) continue;

            char buf[16385];
            size_t total_read = 0;
            int dead = 0;
            while (total_read < 65536) {
                int carry = p->utf8_carry_len;
                if (carry > 0 && carry <= 4) {
                    memcpy(buf, p->utf8_carry, (size_t)carry);
                } else {
                    carry = 0;
                }
                ssize_t n = read(p->pty_master, buf + carry, sizeof(buf) - 1 - (size_t)carry);
                if (n > 0) {
                    size_t total = (size_t)carry + (size_t)n;
                    p->utf8_carry_len = 0;
                    int new_carry = 0;
                    if (total > 0 && (unsigned char)buf[total - 1] >= 0x80) {
                        size_t check = total < 3 ? total : 3;
                        for (size_t back = 1; back <= check; back++) {
                            unsigned char b = (unsigned char)buf[total - back];
                            if ((b & 0xC0) == 0x80) continue;
                            int expected = 0;
                            if ((b & 0xE0) == 0xC0) expected = 2;
                            else if ((b & 0xF0) == 0xE0) expected = 3;
                            else if ((b & 0xF8) == 0xF0) expected = 4;
                            if (expected > 0 && (int)back < expected) {
                                new_carry = (int)back;
                            }
                            break;
                        }
                    }
                    if (new_carry > 0 && new_carry <= 4) {
                        memcpy(p->utf8_carry, buf + total - (size_t)new_carry, (size_t)new_carry);
                        p->utf8_carry_len = (uint8_t)new_carry;
                        total -= (size_t)new_carry;
                    }
                    if (total > 0) {
                        buf[total] = '\0';
                        vterm_input_write(p->vterm, buf, total);
                    }
                    total_read += (size_t)n;
                } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                    break;
                } else if (n < 0 && errno == EINTR) {
                    continue;
                } else {
                    dead = 1;
                    break;
                }
            }
            if (dead) {
                close_node(app.tabs[cur_ti], cur_ti, leaf_ptr);
                if (app.num_tabs == 0) {
                    app.running = 0;
                    break;
                }
            }
        }

        if (app.needs_render && !app.frame_callback && app.configured && app.num_tabs > 0) {
            render();
        }
    }

    while (app.num_tabs > 0) {
        close_tab(app.num_tabs - 1);
    }
    free_binds();
    free(app.sb_encode_buf);
    free(app.render_row_cells);
    free(app.render_glyphs);
    free(app.render_row_colors);
    free(app.render_row_flags);
    free(app.clipboard_text);
    free(app.execute_cmd);
    free(app.execute_argv);
    free(app.font_family);
    free(app.font_name);
    free(app.shell);
    if (app.frame_callback) wl_callback_destroy(app.frame_callback);
    cleanup_buffer();
    cleanup_shm();
    if (app.scaled_font) cairo_scaled_font_destroy(app.scaled_font);
    if (app.pango_layout) g_object_unref(app.pango_layout);
    if (app.font_desc) pango_font_description_free(app.font_desc);
    if (app.xkb_state) xkb_state_unref(app.xkb_state);
    if (app.xkb_keymap) xkb_keymap_unref(app.xkb_keymap);
    if (app.xkb_ctx) xkb_context_unref(app.xkb_ctx);
    if (app.cursor_surface) wl_surface_destroy(app.cursor_surface);
    if (app.cursor_theme) wl_cursor_theme_destroy(app.cursor_theme);
    if (app.data_source) wl_data_source_destroy(app.data_source);
    if (app.data_device) wl_data_device_destroy(app.data_device);
    if (app.data_device_manager) wl_data_device_manager_destroy(app.data_device_manager);
    if (app.keyboard) wl_keyboard_destroy(app.keyboard);
    if (app.pointer) wl_pointer_destroy(app.pointer);
    if (app.seat) wl_seat_destroy(app.seat);
    if (app.xdg_toplevel) xdg_toplevel_destroy(app.xdg_toplevel);
    if (app.xdg_surface) xdg_surface_destroy(app.xdg_surface);
    if (app.surface) wl_surface_destroy(app.surface);
    if (app.xdg_wm_base) xdg_wm_base_destroy(app.xdg_wm_base);
    if (app.shm) wl_shm_destroy(app.shm);
    if (app.compositor) wl_compositor_destroy(app.compositor);
    if (app.registry) wl_registry_destroy(app.registry);
    if (app.inotify_fd >= 0) close(app.inotify_fd);
    if (app.display) wl_display_disconnect(app.display);
    return 0;
}