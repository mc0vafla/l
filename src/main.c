#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <sys/inotify.h>
#include <pty.h>
#include <locale.h>
#include <errno.h>
#include <termios.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <signal.h>
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon.h>
#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#include <vterm.h>
#include <ctype.h>

#include "xdg-shell-client-protocol.h"
#include "../lib/jsmn.h"

#define DEFAULT_FONT_NAME    "DepartureMono"
#define DEFAULT_FONT_SIZE    12
#define DEFAULT_WIDTH        800
#define DEFAULT_HEIGHT       600

#define MAX_CUSTOM_BINDS     64
#define MAX_ACTIONS_PER_BIND 16

#define MIN_VTERM_COLS       80
#define MIN_VTERM_ROWS       24

#define SCROLLBAR_WIDTH      6
#define MAX_SCROLLBACK       50000

typedef struct {
    xkb_keysym_t sym;
    int need_ctrl;
    int need_shift;
    int need_alt;
    char actions[MAX_ACTIONS_PER_BIND][256];
    int actions_count;
} KeyBind;

typedef struct {
    int cols;
    VTermScreenCell *cells;
} SbLine;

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
    struct wl_surface *cursor_surface;
    int current_cursor_is_text;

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
    double font_baseline;

    VTermScreenCell *render_row_cells;
    int render_row_cells_cap;
    cairo_glyph_t *render_glyphs;
    int render_glyphs_cap;

    struct xkb_context *xkb_ctx;
    struct xkb_keymap *xkb_keymap;
    struct xkb_state *xkb_state;

    int pty_master;
    pid_t pid;
    VTerm *vterm;
    VTermScreen *vtscreen;

    int width, height;
    int cols, rows;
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
    double palette[16][3];
    KeyBind binds[MAX_CUSTOM_BINDS];
    int binds_count;

    int configured;
    int needs_render;

    double mouse_x, mouse_y;

    SbLine *sb_lines;
    int scrollback_cap;
    int scrollback_count;
    int scrollback_offset;

    int mouse_reporting;
    int left_button_pressed;
    int middle_button_pressed;
    double middle_drag_start_y;
    int middle_drag_start_offset;
    int is_altscreen;
    int dragging_scrollbar;
    int scrollbar_hovered;

    int alt_pressed;
    int ctrl_pressed;
    int shift_pressed;
    uint32_t last_input_serial;

    int sel_active;
    int sel_dragging;
    int sel_moved;
    int sel_start_line;
    int sel_start_col;
    int sel_end_line;
    int sel_end_col;
    long long last_autoscroll_ms;

    char *clipboard_text;

    uint32_t held_keycode;
    char held_bytes[32];
    int held_bytes_len;
    int repeat_delay_ms;
    int repeat_rate_hz;
    long long next_repeat_time_ms;
    int is_repeating;

    uint32_t active_bind_keycode;
    int cursor_shape;

    int inotify_fd;
    int inotify_wd;
} Term;

static Term app = { .shm_fd = -1, .inotify_fd = -1, .inotify_wd = -1 };

static void render(void);
static void create_buffer(void);
static void cleanup_buffer(void);
static void cleanup_shm(void);
static void update_font(void);
static void resize_pty(void);
static void update_cursor_shape(uint32_t serial);
static const struct wl_callback_listener frame_listener;
static void clear_full_history(void);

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

static inline int get_padding_right(void) {
    return app.padding_x + SCROLLBAR_WIDTH + 8;
}

static inline long long get_time_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static void pty_write(const char *data, size_t len) {
    if (app.pty_master <= 0 || !data || len == 0) return;
    size_t written = 0;
    int retries = 0;
    while (written < len) {
        ssize_t n = write(app.pty_master, data + written, len - written);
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

static void get_scrollback_line(int line_idx, VTermScreenCell *cells_out, int out_cols) {
    for (int c = 0; c < out_cols; c++) {
        memset(&cells_out[c], 0, sizeof(VTermScreenCell));
        cells_out[c].chars[0] = ' ';
        cells_out[c].width = 1;
        cells_out[c].fg.type = VTERM_COLOR_INDEXED;
        cells_out[c].fg.indexed.idx = 7;
        cells_out[c].bg.type = VTERM_COLOR_INDEXED;
        cells_out[c].bg.indexed.idx = 0;
    }
    if (line_idx < 0 || line_idx >= app.scrollback_count || !app.sb_lines) return;
    SbLine *line = &app.sb_lines[line_idx];
    if (!line->cells) return;
    int copy_cols = line->cols < out_cols ? line->cols : out_cols;
    memcpy(cells_out, line->cells, (size_t)copy_cols * sizeof(VTermScreenCell));
}

static void get_abs_line_cells(int abs_line, VTermScreenCell *cells_out, int out_cols) {
    if (abs_line < 0) {
        get_scrollback_line(-1, cells_out, out_cols);
        return;
    }
    if (abs_line < app.scrollback_count) {
        get_scrollback_line(abs_line, cells_out, out_cols);
        return;
    }
    int vt_row = abs_line - app.scrollback_count;
    if (vt_row >= 0 && vt_row < app.rows) {
        for (int c = 0; c < out_cols; c++) {
            if (c < app.cols) {
                vterm_screen_get_cell(app.vtscreen, (VTermPos){vt_row, c}, &cells_out[c]);
            } else {
                memset(&cells_out[c], 0, sizeof(VTermScreenCell));
                cells_out[c].chars[0] = ' ';
                cells_out[c].width = 1;
            }
        }
    } else {
        get_scrollback_line(-1, cells_out, out_cols);
    }
}

static int pango_x_to_col(int target_row, double mouse_x_rel) {
    if (target_row < 0) target_row = 0;
    if (target_row >= app.rows) target_row = app.rows - 1;
    if (mouse_x_rel < 0) return 0;

    int abs_line = app.scrollback_count + (target_row - app.scrollback_offset);
    VTermScreenCell *row_cells = malloc(sizeof(VTermScreenCell) * app.cols);
    if (!row_cells) return 0;
    get_abs_line_cells(abs_line, row_cells, app.cols);

    double current_x = 0;
    for (int c = 0; c < app.cols; c++) {
        int cell_w = get_cell_width(&row_cells[c]);
        double next_x = current_x + (app.font_width * cell_w);
        if (mouse_x_rel >= current_x && mouse_x_rel < next_x) {
            free(row_cells);
            return c;
        }
        current_x = next_x;
        if (cell_w == 2) c++;
        if (current_x > app.width) break;
    }
    free(row_cells);
    return app.cols - 1;
}

static void mouse_to_abs_pos(double mx, double my, int *out_line, int *out_col) {
    int row = (int)((my - app.padding_y) / app.font_height);
    if (row < 0) row = 0;
    if (row >= app.rows) row = app.rows - 1;
    int col = pango_x_to_col(row, mx - app.padding_x);
    if (col < 0) col = 0;
    if (col >= app.cols) col = app.cols - 1;
    int abs_line = app.scrollback_count + (row - app.scrollback_offset);
    if (abs_line < 0) abs_line = 0;
    int max_line = app.scrollback_count + app.rows - 1;
    if (abs_line > max_line) abs_line = max_line;
    *out_line = abs_line;
    *out_col = col;
}

static void get_normalized_selection(int *s_line, int *s_col, int *e_line, int *e_col) {
    if (app.sel_start_line < app.sel_end_line ||
        (app.sel_start_line == app.sel_end_line && app.sel_start_col <= app.sel_end_col)) {
        *s_line = app.sel_start_line;
        *s_col  = app.sel_start_col;
        *e_line = app.sel_end_line;
        *e_col  = app.sel_end_col;
    } else {
        *s_line = app.sel_end_line;
        *s_col  = app.sel_end_col;
        *e_line = app.sel_start_line;
        *e_col  = app.sel_start_col;
    }
}

static int is_cell_selected(int abs_line, int col, int s_line, int s_col, int e_line, int e_col) {
    if (!app.sel_active) return 0;
    if (abs_line < s_line || abs_line > e_line) return 0;
    if (s_line == e_line) return (col >= s_col && col <= e_col);
    if (abs_line == s_line) return (col >= s_col);
    if (abs_line == e_line) return (col <= e_col);
    return 1;
}

static void data_source_target(void *data, struct wl_data_source *source, const char *mime_type) {}

static void data_source_send(void *data, struct wl_data_source *source, const char *mime_type, int32_t fd) {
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

static void copy_selection_to_clipboard(uint32_t serial) {
    if (!app.sel_active) return;
    int s_line, s_col, e_line, e_col;
    get_normalized_selection(&s_line, &s_col, &e_line, &e_col);
    if (e_line < s_line) return;

    int num_lines = e_line - s_line + 1;
    size_t cap = (size_t)num_lines * (size_t)(app.cols + 4) * 4 + 64;
    char *out = malloc(cap);
    if (!out) return;
    size_t out_len = 0;

    VTermScreenCell *row_cells = malloc(sizeof(VTermScreenCell) * app.cols);
    if (!row_cells) {
        free(out);
        return;
    }

    for (int line = s_line; line <= e_line; line++) {
        get_abs_line_cells(line, row_cells, app.cols);

        int c_start = (line == s_line) ? s_col : 0;
        int c_end   = (line == e_line) ? e_col : (app.cols - 1);
        if (c_start < 0) c_start = 0;
        if (c_end >= app.cols) c_end = app.cols - 1;

        size_t line_start = out_len;
        for (int c = c_start; c <= c_end; c++) {
            if (row_cells[c].chars[0] == (uint32_t)-1) continue;
            char utf8[16] = {0};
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
    free(row_cells);

    if (out_len > 0) {
        copy_to_clipboard(out, serial);
    }
    free(out);
}

static inline int jsmntyeq(const char *json, const jsmntok_t *tok, const char *s) {
    return (tok->type == JSMN_STRING && (int)strlen(s) == tok->end - tok->start &&
            strncmp(json + tok->start, s, tok->end - tok->start) == 0);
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

static void clear_full_history(void) {
    if (app.sb_lines) {
        for (int i = 0; i < app.scrollback_count; i++) {
            free(app.sb_lines[i].cells);
        }
    }
    app.scrollback_count = 0;
    app.scrollback_offset = 0;
    app.sel_active = 0;
    app.sel_dragging = 0;
    if (app.vtscreen) vterm_screen_reset(app.vtscreen, 1);
    app.needs_render = 1;
}

static void load_config(void) {
    char path[1024];
    const char *home = getenv("HOME");
    snprintf(path, sizeof(path), "%s/.config/l/config.json", home ? home : "/root");

    free(app.font_family);
    free(app.font_name);
    free(app.shell);

    app.font_family = strdup(DEFAULT_FONT_NAME);
    app.font_size = DEFAULT_FONT_SIZE;
    app.bg_color = 0x282828;
    app.fg_color = 0xd3c6aa;
    app.padding_x = 6;
    app.padding_y = 6;
    app.shell = strdup("fish");
    app.binds_count = 0;
    app.cursor_shape = 0;
    memcpy(app.palette, default_palette, sizeof(default_palette));

    FILE *f = fopen(path, "r");
    if (!f) {
        system("mkdir -p ~/.config/l");
        FILE *df = fopen(path, "w");
        if (df) {
            fprintf(df, "{\n  \"font_family\": \"DepartureMono\",\n  \"font_size\": 12,\n  \"bg_color\": \"#282828\",\n  \"fg_color\": \"#d3c6aa\",\n  \"padding_x\": 6,\n  \"padding_y\": 6,\n  \"shell\": \"fish\",\n  \"binds\": [\n    { \"key\": \"equal\", \"mods\": \"ctrl\", \"action\": \"font_increase\" },\n    { \"key\": \"minus\", \"mods\": \"ctrl\", \"action\": \"font_decrease\" }\n  ]\n}\n");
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
    char *buf = malloc(len + 1);
    if (!buf) {
        fclose(f);
        char full_font[128];
        snprintf(full_font, sizeof(full_font), "%s %d", app.font_family, app.font_size);
        app.font_name = strdup(full_font);
        return;
    }
    fread(buf, 1, len, f);
    buf[len] = '\0';
    fclose(f);

    strip_json_comments(buf);
    jsmn_parser p;
    jsmntok_t t[1024];
    jsmn_init(&p);
    int r = jsmn_parse(&p, buf, len, t, sizeof(t) / sizeof(t[0]));

    if (r > 0 && t[0].type == JSMN_OBJECT) {
        for (int i = 1; i < r; i++) {
            if (jsmntyeq(buf, &t[i], "font_family") && i + 1 < r) {
                free(app.font_family);
                app.font_family = strndup(buf + t[i+1].start, t[i+1].end - t[i+1].start);
                i++;
            } else if (jsmntyeq(buf, &t[i], "font_size") && i + 1 < r) {
                app.font_size = atoi(buf + t[i+1].start);
                i++;
            } else if (jsmntyeq(buf, &t[i], "bg_color") && i + 1 < r) {
                char *col = strndup(buf + t[i+1].start, t[i+1].end - t[i+1].start);
                app.bg_color = parse_hex_color(col);
                free(col);
                i++;
            } else if (jsmntyeq(buf, &t[i], "fg_color") && i + 1 < r) {
                char *col = strndup(buf + t[i+1].start, t[i+1].end - t[i+1].start);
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
                app.shell = strndup(buf + t[i+1].start, t[i+1].end - t[i+1].start);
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
                        for (int o = 0; o < obj_size; o++) {
                            if (idx >= r) break;
                            if (jsmntyeq(buf, &t[idx], "key") && idx + 1 < r) {
                                k_str = strndup(buf + t[idx+1].start, t[idx+1].end - t[idx+1].start);
                                idx += 2;
                            } else if (jsmntyeq(buf, &t[idx], "mods") && idx + 1 < r) {
                                m_str = strndup(buf + t[idx+1].start, t[idx+1].end - t[idx+1].start);
                                idx += 2;
                            } else if (jsmntyeq(buf, &t[idx], "action") && idx + 1 < r) {
                                if (t[idx+1].type == JSMN_STRING && kb.actions_count < MAX_ACTIONS_PER_BIND) {
                                    char *act = strndup(buf + t[idx+1].start, t[idx+1].end - t[idx+1].start);
                                    snprintf(kb.actions[kb.actions_count++], sizeof(kb.actions[0]), "%s", act);
                                    free(act);
                                }
                                idx += 2;
                            } else if (jsmntyeq(buf, &t[idx], "actions") && idx + 1 < r && t[idx+1].type == JSMN_ARRAY) {
                                int acts_count = t[idx+1].size;
                                idx += 2;
                                for (int a = 0; a < acts_count; a++) {
                                    if (idx < r && t[idx].type == JSMN_STRING && kb.actions_count < MAX_ACTIONS_PER_BIND) {
                                        char *act = strndup(buf + t[idx].start, t[idx].end - t[idx].start);
                                        snprintf(kb.actions[kb.actions_count++], sizeof(kb.actions[0]), "%s", act);
                                        free(act);
                                    }
                                    idx++;
                                }
                            } else {
                                idx += 2;
                            }
                        }
                        if (k_str && kb.actions_count > 0) {
                            kb.sym = xkb_keysym_from_name(k_str, XKB_KEYSYM_NO_FLAGS);
                            if (m_str) {
                                if (strstr(m_str, "ctrl")) kb.need_ctrl = 1;
                                if (strstr(m_str, "shift")) kb.need_shift = 1;
                                if (strstr(m_str, "alt")) kb.need_alt = 1;
                            }
                            app.binds[app.binds_count++] = kb;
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
    char full_font[128];
    snprintf(full_font, sizeof(full_font), "%s %d", app.font_family, app.font_size);
    app.font_name = strdup(full_font);
    free(buf);
}

static int create_shm_file(off_t size) {
    char template[] = "/tmp/l-term-shm-XXXXXX";
    int fd = mkstemp(template);
    if (fd < 0) return -1;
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

static void create_buffer(void) {
    if (app.width <= 0 || app.height <= 0) return;
    cleanup_buffer();

    int stride = app.width * 4;
    size_t needed_size = (size_t)stride * (size_t)app.height;

    if (!app.shm_pool || needed_size > app.shm_size || app.shm_size > needed_size * 4) {
        cleanup_shm();
        size_t alloc_size = needed_size + (needed_size / 4);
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
}

static inline void indexed_color_to_rgb(int idx, double *r, double *g, double *b) {
    if (idx >= 0 && idx < 16) {
        *r = app.palette[idx][0];
        *g = app.palette[idx][1];
        *b = app.palette[idx][2];
    } else if (idx >= 16 && idx < 232) {
        int c = idx - 16;
        int ri = c / 36;
        int gi = (c % 36) / 6;
        int bi = c % 6;
        *r = (ri ? ri * 40 + 55 : 0) / 255.0;
        *g = (gi ? gi * 40 + 55 : 0) / 255.0;
        *b = (bi ? bi * 40 + 55 : 0) / 255.0;
    } else if (idx >= 232 && idx <= 255) {
        double v = ((idx - 232) * 10 + 8) / 255.0;
        *r = v; *g = v; *b = v;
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
        fg_r = cell->fg.rgb.red / 255.0;
        fg_g = cell->fg.rgb.green / 255.0;
        fg_b = cell->fg.rgb.blue / 255.0;
    } else if (cell->fg.type == VTERM_COLOR_INDEXED) {
        indexed_color_to_rgb(cell->fg.indexed.idx, &fg_r, &fg_g, &fg_b);
    }

    if (cell->bg.type == VTERM_COLOR_RGB) {
        cell_bg_r = cell->bg.rgb.red / 255.0;
        cell_bg_g = cell->bg.rgb.green / 255.0;
        cell_bg_b = cell->bg.rgb.blue / 255.0;
        custom_bg = 1;
    } else if (cell->bg.type == VTERM_COLOR_INDEXED) {
        indexed_color_to_rgb(cell->bg.indexed.idx, &cell_bg_r, &cell_bg_g, &cell_bg_b);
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
    int is_text = 0;
    if (!app.is_altscreen || app.alt_pressed) {
        int pr = get_padding_right();
        double text_right_bound = (double)app.width - pr;
        if (app.mouse_x >= app.padding_x && app.mouse_x < text_right_bound &&
            app.mouse_y >= app.padding_y && app.mouse_y < app.height - app.padding_y) {
            is_text = 1;
            cursor = app.cursor_text ? app.cursor_text : app.cursor_default;
        }
    }
    app.current_cursor_is_text = is_text;
    if (cursor && cursor->image_count > 0) {
        struct wl_cursor_image *image = cursor->images[0];
        if (!app.cursor_surface) app.cursor_surface = wl_compositor_create_surface(app.compositor);
        wl_surface_attach(app.cursor_surface, wl_cursor_image_get_buffer(image), 0, 0);
        wl_surface_damage(app.cursor_surface, 0, 0, image->width, image->height);
        wl_surface_commit(app.cursor_surface);
        wl_pointer_set_cursor(app.pointer, serial, app.cursor_surface, image->hotspot_x, image->hotspot_y);
    }
}

static void sync_size_and_buffer(void) {
    if (!app.buffer || app.buf_width != app.width || app.buf_height != app.height) {
        create_buffer();
        int pr = get_padding_right();
        int calc_cols = (app.width - app.padding_x - pr) / (app.font_width > 0 ? app.font_width : 8);
        int calc_rows = (app.height - (app.padding_y * 2)) / (app.font_height > 0 ? app.font_height : 16);
        int new_cols = calc_cols < MIN_VTERM_COLS ? MIN_VTERM_COLS : calc_cols;
        int new_rows = calc_rows < MIN_VTERM_ROWS ? MIN_VTERM_ROWS : calc_rows;
        if (new_cols != app.cols || new_rows != app.rows) {
            app.cols = new_cols;
            app.rows = new_rows;
            if (app.vterm) vterm_set_size(app.vterm, app.rows, app.cols);
            resize_pty();
        }
    }
}

static void render(void) {
    if (!app.configured || !app.surface || !app.vtscreen) return;

    sync_size_and_buffer();
    if (!app.cr || !app.buffer || !app.pango_layout) return;

    if (app.render_row_cells_cap < app.cols) {
        VTermScreenCell *tmp = realloc(app.render_row_cells, sizeof(VTermScreenCell) * (size_t)app.cols);
        if (!tmp) return;
        app.render_row_cells = tmp;
        app.render_row_cells_cap = app.cols;
    }
    if (app.render_glyphs_cap < app.cols) {
        cairo_glyph_t *tmp = realloc(app.render_glyphs, sizeof(cairo_glyph_t) * (size_t)app.cols);
        if (!tmp) return;
        app.render_glyphs = tmp;
        app.render_glyphs_cap = app.cols;
    }

    VTermScreenCell *row_cells = app.render_row_cells;
    cairo_glyph_t *glyphs = app.render_glyphs;

    double bg_r = ((app.bg_color >> 16) & 0xFF) / 255.0;
    double bg_g = ((app.bg_color >> 8) & 0xFF) / 255.0;
    double bg_b = (app.bg_color & 0xFF) / 255.0;

    cairo_save(app.cr);
    cairo_set_operator(app.cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgb(app.cr, bg_r, bg_g, bg_b);
    cairo_paint(app.cr);
    cairo_restore(app.cr);

    cairo_save(app.cr);
    cairo_translate(app.cr, (double)app.padding_x, (double)app.padding_y);
    if (app.scaled_font) {
        cairo_set_scaled_font(app.cr, app.scaled_font);
    }

    double default_fg_r = ((app.fg_color >> 16) & 0xFF) / 255.0;
    double default_fg_g = ((app.fg_color >> 8) & 0xFF) / 255.0;
    double default_fg_b = (app.fg_color & 0xFF) / 255.0;

    int s_line = 0, s_col = 0, e_line = 0, e_col = 0;
    if (app.sel_active) {
        get_normalized_selection(&s_line, &s_col, &e_line, &e_col);
    }

    double fw_unit = (double)app.font_width;
    double fh_unit = (double)app.font_height;

    for (int row = 0; row < app.rows; row++) {
        int target_row = row - app.scrollback_offset;
        int abs_line = app.scrollback_count + target_row;
        double y = (double)row * fh_unit;

        if (target_row < 0) {
            get_scrollback_line(app.scrollback_count + target_row, row_cells, app.cols);
        } else {
            for (int c = 0; c < app.cols; c++) {
                vterm_screen_get_cell(app.vtscreen, (VTermPos){target_row, c}, &row_cells[c]);
            }
        }

        int bg_run_start = -1;
        int bg_run_cols = 0;
        double bg_run_r = 0.0, bg_run_g = 0.0, bg_run_b = 0.0;
        int row_has_underline = 0;

        for (int col = 0; col < app.cols; col++) {
            const VTermScreenCell *cell = &row_cells[col];
            int cell_w = get_cell_width(cell);
            int selected = is_cell_selected(abs_line, col, s_line, s_col, e_line, e_col);
            if (cell->attrs.underline != 0) row_has_underline = 1;

            double cr, cg, cb, cbg_r, cbg_g, cbg_b;
            int has_bg = 0;
            get_cell_colors(cell, default_fg_r, default_fg_g, default_fg_b, bg_r, bg_g, bg_b,
                            &cr, &cg, &cb, &cbg_r, &cbg_g, &cbg_b, &has_bg);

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

        for (int col = 0; col < app.cols; col++) {
            const VTermScreenCell *cell = &row_cells[col];
            int cell_w = get_cell_width(cell);
            int has_char = (cell->chars[0] && cell->chars[0] != ' ' && cell->chars[0] != (uint32_t)-1);
            if (!has_char) {
                if (cell_w == 2) col++;
                continue;
            }

            int selected = is_cell_selected(abs_line, col, s_line, s_col, e_line, e_col);
            double cr, cg, cb, cbg_r, cbg_g, cbg_b;
            int has_bg = 0;
            get_cell_colors(cell, default_fg_r, default_fg_g, default_fg_b, bg_r, bg_g, bg_b,
                            &cr, &cg, &cb, &cbg_r, &cbg_g, &cbg_b, &has_bg);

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
            int is_cached_ascii = (ch0 >= 33 && ch0 <= 126 &&
                                   (cell->chars[1] == 0 || cell->chars[1] == (uint32_t)-1) &&
                                   app.ascii_glyph_valid[ch0]);

            if (is_cached_ascii) {
                if (glyph_count > 0 && (fg_r != cur_fg_r || fg_g != cur_fg_g || fg_b != cur_fg_b)) {
                    cairo_set_source_rgb(app.cr, cur_fg_r, cur_fg_g, cur_fg_b);
                    cairo_show_glyphs(app.cr, glyphs, glyph_count);
                    glyph_count = 0;
                }
                cur_fg_r = fg_r; cur_fg_g = fg_g; cur_fg_b = fg_b;
                glyphs[glyph_count].index = app.ascii_glyphs[ch0];
                glyphs[glyph_count].x = (double)col * fw_unit;
                glyphs[glyph_count].y = y + app.font_baseline;
                glyph_count++;
            } else {
                if (glyph_count > 0) {
                    cairo_set_source_rgb(app.cr, cur_fg_r, cur_fg_g, cur_fg_b);
                    cairo_show_glyphs(app.cr, glyphs, glyph_count);
                    glyph_count = 0;
                }
                char utf8[16] = {0};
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
            for (int col = 0; col < app.cols; col++) {
                const VTermScreenCell *cell = &row_cells[col];
                int cell_w = get_cell_width(cell);
                if (cell->attrs.underline != 0) {
                    int selected = is_cell_selected(abs_line, col, s_line, s_col, e_line, e_col);
                    double cr, cg, cb, cbg_r, cbg_g, cbg_b;
                    int has_bg = 0;
                    get_cell_colors(cell, default_fg_r, default_fg_g, default_fg_b, bg_r, bg_g, bg_b,
                                    &cr, &cg, &cb, &cbg_r, &cbg_g, &cbg_b, &has_bg);
                    double er = selected ? bg_r : cr;
                    double eg = selected ? bg_g : cg;
                    double eb = selected ? bg_b : cb;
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

    if (app.scrollback_offset == 0) {
        VTermPos cursor_pos;
        vterm_state_get_cursorpos(vterm_obtain_state(app.vterm), &cursor_pos);
        if (cursor_pos.row >= 0 && cursor_pos.row < app.rows && cursor_pos.col >= 0 && cursor_pos.col < app.cols) {
            VTermScreenCell cursor_cell;
            vterm_screen_get_cell(app.vtscreen, cursor_pos, &cursor_cell);

            double cursor_x = (double)cursor_pos.col * fw_unit;
            double cursor_y = (double)cursor_pos.row * fh_unit;

            cairo_set_source_rgb(app.cr, app.palette[1][0], app.palette[1][1], app.palette[1][2]);
            if (app.cursor_shape == 2) {
                cairo_rectangle(app.cr, cursor_x, cursor_y, 2.0, fh_unit);
                cairo_fill(app.cr);
            } else if (app.cursor_shape == 1) {
                cairo_rectangle(app.cr, cursor_x, cursor_y + fh_unit - 3.0, fw_unit, 3.0);
                cairo_fill(app.cr);
            } else {
                cairo_rectangle(app.cr, cursor_x, cursor_y, fw_unit, fh_unit);
                cairo_fill(app.cr);
                if (cursor_cell.chars[0] && cursor_cell.chars[0] != ' ' && cursor_cell.chars[0] != (uint32_t)-1) {
                    cairo_set_source_rgb(app.cr, bg_r, bg_g, bg_b);
                    uint32_t ch0 = cursor_cell.chars[0];
                    if (ch0 >= 33 && ch0 <= 126 &&
                        (cursor_cell.chars[1] == 0 || cursor_cell.chars[1] == (uint32_t)-1) &&
                        app.ascii_glyph_valid[ch0]) {
                        cairo_glyph_t cg_one = { app.ascii_glyphs[ch0], cursor_x, cursor_y + app.font_baseline };
                        cairo_show_glyphs(app.cr, &cg_one, 1);
                    } else {
                        char ch_buf[16] = {0};
                        int ch_len = get_cell_str(&cursor_cell, ch_buf);
                        cairo_move_to(app.cr, cursor_x, cursor_y);
                        pango_layout_set_text(app.pango_layout, ch_buf, ch_len);
                        pango_cairo_show_layout(app.cr, app.pango_layout);
                    }
                }
            }
        }
    }

    cairo_restore(app.cr);

    if (!app.is_altscreen && app.scrollback_count > 0) {
        double content_height = (double)(app.rows * app.font_height);
        double total_lines = (double)(app.rows + app.scrollback_count);
        double thumb_height = (double)app.rows / total_lines * content_height;
        if (thumb_height < 20.0) thumb_height = 20.0;
        double scroll_ratio = (app.scrollback_count > 0) ? ((double)app.scrollback_offset / (double)app.scrollback_count) : 0.0;
        double thumb_y = (content_height - thumb_height) * (1.0 - scroll_ratio);
        double sb_w = SCROLLBAR_WIDTH;
        double sb_x = (double)app.width - sb_w - 6;
        int is_hovered = app.dragging_scrollbar || (app.mouse_x >= sb_x - 4 && app.mouse_x <= (double)app.width &&
                          app.mouse_y >= app.padding_y && app.mouse_y <= app.padding_y + content_height);
        app.scrollbar_hovered = is_hovered;
        double active_sb_width = is_hovered ? (sb_w + 3) : sb_w;
        double render_sb_x = (double)app.width - active_sb_width - 4;

        cairo_set_source_rgba(app.cr, 0.5, 0.5, 0.5, is_hovered ? 0.35 : 0.15);
        cairo_rectangle(app.cr, render_sb_x, (double)app.padding_y, active_sb_width, content_height);
        cairo_fill(app.cr);
        cairo_set_source_rgba(app.cr, 0.9, 0.9, 0.9, is_hovered ? 0.9 : 0.5);
        cairo_rectangle(app.cr, render_sb_x, (double)app.padding_y + thumb_y, active_sb_width, thumb_height);
        cairo_fill(app.cr);
    }

    wl_surface_attach(app.surface, app.buffer, 0, 0);
    wl_surface_damage_buffer(app.surface, 0, 0, app.buf_width, app.buf_height);
    if (!app.frame_callback) {
        app.frame_callback = wl_surface_frame(app.surface);
        wl_callback_add_listener(app.frame_callback, &frame_listener, NULL);
    }
    wl_surface_commit(app.surface);
    app.needs_render = 0;
}

static void frame_handle_done(void *data, struct wl_callback *callback, uint32_t time) {
    wl_callback_destroy(callback);
    app.frame_callback = NULL;
    if (app.needs_render) {
        render();
    }
}

static const struct wl_callback_listener frame_listener = {
    .done = frame_handle_done,
};

static int term_damage(VTermRect rect, void *user) { app.needs_render = 1; return 1; }
static int term_movecursor(VTermPos pos, VTermPos oldpos, int visible, void *user) { app.needs_render = 1; return 1; }
static int term_settermprop(VTermProp prop, VTermValue *val, void *user) {
    if (prop == VTERM_PROP_CURSORSHAPE) {
        app.cursor_shape = (val->number >= 3) ? 2 : (val->number == 2 ? 1 : 0);
        app.needs_render = 1;
        return 1;
    }
    if (prop == VTERM_PROP_ALTSCREEN) {
        app.is_altscreen = val->boolean ? 1 : 0;
        app.scrollback_offset = 0;
        app.needs_render = 1;
        return 1;
    }
    if (prop == VTERM_PROP_MOUSE) {
        app.mouse_reporting = (val->number != 0) ? 1 : 0;
        return 1;
    }
    return 0;
}

static int term_sb_pushline(int cols, const VTermScreenCell *cells, void *user) {
    if (cols <= 0 || !cells) return 0;

    if (app.scrollback_count >= MAX_SCROLLBACK) {
        free(app.sb_lines[0].cells);
        memmove(&app.sb_lines[0], &app.sb_lines[1], (size_t)(app.scrollback_count - 1) * sizeof(SbLine));
        app.scrollback_count--;
        if (app.sel_active) {
            app.sel_start_line--;
            app.sel_end_line--;
            if (app.sel_start_line < 0) app.sel_start_line = 0;
            if (app.sel_end_line < 0) app.sel_end_line = 0;
        }
    }

    if (app.scrollback_count >= app.scrollback_cap) {
        int new_cap = app.scrollback_cap == 0 ? 1024 : app.scrollback_cap * 2;
        if (new_cap > MAX_SCROLLBACK) new_cap = MAX_SCROLLBACK;
        SbLine *new_lines = realloc(app.sb_lines, (size_t)new_cap * sizeof(SbLine));
        if (!new_lines) return 0;
        app.sb_lines = new_lines;
        app.scrollback_cap = new_cap;
    }

    VTermScreenCell *copy = malloc((size_t)cols * sizeof(VTermScreenCell));
    if (!copy) return 0;
    memcpy(copy, cells, (size_t)cols * sizeof(VTermScreenCell));
    app.sb_lines[app.scrollback_count].cols = cols;
    app.sb_lines[app.scrollback_count].cells = copy;
    app.scrollback_count++;

    if (app.scrollback_offset > 0) {
        app.scrollback_offset++;
        if (app.scrollback_offset > app.scrollback_count) {
            app.scrollback_offset = app.scrollback_count;
        }
    }
    return 1;
}

static int term_sb_popline(int cols, VTermScreenCell *cells, void *user) {
    if (app.scrollback_count <= 0 || !app.sb_lines) return 0;
    app.scrollback_count--;
    SbLine *line = &app.sb_lines[app.scrollback_count];
    for (int c = 0; c < cols; c++) {
        memset(&cells[c], 0, sizeof(VTermScreenCell));
        cells[c].chars[0] = ' ';
        cells[c].width = 1;
        cells[c].fg.type = VTERM_COLOR_INDEXED;
        cells[c].fg.indexed.idx = 7;
        cells[c].bg.type = VTERM_COLOR_INDEXED;
        cells[c].bg.indexed.idx = 0;
    }
    if (line->cells) {
        int copy_cols = line->cols < cols ? line->cols : cols;
        memcpy(cells, line->cells, (size_t)copy_cols * sizeof(VTermScreenCell));
        free(line->cells);
        line->cells = NULL;
    }
    if (app.scrollback_offset > app.scrollback_count) {
        app.scrollback_offset = app.scrollback_count;
    }
    return 1;
}

static void term_output(const char *s, size_t len, void *user) {
    pty_write(s, len);
}

static VTermScreenCallbacks vt_callbacks = {
    .damage      = term_damage,
    .movecursor  = term_movecursor,
    .settermprop = term_settermprop,
    .sb_pushline = term_sb_pushline,
    .sb_popline  = term_sb_popline,
};

static void resize_pty(void) {
    if (app.pty_master <= 0) return;
    struct winsize ws = {0};
    ws.ws_row = app.rows;
    ws.ws_col = app.cols;
    ws.ws_xpixel = app.width - app.padding_x - get_padding_right();
    ws.ws_ypixel = app.height - (app.padding_y * 2);
    ioctl(app.pty_master, TIOCSWINSZ, &ws);
}

static void send_mouse_report(int button, int release, int col, int row) {
    if (!app.mouse_reporting) return;
    char seq[32];
    int cb = release ? 3 : button;
    int sgr_btn = (button == 64) ? 64 : (button == 65) ? 65 : cb;
    snprintf(seq, sizeof(seq), "\033[<%d;%d;%d%c", sgr_btn, col + 1, row + 1, release ? 'm' : 'M');
    pty_write(seq, strlen(seq));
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
    int pr = get_padding_right();
    int calc_cols = (app.width - app.padding_x - pr) / (app.font_width > 0 ? app.font_width : 8);
    int calc_rows = (app.height - (app.padding_y * 2)) / (app.font_height > 0 ? app.font_height : 16);
    app.cols = calc_cols < MIN_VTERM_COLS ? MIN_VTERM_COLS : calc_cols;
    app.rows = calc_rows < MIN_VTERM_ROWS ? MIN_VTERM_ROWS : calc_rows;
    if (app.vterm) vterm_set_size(app.vterm, app.rows, app.cols);
    resize_pty();
    app.needs_render = 1;
    if (!app.frame_callback) render();
}

static void xdg_surface_handle_configure(void *data, struct xdg_surface *xdg_surface, uint32_t serial) {
    xdg_surface_ack_configure(xdg_surface, serial);
    app.configured = 1;
    app.needs_render = 1;
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_handle_configure,
};

static void xdg_toplevel_handle_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height, struct wl_array *states) {
    if (width > 0 && height > 0) {
        app.width = width;
        app.height = height;
    } else if (app.width == 0 || app.height == 0) {
        app.width = DEFAULT_WIDTH;
        app.height = DEFAULT_HEIGHT;
    }
}

static void xdg_toplevel_handle_close(void *data, struct xdg_toplevel *toplevel) { exit(0); }

static const struct xdg_toplevel_listener xdg_toplevel_listener = {
    .configure = xdg_toplevel_handle_configure,
    .close     = xdg_toplevel_handle_close,
};

static void xdg_wm_base_ping(void *data, struct xdg_wm_base *shell, uint32_t serial) { xdg_wm_base_pong(shell, serial); }

static const struct xdg_wm_base_listener xdg_wm_base_listener = {
    .ping = xdg_wm_base_ping,
};

static void pointer_handle_enter(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface, wl_fixed_t sx, wl_fixed_t sy) {
    app.last_input_serial = serial;
    app.mouse_x = wl_fixed_to_double(sx);
    app.mouse_y = wl_fixed_to_double(sy);
    update_cursor_shape(serial);
}

static void pointer_handle_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface) {
    if (app.scrollbar_hovered) {
        app.scrollbar_hovered = 0;
        app.needs_render = 1;
    }
    if (app.sel_dragging) {
        app.sel_dragging = 0;
        if (!(app.sel_moved || app.sel_start_line != app.sel_end_line || app.sel_start_col != app.sel_end_col)) {
            app.sel_active = 0;
        }
        app.needs_render = 1;
    }
    app.left_button_pressed = 0;
    app.middle_button_pressed = 0;
    app.dragging_scrollbar = 0;
}

static void pointer_handle_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t sx, wl_fixed_t sy) {
    app.mouse_x = wl_fixed_to_double(sx);
    app.mouse_y = wl_fixed_to_double(sy);

    int pr = get_padding_right();
    int is_text = ((!app.is_altscreen || app.alt_pressed) &&
                   app.mouse_x >= app.padding_x && app.mouse_x < (double)app.width - pr &&
                   app.mouse_y >= app.padding_y && app.mouse_y < app.height - app.padding_y);
    if (is_text != app.current_cursor_is_text) update_cursor_shape(time);

    double content_height = (double)(app.rows * app.font_height);
    double sb_x = (double)app.width - SCROLLBAR_WIDTH - 6;
    int is_hovered = !app.is_altscreen && app.scrollback_count > 0 &&
                     (app.dragging_scrollbar || (app.mouse_x >= sb_x - 4 && app.mouse_x <= (double)app.width &&
                      app.mouse_y >= app.padding_y && app.mouse_y <= app.padding_y + content_height));
    if (is_hovered != app.scrollbar_hovered) {
        app.scrollbar_hovered = is_hovered;
        app.needs_render = 1;
    }

    if (app.dragging_scrollbar && !app.is_altscreen && app.scrollback_count > 0) {
        double rel_y = app.mouse_y - app.padding_y;
        if (rel_y < 0) rel_y = 0;
        if (rel_y > content_height) rel_y = content_height;
        int new_offset = (int)((1.0 - (rel_y / content_height)) * (double)app.scrollback_count);
        if (new_offset < 0) new_offset = 0;
        if (new_offset > app.scrollback_count) new_offset = app.scrollback_count;
        if (new_offset != app.scrollback_offset) {
            app.scrollback_offset = new_offset;
            app.needs_render = 1;
        }
        return;
    }

    if (app.sel_dragging) {
        if (!app.is_altscreen && app.scrollback_count > 0) {
            if (app.mouse_y < app.padding_y && app.scrollback_offset < app.scrollback_count) {
                app.scrollback_offset++;
            } else if (app.mouse_y > app.padding_y + content_height && app.scrollback_offset > 0) {
                app.scrollback_offset--;
            }
        }
        int line, col;
        mouse_to_abs_pos(app.mouse_x, app.mouse_y, &line, &col);
        if (line != app.sel_end_line || col != app.sel_end_col) {
            app.sel_end_line = line;
            app.sel_end_col = col;
            app.sel_moved = 1;
        }
        app.needs_render = 1;
        return;
    }

    if (app.middle_button_pressed && !app.is_altscreen && app.scrollback_count > 0) {
        int new_offset = app.middle_drag_start_offset + (int)((app.mouse_y - app.middle_drag_start_y) / (double)app.font_height);
        if (new_offset < 0) new_offset = 0;
        if (new_offset > app.scrollback_count) new_offset = app.scrollback_count;
        if (new_offset != app.scrollback_offset) {
            app.scrollback_offset = new_offset;
            app.needs_render = 1;
        }
        return;
    }

    if (app.mouse_reporting && app.left_button_pressed) {
        int row = (int)((app.mouse_y - app.padding_y) / app.font_height);
        if (row < 0) row = 0;
        if (row >= app.rows) row = app.rows - 1;
        int col = pango_x_to_col(row, app.mouse_x - app.padding_x);
        if (col < 0) col = 0;
        if (col >= app.cols) col = app.cols - 1;
        send_mouse_report(32, 0, col, row);
    }
}

static void pointer_handle_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time, uint32_t button, uint32_t state) {
    app.last_input_serial = serial;
    if (button == 0x110) {
        int row = (int)((app.mouse_y - app.padding_y) / app.font_height);
        if (row < 0) row = 0;
        if (row >= app.rows) row = app.rows - 1;
        int col = pango_x_to_col(row, app.mouse_x - app.padding_x);
        if (col < 0) col = 0;
        if (col >= app.cols) col = app.cols - 1;

        if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
            app.left_button_pressed = 1;
            if (!app.is_altscreen && app.scrollback_count > 0 && app.mouse_x >= (double)app.width - SCROLLBAR_WIDTH - 12) {
                app.dragging_scrollbar = 1;
                double content_height = (double)(app.rows * app.font_height);
                double rel_y = app.mouse_y - app.padding_y;
                if (rel_y < 0) rel_y = 0;
                if (rel_y > content_height) rel_y = content_height;
                int new_offset = (int)((1.0 - (rel_y / content_height)) * (double)app.scrollback_count);
                if (new_offset < 0) new_offset = 0;
                if (new_offset > app.scrollback_count) new_offset = app.scrollback_count;
                if (new_offset != app.scrollback_offset) {
                    app.scrollback_offset = new_offset;
                }
                app.needs_render = 1;
                return;
            }
            if (app.alt_pressed) {
                int abs_line;
                mouse_to_abs_pos(app.mouse_x, app.mouse_y, &abs_line, &col);
                app.sel_active = 1;
                app.sel_dragging = 1;
                app.sel_moved = 0;
                app.sel_start_line = abs_line;
                app.sel_start_col = col;
                app.sel_end_line = abs_line;
                app.sel_end_col = col;
                app.last_autoscroll_ms = get_time_ms();
                app.needs_render = 1;
                return;
            }
            if (app.sel_active && !app.mouse_reporting) {
                app.sel_active = 0;
                app.needs_render = 1;
            }
            if (app.mouse_reporting) {
                send_mouse_report(0, 0, col, row);
            }
        } else if (state == WL_POINTER_BUTTON_STATE_RELEASED) {
            app.left_button_pressed = 0;
            app.dragging_scrollbar = 0;
            if (app.sel_dragging) {
                app.sel_dragging = 0;
                if (!(app.sel_moved || app.sel_start_line != app.sel_end_line || app.sel_start_col != app.sel_end_col)) {
                    app.sel_active = 0;
                }
                app.needs_render = 1;
                return;
            }
            if (app.mouse_reporting) send_mouse_report(0, 1, col, row);
        }
        app.needs_render = 1;
    } else if (button == 0x111) {
        if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
            app.middle_button_pressed = 1;
            app.middle_drag_start_y = app.mouse_y;
            app.middle_drag_start_offset = app.scrollback_offset;
        } else if (state == WL_POINTER_BUTTON_STATE_RELEASED) {
            app.middle_button_pressed = 0;
        }
        app.needs_render = 1;
    }
}

static void pointer_handle_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis, wl_fixed_t value) {
    double delta = wl_fixed_to_double(value);
    if (delta == 0) return;
    if (app.is_altscreen && app.mouse_reporting && !app.sel_dragging) {
        int row = (int)((app.mouse_y - app.padding_y) / app.font_height);
        int col = pango_x_to_col(row, app.mouse_x - app.padding_x);
        send_mouse_report((delta > 0) ? 65 : 64, 0, col, row);
        return;
    }
    if (!app.is_altscreen) {
        int new_offset = app.scrollback_offset + (delta > 0 ? -3 : 3);
        if (new_offset < 0) new_offset = 0;
        if (new_offset > app.scrollback_count) new_offset = app.scrollback_count;
        if (new_offset != app.scrollback_offset) {
            app.scrollback_offset = new_offset;
        }
        if (app.sel_dragging) {
            int line, col;
            mouse_to_abs_pos(app.mouse_x, app.mouse_y, &line, &col);
            app.sel_end_line = line;
            app.sel_end_col = col;
            app.sel_moved = 1;
        }
        app.needs_render = 1;
    }
}

static void pointer_handle_frame(void *data, struct wl_pointer *pointer) {}
static void pointer_handle_axis_source(void *data, struct wl_pointer *pointer, uint32_t axis_source) {}
static void pointer_handle_axis_stop(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis) {}
static void pointer_handle_axis_discrete(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t discrete) {
    if (discrete == 0) return;
    if (app.is_altscreen && app.mouse_reporting && !app.sel_dragging) {
        int row = (int)((app.mouse_y - app.padding_y) / app.font_height);
        int col = pango_x_to_col(row, app.mouse_x - app.padding_x);
        int btn = (discrete > 0) ? 65 : 64;
        for (int i = 0; i < abs(discrete); i++) send_mouse_report(btn, 0, col, row);
        return;
    }
    if (!app.is_altscreen) {
        int new_offset = app.scrollback_offset + (discrete * -3);
        if (new_offset < 0) new_offset = 0;
        if (new_offset > app.scrollback_count) new_offset = app.scrollback_count;
        if (new_offset != app.scrollback_offset) {
            app.scrollback_offset = new_offset;
        }
        if (app.sel_dragging) {
            int line, col;
            mouse_to_abs_pos(app.mouse_x, app.mouse_y, &line, &col);
            app.sel_end_line = line;
            app.sel_end_col = col;
            app.sel_moved = 1;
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
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { close(fd); return; }
    char *map_str = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (map_str == MAP_FAILED) { close(fd); return; }
    app.xkb_keymap = xkb_keymap_new_from_string(app.xkb_ctx, map_str, XKB_KEYMAP_FORMAT_TEXT_V1, 0);
    munmap(map_str, size);
    close(fd);
    app.xkb_state = xkb_state_new(app.xkb_keymap);
}

static void keyboard_key(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
    app.last_input_serial = serial;
    uint32_t keycode = key + 8;
    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        if (app.held_keycode == keycode) { app.held_keycode = 0; app.held_bytes_len = 0; }
        if (app.active_bind_keycode == keycode) { app.active_bind_keycode = 0; }
        return;
    }

    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        uint32_t mods = xkb_state_serialize_mods(app.xkb_state, XKB_STATE_MODS_DEPRESSED | XKB_STATE_MODS_LATCHED | XKB_STATE_MODS_EFFECTIVE);
        xkb_mod_index_t ctrl_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_CTRL);
        xkb_mod_index_t alt_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_ALT);
        xkb_mod_index_t shift_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_SHIFT);

        int ctrl = (ctrl_idx != XKB_MOD_INVALID && (mods & (1 << ctrl_idx))) ? 1 : 0;
        int alt = (alt_idx != XKB_MOD_INVALID && (mods & (1 << alt_idx))) ? 1 : 0;
        int shift = (shift_idx != XKB_MOD_INVALID && (mods & (1 << shift_idx))) ? 1 : 0;

        xkb_keysym_t sym = app.xkb_state ? xkb_state_key_get_one_sym(app.xkb_state, keycode) : XKB_KEY_NoSymbol;
        if (sym == XKB_KEY_Shift_L || sym == XKB_KEY_Shift_R || sym == XKB_KEY_Control_L || sym == XKB_KEY_Control_R ||
            sym == XKB_KEY_Alt_L || sym == XKB_KEY_Alt_R || sym == XKB_KEY_Super_L || sym == XKB_KEY_Super_R) return;

        if (ctrl && shift && !alt &&
            (sym == XKB_KEY_c || sym == XKB_KEY_C ||
             sym == XKB_KEY_Cyrillic_es || sym == XKB_KEY_Cyrillic_ES) &&
            app.sel_active) {
            copy_selection_to_clipboard(serial);
            return;
        }

        if (alt && !ctrl && !shift && (sym == XKB_KEY_v || sym == XKB_KEY_V)) {
            char dump_path[] = "/tmp/l-term-history-XXXXXX";
            int dump_fd = mkstemp(dump_path);
            if (dump_fd >= 0) {
                int total_lines = 0;
                int max_lines = 65536;
                char **lines = malloc(sizeof(char*) * max_lines);

                if (app.scrollback_count > 0) {
                    VTermScreenCell *row_cells = malloc(sizeof(VTermScreenCell) * app.cols);
                    if (row_cells) {
                        for (int i = 0; i < app.scrollback_count && total_lines < max_lines; i++) {
                            get_scrollback_line(i, row_cells, app.cols);
                            char line_buf[4096];
                            int line_len = 0;
                            for (int c = 0; c < app.cols; c++) {
                                if (row_cells[c].chars[0] == (uint32_t)-1) continue;
                                char utf8[16] = {0};
                                int len = get_cell_str(&row_cells[c], utf8);
                                if (line_len + len < (int)sizeof(line_buf)) {
                                    memcpy(line_buf + line_len, utf8, len);
                                    line_len += len;
                                }
                            }
                            while (line_len > 0 && (line_buf[line_len - 1] == ' ' || line_buf[line_len - 1] == '\t')) {
                                line_len--;
                            }
                            line_buf[line_len] = '\0';
                            lines[total_lines++] = strdup(line_buf);
                        }
                        free(row_cells);
                    }
                }

                VTermScreenCell *row_cells = malloc(sizeof(VTermScreenCell) * app.cols);
                if (row_cells) {
                    for (int r = 0; r < app.rows && total_lines < max_lines; r++) {
                        char line_buf[4096];
                        int line_len = 0;
                        for (int c = 0; c < app.cols; c++) {
                            VTermScreenCell cell;
                            vterm_screen_get_cell(app.vtscreen, (VTermPos){r, c}, &cell);
                            if (cell.chars[0] == (uint32_t)-1) continue;
                            char utf8[16] = {0};
                            int len = get_cell_str(&cell, utf8);
                            if (line_len + len < (int)sizeof(line_buf)) {
                                memcpy(line_buf + line_len, utf8, len);
                                line_len += len;
                            }
                        }
                        while (line_len > 0 && (line_buf[line_len - 1] == ' ' || line_buf[line_len - 1] == '\t')) {
                            line_len--;
                        }
                        line_buf[line_len] = '\0';
                        lines[total_lines++] = strdup(line_buf);
                    }
                    free(row_cells);
                }

                while (total_lines > 0) {
                    int empty = 1;
                    for (int i = 0; lines[total_lines - 1][i] != '\0'; i++) {
                        if (!isspace((unsigned char)lines[total_lines - 1][i])) {
                            empty = 0;
                            break;
                        }
                    }
                    if (empty) {
                        free(lines[total_lines - 1]);
                        total_lines--;
                    } else {
                        break;
                    }
                }

                for (int i = 0; i < total_lines; i++) {
                    dprintf(dump_fd, "%s\n", lines[i]);
                    free(lines[i]);
                }
                free(lines);
                close(dump_fd);

                char cmd[512];
                snprintf(cmd, sizeof(cmd), "\x15nvim + %s; rm -f %s\r", dump_path, dump_path);
                pty_write(cmd, strlen(cmd));
            }
            return;
        }

        xkb_keysym_t check_sym = xkb_keysym_to_lower(sym);
        for (int i = 0; i < app.binds_count; i++) {
            if (xkb_keysym_to_lower(app.binds[i].sym) == check_sym &&
                app.binds[i].need_ctrl == ctrl && app.binds[i].need_shift == shift && app.binds[i].need_alt == alt) {
                if (app.active_bind_keycode == keycode) return;
                app.active_bind_keycode = keycode;
                app.held_keycode = 0;
                app.held_bytes_len = 0;

                for (int a = 0; a < app.binds[i].actions_count; a++) {
                    const char *action = app.binds[i].actions[a];
                    if (strcmp(action, "font_increase") == 0) change_font_size(1);
                    else if (strcmp(action, "font_decrease") == 0) change_font_size(-1);
                    else if (strcasecmp(action, "Return") == 0 || strcasecmp(action, "Enter") == 0) pty_write("\r", 1);
                    else {
                        for (int j = 0; action[j] != '\0'; j++) {
                            if (action[j] == '\\' && action[j+1] != '\0') {
                                char next = action[j+1];
                                if (next == 'n' || next == 'r') { pty_write("\r", 1); j++; }
                                else if (next == 't') { pty_write("\t", 1); j++; }
                                else if (next == 'b') { pty_write("\x7f", 1); j++; }
                                else if (next == 'e') { pty_write("\x1b", 1); j++; }
                                else pty_write(&action[j], 1);
                            } else if (action[j] == '\n') {
                                pty_write("\r", 1);
                            } else {
                                pty_write(&action[j], 1);
                            }
                        }
                    }
                }
                return;
            }
        }

        if ((keycode == 36 || sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) && shift && !app.is_altscreen) {
            if (app.sel_active || app.sel_dragging) {
                app.sel_active = 0;
                app.sel_dragging = 0;
            }
            pty_write("\\\n", 2);
            app.scrollback_offset = 0;
            app.needs_render = 1;
            app.held_keycode = keycode;
            app.held_bytes_len = 2;
            memcpy(app.held_bytes, "\\\n", 2);
            app.next_repeat_time_ms = get_time_ms() + (app.repeat_delay_ms > 0 ? app.repeat_delay_ms : 250);
            app.is_repeating = 0;
            return;
        }

        if (ctrl && !alt && !shift && (sym == XKB_KEY_l || sym == XKB_KEY_L) && !app.is_altscreen) {
            clear_full_history();
            pty_write("\x0c", 1);
            return;
        }

        if (ctrl && !alt && !shift && (sym == XKB_KEY_c || sym == XKB_KEY_C)) {
            if (app.sel_active || app.sel_dragging) {
                app.sel_active = 0;
                app.sel_dragging = 0;
                app.needs_render = 1;
            }
            app.scrollback_offset = 0;
            if (app.is_altscreen) {
                pty_write("\x03", 1);
            } else {
                pid_t fg_pgrp = tcgetpgrp(app.pty_master);
                if (fg_pgrp > 1) kill(-fg_pgrp, SIGINT);
                else if (app.pid > 0) kill(-app.pid, SIGINT);
                pty_write("\x03", 1);
                app.needs_render = 1;
            }
            return;
        }

        if (app.scrollback_offset > 0 && !ctrl && !alt) {
            app.scrollback_offset = 0;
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
        } else if (app.xkb_state) {
            len = xkb_state_key_get_utf8(app.xkb_state, keycode, buf, sizeof(buf));
        }

        if (len > 0) {
            if (app.sel_active || app.sel_dragging) {
                app.sel_active = 0;
                app.sel_dragging = 0;
                app.needs_render = 1;
            }
            if (alt && len < (int)sizeof(buf) - 1) {
                memmove(buf + 1, buf, len);
                buf[0] = '\033';
                len++;
            }
            pty_write(buf, (size_t)len);
            app.held_keycode = keycode;
            app.held_bytes_len = len;
            memcpy(app.held_bytes, buf, len);
            app.next_repeat_time_ms = get_time_ms() + (app.repeat_delay_ms > 0 ? app.repeat_delay_ms : 250);
            app.is_repeating = 0;
        }
    }
}

static void keyboard_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf) {
    app.held_keycode = 0;
    app.held_bytes_len = 0;
    app.active_bind_keycode = 0;
    app.alt_pressed = 0;
    app.ctrl_pressed = 0;
    app.shift_pressed = 0;
    if (app.sel_dragging) {
        app.sel_dragging = 0;
        if (!(app.sel_moved || app.sel_start_line != app.sel_end_line || app.sel_start_col != app.sel_end_col)) {
            app.sel_active = 0;
        }
        app.needs_render = 1;
    }
    app.left_button_pressed = 0;
    app.middle_button_pressed = 0;
    app.dragging_scrollbar = 0;
}

static void keyboard_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *k2) {
    app.last_input_serial = s;
    app.needs_render = 1;
}

static void keyboard_modifiers(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t md, uint32_t ml, uint32_t mk, uint32_t g) {
    if (app.xkb_state && app.xkb_keymap) {
        xkb_state_update_mask(app.xkb_state, md, ml, mk, 0, 0, g);
        uint32_t mods = xkb_state_serialize_mods(app.xkb_state, XKB_STATE_MODS_DEPRESSED | XKB_STATE_MODS_LATCHED | XKB_STATE_MODS_EFFECTIVE);
        xkb_mod_index_t ctrl_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_CTRL);
        xkb_mod_index_t alt_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_ALT);
        xkb_mod_index_t shift_idx = xkb_keymap_mod_get_index(app.xkb_keymap, XKB_MOD_NAME_SHIFT);
        app.ctrl_pressed = (ctrl_idx != XKB_MOD_INVALID && (mods & (1 << ctrl_idx))) ? 1 : 0;
        app.alt_pressed = (alt_idx != XKB_MOD_INVALID && (mods & (1 << alt_idx))) ? 1 : 0;
        app.shift_pressed = (shift_idx != XKB_MOD_INVALID && (mods & (1 << shift_idx))) ? 1 : 0;
    }
}

static void keyboard_repeat_info(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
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
        }
    }
    if (app.data_device_manager && !app.data_device) {
        app.data_device = wl_data_device_manager_get_data_device(app.data_device_manager, app.seat);
    }
}

static void seat_handle_name(void *data, struct wl_seat *seat, const char *name) {}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_handle_capabilities,
    .name         = seat_handle_name,
};

static void registry_global(void *data, struct wl_registry *reg, uint32_t id, const char *interface, uint32_t ver) {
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

static void registry_global_remove(void *data, struct wl_registry *reg, uint32_t id) {}

static const struct wl_registry_listener registry_listener = {
    .global        = registry_global,
    .global_remove = registry_global_remove,
};

int main(int argc, char *argv[]) {
    int opt;
    while ((opt = getopt(argc, argv, "c:e:")) != -1) {
        switch (opt) {
            case 'c':
            case 'e':
                app.execute_cmd = optarg;
                break;
            default:
                fprintf(stderr, "Usage: %s [-c command] [-e command]\n", argv[0]);
                exit(EXIT_FAILURE);
        }
    }

    signal(SIGPIPE, SIG_IGN);
    setlocale(LC_ALL, "");
    load_config();

    app.inotify_fd = inotify_init1(IN_NONBLOCK);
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

    int pr = get_padding_right();
    int calc_cols = (DEFAULT_WIDTH - app.padding_x - pr) / (app.font_width > 0 ? app.font_width : 8);
    int calc_rows = (DEFAULT_HEIGHT - (app.padding_y * 2)) / (app.font_height > 0 ? app.font_height : 16);
    app.cols = calc_cols < MIN_VTERM_COLS ? MIN_VTERM_COLS : calc_cols;
    app.rows = calc_rows < MIN_VTERM_ROWS ? MIN_VTERM_ROWS : calc_rows;

    app.vterm = vterm_new(app.rows, app.cols);
    vterm_set_utf8(app.vterm, 1);

    VTermState *state = vterm_obtain_state(app.vterm);
    vterm_state_set_bold_highbright(state, 1);

    VTermScreen *vtscreen = vterm_obtain_screen(app.vterm);
    vterm_screen_enable_altscreen(vtscreen, 1);

    app.vtscreen = vtscreen;
    vterm_screen_reset(app.vtscreen, 1);

    vterm_output_set_callback(app.vterm, term_output, NULL);
    vterm_screen_set_callbacks(app.vtscreen, &vt_callbacks, NULL);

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

    struct termios term_attr;
    tcgetattr(STDIN_FILENO, &term_attr);
    term_attr.c_iflag |= (ICRNL | IXON);
    term_attr.c_oflag |= (OPOST | ONLCR);
    term_attr.c_lflag |= (ECHO | ICANON | ISIG | IEXTEN);
    term_attr.c_cc[VERASE] = 0x7f;

    app.pid = forkpty(&app.pty_master, NULL, &term_attr, NULL);
    if (app.pid == 0) {
        setenv("TERM", "xterm-256color", 1);
        const char *sh = app.shell ? app.shell : "fish";
        if (app.execute_cmd) {
            execlp(sh, sh, "-c", app.execute_cmd, NULL);
            execlp("/bin/sh", "sh", "-c", app.execute_cmd, NULL);
        } else {
            execlp(sh, sh, NULL);
            execlp("/bin/sh", "sh", NULL);
        }
        _exit(1);
    }

    int pty_flags = fcntl(app.pty_master, F_GETFL, 0);
    if (pty_flags >= 0) {
        fcntl(app.pty_master, F_SETFL, pty_flags | O_NONBLOCK);
    }

    resize_pty();

    int wl_fd = wl_display_get_fd(app.display);
    fd_set fds;
    int running = 1;

    while (running) {
        while (wl_display_prepare_read(app.display) != 0) {
            if (wl_display_dispatch_pending(app.display) < 0) {
                running = 0;
                break;
            }
        }
        if (!running) break;

        if (app.held_keycode != 0) {
            long long now = get_time_ms();
            if (now >= app.next_repeat_time_ms) {
                pty_write(app.held_bytes, (size_t)app.held_bytes_len);
                app.next_repeat_time_ms = now + (1000 / (app.repeat_rate_hz > 0 ? app.repeat_rate_hz : 30));
            }
        }

        if (app.sel_dragging && !app.is_altscreen && app.scrollback_count > 0) {
            long long now = get_time_ms();
            if (now - app.last_autoscroll_ms >= 40) {
                double content_height = (double)(app.rows * app.font_height);
                int scrolled = 0;
                if (app.mouse_y < app.padding_y && app.scrollback_offset < app.scrollback_count) {
                    app.scrollback_offset++;
                    scrolled = 1;
                } else if (app.mouse_y > app.padding_y + content_height && app.scrollback_offset > 0) {
                    app.scrollback_offset--;
                    scrolled = 1;
                }
                if (scrolled) {
                    int line, col;
                    mouse_to_abs_pos(app.mouse_x, app.mouse_y, &line, &col);
                    app.sel_end_line = line;
                    app.sel_end_col = col;
                    app.sel_moved = 1;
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

        FD_ZERO(&fds);
        FD_SET(wl_fd, &fds);
        FD_SET(app.pty_master, &fds);
        if (app.inotify_fd >= 0) FD_SET(app.inotify_fd, &fds);

        int max_fd = wl_fd;
        if (app.pty_master > max_fd) max_fd = app.pty_master;
        if (app.inotify_fd >= 0 && app.inotify_fd > max_fd) max_fd = app.inotify_fd;

        struct timeval tv = { .tv_sec = 0, .tv_usec = 10000 };
        struct timeval *tv_ptr = (app.held_keycode != 0 || app.sel_dragging) ? &tv : NULL;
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
                        int pr2 = get_padding_right();
                        int c_cols = (app.width - app.padding_x - pr2) / (app.font_width > 0 ? app.font_width : 8);
                        int c_rows = (app.height - (app.padding_y * 2)) / (app.font_height > 0 ? app.font_height : 16);
                        app.cols = c_cols < MIN_VTERM_COLS ? MIN_VTERM_COLS : c_cols;
                        app.rows = c_rows < MIN_VTERM_ROWS ? MIN_VTERM_ROWS : c_rows;
                        if (app.vterm) vterm_set_size(app.vterm, app.rows, app.cols);
                        resize_pty();
                        app.needs_render = 1;
                        if (!app.frame_callback) render();
                    }
                    ptr += sizeof(struct inotify_event) + event->len;
                }
            }
        }

        if (FD_ISSET(app.pty_master, &fds)) {
            char buf[16385];
            size_t total_read = 0;
            while (total_read < 65536) {
                ssize_t n = read(app.pty_master, buf, sizeof(buf) - 1);
                if (n > 0) {
                    buf[n] = '\0';
                    vterm_input_write(app.vterm, buf, (size_t)n);
                    total_read += (size_t)n;
                } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                    break;
                } else if (n < 0 && errno == EINTR) {
                    continue;
                } else {
                    running = 0;
                    break;
                }
            }
            if (app.needs_render && !app.frame_callback && app.configured) {
                render();
            }
        }
    }

    clear_full_history();
    free(app.sb_lines);
    free(app.render_row_cells);
    free(app.render_glyphs);
    free(app.clipboard_text);
    if (app.frame_callback) wl_callback_destroy(app.frame_callback);
    cleanup_buffer();
    cleanup_shm();
    if (app.scaled_font) cairo_scaled_font_destroy(app.scaled_font);
    if (app.pango_layout) g_object_unref(app.pango_layout);
    if (app.font_desc) pango_font_description_free(app.font_desc);
    if (app.data_source) wl_data_source_destroy(app.data_source);
    vterm_free(app.vterm);
    wl_display_disconnect(app.display);
    return 0;
}