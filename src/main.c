#define _DEFAULT_SOURCE
#define _XOPEN_SOURCE 600
#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <regex.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <time.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/wait.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef HAVE_TREESITTER
#include <tree_sitter/api.h>
#endif

#define CTRL_KEY(k) ((k) & 0x1f)
#define TAB_WIDTH 4

enum {
    KEY_NULL = 0,
    KEY_CTRL_A = 1,
    KEY_CTRL_B = 2,
    KEY_CTRL_C = 3,
    KEY_CTRL_F = 6,
    KEY_CTRL_D = 4,
    KEY_CTRL_E = 5,
    KEY_CTRL_H = 8,
    KEY_TAB = 9,
    KEY_CTRL_J = 10,
    KEY_CTRL_K = 11,
    KEY_CTRL_L = 12,
    KEY_ENTER = 13,
    KEY_CTRL_N = 14,
    KEY_CTRL_O = 15,
    KEY_CTRL_P = 16,
    KEY_CTRL_Q = 17,
    KEY_CTRL_R = 18,
    KEY_CTRL_T = 20,
    KEY_CTRL_W = 23,
    KEY_CTRL_X = 24,
    KEY_CTRL_Z = 26,
    KEY_ESC = 27,
    KEY_BACKSPACE = 127,
    KEY_ARROW_LEFT = 1000,
    KEY_ARROW_RIGHT,
    KEY_ARROW_UP,
    KEY_ARROW_DOWN,
    KEY_CTRL_ARROW_LEFT,
    KEY_CTRL_ARROW_RIGHT,
    KEY_DEL,
    KEY_CTRL_SHIFT_O,
    KEY_ALT_H,
    KEY_ALT_L,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_MOUSE,
    KEY_UNICODE_BASE = 0x100000
};

typedef enum {
    MODE_NORMAL = 0,
    MODE_INSERT,
    MODE_VISUAL,
    MODE_VISUAL_LINE,
    MODE_COMMAND,
    MODE_SEARCH
} EditorMode;

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} Line;

#define MAX_UNDO 256
#define MAX_UNDO_BYTES (32ULL * 1024ULL * 1024ULL)

typedef struct {
    size_t off;
    size_t len;
} UndoLine;

typedef struct {
    char *blob;
    size_t blob_len;
    UndoLine *lines;
    size_t num_lines;
    size_t row;
    size_t col;
    bool dirty;
} UndoState;

typedef struct {
    size_t row;
    size_t col;
    int64_t created_at;
} Mark;

typedef struct {
    Line *lines;
    size_t num_lines;
    size_t cap_lines;
    char *filename;
    bool dirty;
    bool read_only;
    int lsp_version;
    UndoState undo_stack[MAX_UNDO];
    size_t undo_top;
    UndoState redo_stack[MAX_UNDO];
    size_t redo_top;
    char *git_marks;
    size_t git_marks_cap;
    char git_branch[64];
    bool git_in_repo;
    char git_head_tmp[128];
    unsigned long edit_seq;
    unsigned long git_seq;
    Mark *marks;
    size_t num_marks;
    size_t cap_marks;
    bool has_last_vis;
    EditorMode last_vis_mode;
    size_t last_vis_anchor_row;
    size_t last_vis_anchor_col;
    size_t last_vis_cur_row;
    size_t last_vis_cur_col;
} Buffer;

typedef enum {
    SPLIT_LEAF = 0,
    SPLIT_H,
    SPLIT_V
} SplitType;

typedef struct WinNode {
    SplitType type;
    struct WinNode *parent;
    struct WinNode *first;
    struct WinNode *second;

    Buffer *buf;
    size_t row;
    size_t col;
    size_t pref_col;
    size_t row_off;
    size_t col_off;
    size_t sub_row_off;

    int top;
    int left;
    int height;
    int width;
} WinNode;

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} ABuf;

#define MAX_TABS 32

typedef struct TabPage {
    WinNode *root;
    WinNode *cur_win;
} TabPage;

typedef struct {
    struct termios orig_termios;
    bool raw_enabled;
    int screen_rows;
    int screen_cols;
    EditorMode mode;
    EditorMode prev_mode;
    int op_char;
    int motion_prefix;
    int count1;
    bool has_count1;
    int count2;
    bool has_count2;
    size_t vis_row;
    size_t vis_col;
    WinNode *root;
    WinNode *cur_win;
    TabPage tabs[MAX_TABS];
    int num_tabs;
    int cur_tab;
    Buffer **buffers;
    size_t num_buffers;
    char cmd_buf[512];
    size_t cmd_len;
    char search_query[512];
    bool search_hl_active;
    size_t search_orig_row;
    size_t search_orig_col;
    size_t search_orig_row_off;
    size_t search_orig_col_off;
    size_t search_orig_tree_sel;
    size_t search_orig_tree_off;
    char status_msg[256];
    bool status_is_err;
    bool should_quit;
    char *yank_buf;
    bool yank_is_line;
    int mouse_btn;
    int mouse_x;
    int mouse_y;
    bool mouse_press;
    bool mouse_dragging;
    size_t mouse_drag_row;
    size_t mouse_drag_col;

    int lsp_to_fd;
    int lsp_from_fd;
    pid_t lsp_pid;
    bool lsp_active;
    char lsp_cmd[256];
    int lsp_next_id;
    int lsp_def_id;
    int lsp_hover_id;
    int lsp_comp_id;
    char *lsp_rx;
    size_t lsp_rx_len;
    size_t lsp_rx_cap;
    struct {
        size_t line;
        size_t col;
        int severity;
        char msg[128];
    } lsp_diags[128];
    size_t lsp_num_diags;
#ifdef HAVE_TREESITTER
    TSParser *ts_parser;
#endif
    bool term_open;
    bool term_focused;
    int term_fd;
    pid_t term_pid;
    int term_rows;
    int term_cols;
    int term_top;
    int term_left;
    int term_cx;
    int term_cy;
    int term_saved_cx;
    int term_saved_cy;
    int term_fg;
    int term_bg;
    bool term_bold;
    int term_esc_state;
    char term_esc_buf[256];
    size_t term_esc_len;
    unsigned char term_utf8_buf[4];
    int term_utf8_len;
    int term_utf8_need;
    struct {
        char ch[5];
        int fg;
        int bg;
        bool bold;
    } *term_cells;
    bool cmd_out_open;
    char cmd_out_title[256];
    char **cmd_out_lines;
    size_t cmd_out_count;
    size_t cmd_out_off;
    bool comp_open;
    char comp_items[16][64];
    char comp_kinds[16][8];
    int comp_count;
    int comp_sel;
    bool tree_open;
    bool tree_focused;
    int tree_width;
    int side_width;
    int tree_ratio;
    int term_ratio;
    char tree_root[PATH_MAX];
    struct TreeEntry *tree_items;
    size_t tree_count;
    size_t tree_cap;
    size_t tree_sel;
    size_t tree_off;
    char **tree_expanded;
    size_t tree_exp_count;
    size_t tree_exp_cap;
    bool marks_open;
    size_t marks_sel;
    size_t marks_off;
    bool help_open;
    size_t help_off;
    bool help_search_active;
    char help_query[128];
    size_t help_qlen;
    size_t help_match_line;
    bool help_has_match;
    int space_seq;
    bool fm_open;
    char fm_dir[PATH_MAX];
    struct FMEntry *fm_items;
    size_t fm_count;
    size_t fm_sel;
    size_t fm_off;
    bool fm_cmd_active;
    char fm_cmd[512];
    size_t fm_cmd_len;
    char fm_msg[256];
    bool fm_msg_err;
    bool fm_search_active;
    char fm_query[128];
    size_t fm_qlen;
    bool fm_show_hidden;
} Editor;

typedef struct FMEntry {
    char name[256];
    bool is_dir;
    off_t size;
} FMEntry;

typedef struct TreeEntry {
    char *name;
    char *path;
    char *link_target;
    int depth;
    bool is_dir;
    bool is_link;
    bool is_expanded;
} TreeEntry;

static Editor E;
static ABuf E_render_ab = {0};
static volatile sig_atomic_t winch_received = 0;
static void term_poll(void);
static void lsp_poll(void);
static void editor_refresh_screen(void);
static void clear_pending(void);
static void visual_delete_selection(void);
static void lsp_did_change(Buffer *b);
static void enter_command_mode(EditorMode mode);
static int gutter_width(const Buffer *b);
static void handle_mouse_event(void);

static void die(const char *msg) {
    if (E.raw_enabled) {
        write(STDOUT_FILENO, "\x1b[?1049l\x1b[?25h\x1b[0m", 18);
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &E.orig_termios);
    }
    perror(msg);
    exit(1);
}

static void set_status(bool is_err, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(E.status_msg, sizeof(E.status_msg), fmt, ap);
    va_end(ap);
    E.status_is_err = is_err;
}

static size_t utf8_char_len(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

static size_t utf8_next(const char *s, size_t len, size_t pos) {
    if (pos >= len) return len;
    size_t clen = utf8_char_len((unsigned char)s[pos]);
    return (pos + clen <= len) ? pos + clen : len;
}

static size_t utf8_prev(const char *s, size_t pos) {
    if (pos == 0) return 0;
    size_t p = pos - 1;
    while (p > 0 && (((unsigned char)s[p] & 0xC0) == 0x80)) {
        p--;
    }
    return p;
}

static size_t utf8_decode_at(const char *s, size_t len, size_t pos, uint32_t *out_cp) {
    if (pos >= len) {
        *out_cp = 0;
        return 0;
    }
    unsigned char c0 = (unsigned char)s[pos];
    if (c0 < 0x80) {
        *out_cp = c0;
        return 1;
    }
    if ((c0 & 0xE0) == 0xC0 && pos + 1 < len) {
        unsigned char c1 = (unsigned char)s[pos + 1];
        if ((c1 & 0xC0) == 0x80) {
            *out_cp = ((uint32_t)(c0 & 0x1F) << 6) | (uint32_t)(c1 & 0x3F);
            return 2;
        }
    } else if ((c0 & 0xF0) == 0xE0 && pos + 2 < len) {
        unsigned char c1 = (unsigned char)s[pos + 1];
        unsigned char c2 = (unsigned char)s[pos + 2];
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80) {
            *out_cp = ((uint32_t)(c0 & 0x0F) << 12) |
                      ((uint32_t)(c1 & 0x3F) << 6) |
                      (uint32_t)(c2 & 0x3F);
            return 3;
        }
    } else if ((c0 & 0xF8) == 0xF0 && pos + 3 < len) {
        unsigned char c1 = (unsigned char)s[pos + 1];
        unsigned char c2 = (unsigned char)s[pos + 2];
        unsigned char c3 = (unsigned char)s[pos + 3];
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80 && (c3 & 0xC0) == 0x80) {
            *out_cp = ((uint32_t)(c0 & 0x07) << 18) |
                      ((uint32_t)(c1 & 0x3F) << 12) |
                      ((uint32_t)(c2 & 0x3F) << 6) |
                      (uint32_t)(c3 & 0x3F);
            return 4;
        }
    }
    *out_cp = c0;
    return 1;
}

static size_t utf8_char_count(const char *s, size_t len) {
    size_t cnt = 0;
    for (size_t i = 0; i < len; ) {
        i = utf8_next(s, len, i);
        cnt++;
    }
    return cnt;
}

static bool cp_is_upper(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return true;
    if (cp >= 0x0400 && cp <= 0x042F) return true;
    return false;
}

static uint32_t cp_tolower(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    if (cp >= 0x0410 && cp <= 0x042F) return cp + 0x20;
    if (cp >= 0x0400 && cp <= 0x040F) return cp + 0x50;
    return cp;
}

static size_t encode_utf8_cp(uint32_t cp, char out[5]) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        out[1] = '\0';
        return 1;
    } else if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        out[2] = '\0';
        return 2;
    } else if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        out[3] = '\0';
        return 3;
    } else if (cp <= 0x10FFFF) {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        out[4] = '\0';
        return 4;
    }
    return 0;
}

static bool is_word_char(unsigned char c) {
    return isalnum(c) || c == '_' || c >= 0x80;
}

static void ab_append(ABuf *ab, const char *s, size_t len) {
    if (len > (size_t)PTRDIFF_MAX || ab->len > (size_t)PTRDIFF_MAX - len - 1) {
        die("ab_append");
    }
    if (ab->len + len + 1 > ab->cap) {
        size_t ncap = ab->cap ? ab->cap * 2 : 4096;
        while (ncap < ab->len + len + 1) ncap *= 2;
        char *nb = realloc(ab->buf, ncap);
        if (!nb) die("realloc");
        ab->buf = nb;
        ab->cap = ncap;
    }
    if (len > 0 && s) memcpy(ab->buf + ab->len, s, len);
    ab->len += len;
    ab->buf[ab->len] = '\0';
}

static void ab_str(ABuf *ab, const char *s) {
    ab_append(ab, s, strlen(s));
}

static void ab_printf(ABuf *ab, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t len = (size_t)n < sizeof(tmp) ? (size_t)n : sizeof(tmp) - 1;
        ab_append(ab, tmp, len);
    }
}

static void disable_raw_mode(void) {
    if (E.raw_enabled) {
        write(STDOUT_FILENO, "\x1b[<u\x1b[>4;0m\x1b[?1006l\x1b[?1002l\x1b[?1000l\x1b[2 q\x1b[?25h\x1b[0m\x1b[?1049l", 59);
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &E.orig_termios);
        E.raw_enabled = false;
    }
}

static void update_window_size(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0) {
        E.screen_rows = 24;
        E.screen_cols = 80;
    } else {
        E.screen_rows = ws.ws_row;
        E.screen_cols = ws.ws_col;
    }
}

static void handle_sigwinch(int sig) {
    (void)sig;
    winch_received = 1;
}

static void ensure_tty_fds(void) {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        int tty = open("/dev/tty", O_RDWR);
        if (tty >= 0) {
            if (!isatty(STDIN_FILENO)) dup2(tty, STDIN_FILENO);
            if (!isatty(STDOUT_FILENO)) dup2(tty, STDOUT_FILENO);
            if (tty > 2) close(tty);
        }
    }
}

static void enable_raw_mode(void) {
    ensure_tty_fds();
    while (tcgetattr(STDIN_FILENO, &E.orig_termios) == -1) {
        if (errno == EINTR) continue;
        die("tcgetattr");
    }
    static bool atexit_reg = false;
    if (!atexit_reg) { atexit(disable_raw_mode); atexit_reg = true; }

    struct termios raw = E.orig_termios;
    raw.c_iflag &= ~(unsigned)(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(unsigned)(OPOST);
    raw.c_cflag |= (unsigned)(CS8);
    raw.c_lflag &= ~(unsigned)(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 1;

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) die("tcsetattr");
    E.raw_enabled = true;
    write(STDOUT_FILENO, "\x1b[?1049h\x1b[2J\x1b[H\x1b[2 q\x1b[?1000h\x1b[?1002h\x1b[?1006h\x1b[>4;2m\x1b[>1u", 56);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigwinch;
    sigaction(SIGWINCH, &sa, NULL);
}

static int read_byte_timeout(int timeout_ms) {
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(STDIN_FILENO, &rfds);
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    if (select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv) > 0) {
        unsigned char c = 0;
        if (read(STDIN_FILENO, &c, 1) == 1) return (int)c;
    }
    return -1;
}

static int read_key(void) {
    unsigned char c = 0;
    while (1) {
        if (winch_received) {
            winch_received = 0;
            update_window_size();
            return KEY_NULL;
        }
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        int maxfd = STDIN_FILENO;
        if (E.term_open && E.term_fd >= 0) {
            FD_SET(E.term_fd, &rfds);
            if (E.term_fd > maxfd) maxfd = E.term_fd;
        }
        if (E.lsp_active && E.lsp_from_fd >= 0) {
            FD_SET(E.lsp_from_fd, &rfds);
            if (E.lsp_from_fd > maxfd) maxfd = E.lsp_from_fd;
        }
        struct timeval tv = {0, 100000};
        int ready = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR) continue;
            die("select");
        }
        bool need_redraw = false;
        if (E.term_open && E.term_fd >= 0 && FD_ISSET(E.term_fd, &rfds)) {
            term_poll();
            need_redraw = true;
        }
        if (E.lsp_active && E.lsp_from_fd >= 0 && FD_ISSET(E.lsp_from_fd, &rfds)) {
            lsp_poll();
            need_redraw = true;
        }
        if (FD_ISSET(STDIN_FILENO, &rfds)) {
            ssize_t n = read(STDIN_FILENO, &c, 1);
            if (n == 1) break;
            if (n == -1 && errno != EAGAIN && errno != EINTR) die("read");
        }
        if (need_redraw) {
            editor_refresh_screen();
        }
    }

    if (c == KEY_ESC) {
        int b1 = read_byte_timeout(15);
        if (b1 == -1) return KEY_ESC;
        if (b1 == '[') {
            int b2 = read_byte_timeout(15);
            if (b2 == -1) return KEY_ESC;
            if (b2 == '<') {
                char mbuf[64];
                size_t mlen = 0;
                int ch;
                while (mlen + 1 < sizeof(mbuf) && (ch = read_byte_timeout(15)) != -1) {
                    mbuf[mlen++] = (char)ch;
                    if (ch == 'M' || ch == 'm') break;
                }
                mbuf[mlen] = '\0';
                int btn = 0, mx = 1, my = 1;
                char endc = 0;
                if (sscanf(mbuf, "%d;%d;%d%c", &btn, &mx, &my, &endc) == 4 &&
                    (endc == 'M' || endc == 'm')) {
                    E.mouse_btn = btn;
                    E.mouse_x = mx;
                    E.mouse_y = my;
                    E.mouse_press = (endc == 'M');
                    return KEY_MOUSE;
                }
                return KEY_NULL;
            }
            if (b2 >= '0' && b2 <= '9') {
                char cbuf[32];
                size_t clen = 0;
                cbuf[clen++] = (char)b2;
                int ch;
                char fin = 0;
                while (clen + 1 < sizeof(cbuf) && (ch = read_byte_timeout(15)) != -1) {
                    if (ch >= 0x40 && ch <= 0x7E) {
                        fin = (char)ch;
                        break;
                    }
                    cbuf[clen++] = (char)ch;
                }
                cbuf[clen] = '\0';
                if (fin == '~' && clen == 1) {
                    switch (cbuf[0]) {
                        case '1': return KEY_HOME;
                        case '3': return KEY_DEL;
                        case '4': return KEY_END;
                        case '5': return KEY_PAGE_UP;
                        case '6': return KEY_PAGE_DOWN;
                        case '7': return KEY_HOME;
                        case '8': return KEY_END;
                    }
                } else if (fin == 'u') {
                    int cp = atoi(cbuf);
                    char *semi = strchr(cbuf, ';');
                    int mod = semi ? atoi(semi + 1) : 1;
                    if (cp > 0) {
                        int m = mod > 0 ? mod - 1 : 0;
                        if ((cp == 79 || cp == 111) && (m & 4)) {
                            if ((m & 1) || cp == 79) return KEY_CTRL_SHIFT_O;
                            return KEY_CTRL_O;
                        }
                        if ((cp == 104 || cp == 72) && (m & 2)) return KEY_ALT_H;
                        if ((cp == 108 || cp == 76) && (m & 2)) return KEY_ALT_L;
                        if (cp == 27) return KEY_ESC;
                        if (cp == 9 && m == 0) return KEY_TAB;
                        if (cp == 13 && m == 0) return KEY_ENTER;
                        if (cp == 127 && m == 0) return KEY_BACKSPACE;
                        if ((m & 4) && !(m & 2)) {
                            if (cp >= 'a' && cp <= 'z') return CTRL_KEY(cp);
                            if (cp >= 'A' && cp <= 'Z') return CTRL_KEY(cp - 'A' + 'a');
                            if (cp == '[') return KEY_ESC;
                            if (cp == '\\') return 28;
                            if (cp == ']') return 29;
                            if (cp == '^' || cp == '6') return 30;
                            if (cp == '_' || cp == '/') return 31;
                            if (cp == ' ') return KEY_NULL;
                        }
                        if (!(m & 4) && !(m & 2) && cp >= 32) {
                            if (cp < 127) return cp;
                            if (cp >= 128 && cp <= 0x10FFFF) return KEY_UNICODE_BASE + cp;
                        }
                        if (m & 2) return KEY_NULL;
                    }
                } else if (fin == '~') {
                    int k = 0, mod = 1, cp = 0;
                    if (sscanf(cbuf, "%d;%d;%d", &k, &mod, &cp) == 3 && k == 27) {
                        int m = mod > 0 ? mod - 1 : 0;
                        if ((cp == 79 || cp == 111) && (m & 4)) {
                            if ((m & 1) || cp == 79) return KEY_CTRL_SHIFT_O;
                            return KEY_CTRL_O;
                        }
                        if ((m & 4) && !(m & 2) && cp >= 'a' && cp <= 'z') return CTRL_KEY(cp);
                        if (m & 2) return KEY_NULL;
                    }
                } else if (fin == 'C' || fin == 'D') {
                    int n1 = 0, mod = 1;
                    int parsed = sscanf(cbuf, "%d;%d", &n1, &mod);
                    if (parsed == 1) mod = n1;
                    if ((mod - 1) & 4) {
                        return (fin == 'D') ? KEY_CTRL_ARROW_LEFT : KEY_CTRL_ARROW_RIGHT;
                    }
                    return (fin == 'D') ? KEY_ARROW_LEFT : KEY_ARROW_RIGHT;
                }
            } else {
                switch (b2) {
                    case 'A': return KEY_ARROW_UP;
                    case 'B': return KEY_ARROW_DOWN;
                    case 'C': return KEY_ARROW_RIGHT;
                    case 'D': return KEY_ARROW_LEFT;
                    case 'H': return KEY_HOME;
                    case 'F': return KEY_END;
                }
            }
        } else if (b1 == 'O') {
            int b2 = read_byte_timeout(15);
            switch (b2) {
                case 'H': return KEY_HOME;
                case 'F': return KEY_END;
                case 'c': return KEY_CTRL_ARROW_RIGHT;
                case 'd': return KEY_CTRL_ARROW_LEFT;
            }
        } else if (b1 == 'h' || b1 == 'H') {
            return KEY_ALT_H;
        } else if (b1 == 'l' || b1 == 'L') {
            return KEY_ALT_L;
        } else {
            if ((b1 & 0xE0) == 0xC0) (void)read_byte_timeout(15);
            else if ((b1 & 0xF0) == 0xE0) { (void)read_byte_timeout(15); (void)read_byte_timeout(15); }
            else if ((b1 & 0xF8) == 0xF0) { (void)read_byte_timeout(15); (void)read_byte_timeout(15); (void)read_byte_timeout(15); }
            return KEY_NULL;
        }
    }

    if (c >= 0xC0) {
        size_t need = utf8_char_len(c);
        unsigned char ubuf[4];
        ubuf[0] = c;
        bool ok = (need >= 2 && need <= 4);
        for (size_t i = 1; ok && i < need; i++) {
            int nb = read_byte_timeout(15);
            if (nb < 0 || (((unsigned char)nb & 0xC0) != 0x80)) {
                ok = false;
                break;
            }
            ubuf[i] = (unsigned char)nb;
        }
        if (ok) {
            uint32_t cp = 0;
            utf8_decode_at((const char *)ubuf, need, 0, &cp);
            if (cp >= 128 && cp <= 0x10FFFF) {
                return KEY_UNICODE_BASE + (int)cp;
            }
        }
        return KEY_NULL;
    }

    return (int)c;
}

static void line_init(Line *l, const char *s, size_t len) {
    l->cap = len + 1;
    l->data = malloc(l->cap);
    if (!l->data) die("malloc");
    if (len > 0 && s) memcpy(l->data, s, len);
    l->data[len] = '\0';
    l->len = len;
}

static void line_insert_bytes(Line *l, size_t at, const char *s, size_t slen) {
    if (at > l->len) at = l->len;
    if (l->len + slen + 1 > l->cap) {
        size_t ncap = l->cap ? l->cap * 2 : 32;
        while (ncap < l->len + slen + 1) ncap *= 2;
        char *nd = realloc(l->data, ncap);
        if (!nd) die("realloc");
        l->data = nd;
        l->cap = ncap;
    }
    memmove(l->data + at + slen, l->data + at, l->len - at + 1);
    memcpy(l->data + at, s, slen);
    l->len += slen;
}

static void line_delete_range(Line *l, size_t at, size_t count) {
    if (at >= l->len || count == 0) return;
    if (at + count > l->len) count = l->len - at;
    memmove(l->data + at, l->data + at + count, l->len - (at + count) + 1);
    l->len -= count;
}

static void undo_state_free(UndoState *st);

static void buffer_free(Buffer *b) {
    if (!b) return;
    for (size_t i = 0; i < b->num_lines; i++) free(b->lines[i].data);
    free(b->lines);
    free(b->filename);
    free(b->git_marks);
    free(b->marks);
    for (size_t i = 0; i < b->undo_top; i++) undo_state_free(&b->undo_stack[i]);
    for (size_t i = 0; i < b->redo_top; i++) undo_state_free(&b->redo_stack[i]);
    free(b);
}

static void win_tree_free(WinNode *n) {
    if (!n) return;
    if (n->type != SPLIT_LEAF) {
        win_tree_free(n->first);
        win_tree_free(n->second);
    }
    free(n);
}

static bool win_node_uses_buf(const WinNode *n, const Buffer *b) {
    if (!n) return false;
    if (n->type == SPLIT_LEAF) return n->buf == b;
    return win_node_uses_buf(n->first, b) || win_node_uses_buf(n->second, b);
}

static void gc_unused_buffers(void) {
    size_t i = 0;
    while (i < E.num_buffers) {
        Buffer *b = E.buffers[i];
        bool used = false;
        for (int t = 0; t < E.num_tabs; t++) {
            WinNode *r = (t == E.cur_tab) ? E.root : E.tabs[t].root;
            if (win_node_uses_buf(r, b)) {
                used = true;
                break;
            }
        }
        if (!used && !b->dirty) {
            buffer_free(b);
            for (size_t j = i; j + 1 < E.num_buffers; j++) {
                E.buffers[j] = E.buffers[j + 1];
            }
            E.num_buffers--;
        } else {
            i++;
        }
    }
}

static Buffer *buffer_create(void) {
    Buffer *b = calloc(1, sizeof(Buffer));
    if (!b) die("calloc");
    b->cap_lines = 16;
    b->lines = malloc(b->cap_lines * sizeof(Line));
    if (!b->lines) die("malloc");
    line_init(&b->lines[0], "", 0);
    b->num_lines = 1;

    E.buffers = realloc(E.buffers, (E.num_buffers + 1) * sizeof(Buffer *));
    if (!E.buffers) die("realloc");
    E.buffers[E.num_buffers++] = b;
    return b;
}

static void buffer_insert_line(Buffer *b, size_t at, const char *s, size_t len) {
    if (at > b->num_lines) at = b->num_lines;
    if (b->num_lines + 1 > b->cap_lines) {
        b->cap_lines *= 2;
        b->lines = realloc(b->lines, b->cap_lines * sizeof(Line));
        if (!b->lines) die("realloc");
    }
    memmove(&b->lines[at + 1], &b->lines[at], (b->num_lines - at) * sizeof(Line));
    line_init(&b->lines[at], s, len);
    b->num_lines++;
    b->edit_seq++;
}

static void buffer_delete_line(Buffer *b, size_t at) {
    if (at >= b->num_lines) return;
    free(b->lines[at].data);
    if (b->num_lines == 1) {
        line_init(&b->lines[0], "", 0);
        return;
    }
    memmove(&b->lines[at], &b->lines[at + 1], (b->num_lines - at - 1) * sizeof(Line));
    b->num_lines--;
    b->edit_seq++;
}

static void undo_state_free(UndoState *st) {
    free(st->blob);
    free(st->lines);
    st->blob = NULL;
    st->blob_len = 0;
    st->lines = NULL;
    st->num_lines = 0;
}

static size_t undo_state_bytes(const UndoState *st) {
    return sizeof(UndoState) + st->blob_len + st->num_lines * sizeof(UndoLine);
}

static void undo_enforce_budget(Buffer *b) {
    size_t total = 0;
    for (size_t i = 0; i < b->undo_top; i++) total += undo_state_bytes(&b->undo_stack[i]);
    for (size_t i = 0; i < b->redo_top; i++) total += undo_state_bytes(&b->redo_stack[i]);
    while (total > MAX_UNDO_BYTES && b->undo_top > 1) {
        total -= undo_state_bytes(&b->undo_stack[0]);
        undo_state_free(&b->undo_stack[0]);
        memmove(&b->undo_stack[0], &b->undo_stack[1], (b->undo_top - 1) * sizeof(UndoState));
        b->undo_top--;
    }
}

static void undo_clear_redo(Buffer *b) {
    for (size_t i = 0; i < b->redo_top; i++) {
        undo_state_free(&b->redo_stack[i]);
    }
    b->redo_top = 0;
}

static void undo_capture(const Buffer *b, size_t row, size_t col, UndoState *out) {
    out->num_lines = b->num_lines;
    out->lines = malloc(b->num_lines * sizeof(UndoLine));
    if (!out->lines) die("malloc");
    size_t total = 0;
    for (size_t i = 0; i < b->num_lines; i++) {
        total += b->lines[i].len + 1;
    }
    out->blob_len = total;
    out->blob = malloc(total ? total : 1);
    if (!out->blob) die("malloc");
    size_t off = 0;
    for (size_t i = 0; i < b->num_lines; i++) {
        size_t len = b->lines[i].len;
        out->lines[i].off = off;
        out->lines[i].len = len;
        if (len > 0) memcpy(out->blob + off, b->lines[i].data, len);
        out->blob[off + len] = '\0';
        off += len + 1;
    }
    out->row = row;
    out->col = col;
    out->dirty = b->dirty;
}

static void undo_restore(Buffer *b, WinNode *w, const UndoState *st) {
    for (size_t i = st->num_lines; i < b->num_lines; i++) {
        free(b->lines[i].data);
        b->lines[i].data = NULL;
        b->lines[i].len = 0;
        b->lines[i].cap = 0;
    }
    if (st->num_lines > b->cap_lines) {
        b->cap_lines = st->num_lines + 16;
        b->lines = realloc(b->lines, b->cap_lines * sizeof(Line));
        if (!b->lines) die("realloc");
    }
    for (size_t i = 0; i < st->num_lines; i++) {
        const char *src_s = st->blob + st->lines[i].off;
        size_t len = st->lines[i].len;
        if (i < b->num_lines && b->lines[i].data && b->lines[i].cap >= len + 1) {
            if (len > 0) memcpy(b->lines[i].data, src_s, len);
            b->lines[i].data[len] = '\0';
            b->lines[i].len = len;
        } else {
            if (i < b->num_lines) free(b->lines[i].data);
            line_init(&b->lines[i], src_s, len);
        }
    }
    b->num_lines = st->num_lines;
    b->dirty = st->dirty;
    b->edit_seq++;
    w->row = st->row;
    w->col = st->col;
    w->pref_col = st->col;
}

static void buffer_push_undo(Buffer *b, size_t row, size_t col) {
    undo_clear_redo(b);
    if (b->undo_top == MAX_UNDO) {
        undo_state_free(&b->undo_stack[0]);
        memmove(&b->undo_stack[0], &b->undo_stack[1], (MAX_UNDO - 1) * sizeof(UndoState));
        b->undo_top--;
    }
    undo_capture(b, row, col, &b->undo_stack[b->undo_top++]);
    undo_enforce_budget(b);
}

static void buffer_undo(WinNode *w) {
    Buffer *b = w->buf;
    if (b->undo_top == 0) {
        set_status(false, "Already at oldest change");
        return;
    }
    if (b->redo_top == MAX_UNDO) {
        undo_state_free(&b->redo_stack[0]);
        memmove(&b->redo_stack[0], &b->redo_stack[1], (MAX_UNDO - 1) * sizeof(UndoState));
        b->redo_top--;
    }
    undo_capture(b, w->row, w->col, &b->redo_stack[b->redo_top++]);
    UndoState st = b->undo_stack[--b->undo_top];
    undo_restore(b, w, &st);
    undo_state_free(&st);
}

static void buffer_redo(WinNode *w) {
    Buffer *b = w->buf;
    if (b->redo_top == 0) {
        set_status(false, "Already at newest change");
        return;
    }
    if (b->undo_top == MAX_UNDO) {
        undo_state_free(&b->undo_stack[0]);
        memmove(&b->undo_stack[0], &b->undo_stack[1], (MAX_UNDO - 1) * sizeof(UndoState));
        b->undo_top--;
    }
    undo_capture(b, w->row, w->col, &b->undo_stack[b->undo_top++]);
    UndoState st = b->redo_stack[--b->redo_top];
    undo_restore(b, w, &st);
    undo_state_free(&st);
}

static uint64_t hash_undo_state(const UndoState *st) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < st->num_lines; i++) {
        const char *s = st->blob + st->lines[i].off;
        for (size_t j = 0; j < st->lines[i].len; j++) {
            h ^= (unsigned char)s[j];
            h *= 1099511628211ULL;
        }
        h ^= '\n';
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t hash_lines(const Line *lines, size_t num_lines) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < num_lines; i++) {
        for (size_t j = 0; j < lines[i].len; j++) {
            h ^= (unsigned char)lines[i].data[j];
            h *= 1099511628211ULL;
        }
        h ^= '\n';
        h *= 1099511628211ULL;
    }
    return h;
}

static bool buffer_get_cache_path(const Buffer *b, const char *ext, char *out, size_t cap) {
    if (!b || !b->filename || !b->filename[0]) return false;
    const char *home = getenv("HOME");
    if (!home || !home[0]) return false;

    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s/.cache", home);
    mkdir(dir, 0755);
    snprintf(dir, sizeof(dir), "%s/.cache/ete", home);
    mkdir(dir, 0755);

    char abs_path[PATH_MAX * 2];
    char rp[PATH_MAX];
    if (realpath(b->filename, rp)) {
        snprintf(abs_path, sizeof(abs_path), "%s", rp);
    } else if (b->filename[0] == '/') {
        snprintf(abs_path, sizeof(abs_path), "%s", b->filename);
    } else {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd))) {
            snprintf(abs_path, sizeof(abs_path), "%s/%s", cwd, b->filename);
        } else {
            snprintf(abs_path, sizeof(abs_path), "%s", b->filename);
        }
    }

    uint64_t h1 = 14695981039346656037ULL;
    uint64_t h2 = 0x9e3779b97f4a7c15ULL;
    for (const unsigned char *p = (const unsigned char *)abs_path; *p; p++) {
        h1 ^= *p;
        h1 *= 1099511628211ULL;
        h2 ^= *p;
        h2 *= 0xbf58476d1ce4e5b9ULL;
    }
    int n = snprintf(out, cap, "%s/%016llx%016llx.%s", dir,
                     (unsigned long long)h1, (unsigned long long)h2, ext);
    return n > 0 && (size_t)n < cap;
}

static bool buffer_get_undo_path(const Buffer *b, char *out, size_t cap) {
    return buffer_get_cache_path(b, "undo", out, cap);
}

static void buffer_save_marks(const Buffer *b) {
    if (!b || b->read_only) return;
    char path[PATH_MAX];
    if (!buffer_get_cache_path(b, "marks", path, sizeof(path))) return;
    if (b->num_marks == 0) {
        unlink(path);
        return;
    }
    char tmp_path[PATH_MAX + 16];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) return;

    const char magic[8] = {'E','T','E','M','A','R','K','1'};
    uint32_t cnt = (uint32_t)b->num_marks;
    bool ok = (fwrite(magic, 1, 8, fp) == 8 && fwrite(&cnt, sizeof(cnt), 1, fp) == 1);
    for (size_t i = 0; ok && i < b->num_marks; i++) {
        uint64_t r = (uint64_t)b->marks[i].row;
        uint64_t c = (uint64_t)b->marks[i].col;
        int64_t ts = b->marks[i].created_at;
        ok = (fwrite(&r, sizeof(r), 1, fp) == 1 &&
              fwrite(&c, sizeof(c), 1, fp) == 1 &&
              fwrite(&ts, sizeof(ts), 1, fp) == 1);
    }
    if (fclose(fp) != 0) ok = false;
    if (ok) rename(tmp_path, path);
    else unlink(tmp_path);
}

static void buffer_load_marks(Buffer *b) {
    if (!b || b->read_only) return;
    b->num_marks = 0;
    char path[PATH_MAX];
    if (!buffer_get_cache_path(b, "marks", path, sizeof(path))) return;
    FILE *fp = fopen(path, "rb");
    if (!fp) return;

    char magic[8];
    uint32_t cnt = 0;
    if (fread(magic, 1, 8, fp) != 8 || memcmp(magic, "ETEMARK1", 8) != 0 ||
        fread(&cnt, sizeof(cnt), 1, fp) != 1 || cnt > 100000U) {
        fclose(fp);
        return;
    }
    if (cnt > b->cap_marks) {
        size_t ncap = cnt + 16;
        Mark *nm = realloc(b->marks, ncap * sizeof(Mark));
        if (!nm) {
            fclose(fp);
            return;
        }
        b->marks = nm;
        b->cap_marks = ncap;
    }
    for (uint32_t i = 0; i < cnt; i++) {
        uint64_t r = 0, c = 0;
        int64_t ts = 0;
        if (fread(&r, sizeof(r), 1, fp) != 1 ||
            fread(&c, sizeof(c), 1, fp) != 1 ||
            fread(&ts, sizeof(ts), 1, fp) != 1) {
            b->num_marks = 0;
            fclose(fp);
            return;
        }
        b->marks[b->num_marks].row = (size_t)r;
        b->marks[b->num_marks].col = (size_t)c;
        b->marks[b->num_marks].created_at = ts;
        b->num_marks++;
    }
    fclose(fp);
}

static void buffer_add_mark(Buffer *b, size_t row, size_t col) {
    if (!b) return;
    if (b->num_marks == b->cap_marks) {
        size_t ncap = b->cap_marks ? b->cap_marks * 2 : 16;
        Mark *nm = realloc(b->marks, ncap * sizeof(Mark));
        if (!nm) die("realloc");
        b->marks = nm;
        b->cap_marks = ncap;
    }
    b->marks[b->num_marks].row = row;
    b->marks[b->num_marks].col = col;
    b->marks[b->num_marks].created_at = (int64_t)time(NULL);
    b->num_marks++;
    buffer_save_marks(b);
    set_status(false, "Mark saved at line %zu", row + 1);
}

static void buffer_delete_mark(Buffer *b, size_t idx) {
    if (!b || idx >= b->num_marks) return;
    memmove(&b->marks[idx], &b->marks[idx + 1], (b->num_marks - idx - 1) * sizeof(Mark));
    b->num_marks--;
    buffer_save_marks(b);
}

static void buffer_clear_marks(Buffer *b) {
    if (!b) return;
    b->num_marks = 0;
    buffer_save_marks(b);
}

static bool undo_write_state(FILE *fp, const UndoState *st) {
    uint64_t r = (uint64_t)st->row;
    uint64_t c = (uint64_t)st->col;
    uint8_t d = st->dirty ? 1 : 0;
    uint32_t nl = (uint32_t)st->num_lines;
    if (fwrite(&r, sizeof(r), 1, fp) != 1 ||
        fwrite(&c, sizeof(c), 1, fp) != 1 ||
        fwrite(&d, sizeof(d), 1, fp) != 1 ||
        fwrite(&nl, sizeof(nl), 1, fp) != 1) {
        return false;
    }
    for (size_t i = 0; i < st->num_lines; i++) {
        uint32_t len = (uint32_t)st->lines[i].len;
        if (fwrite(&len, sizeof(len), 1, fp) != 1) return false;
        if (len > 0 && fwrite(st->blob + st->lines[i].off, 1, len, fp) != len) return false;
    }
    return true;
}

static bool undo_read_state(FILE *fp, UndoState *st, uint64_t disk_hash) {
    memset(st, 0, sizeof(*st));
    uint64_t r = 0, c = 0;
    uint8_t d = 0;
    uint32_t nl = 0;
    if (fread(&r, sizeof(r), 1, fp) != 1 ||
        fread(&c, sizeof(c), 1, fp) != 1 ||
        fread(&d, sizeof(d), 1, fp) != 1 ||
        fread(&nl, sizeof(nl), 1, fp) != 1) {
        return false;
    }
    if (nl == 0 || nl > 10000000U) return false;
    st->lines = calloc((size_t)nl, sizeof(UndoLine));
    if (!st->lines) return false;
    st->num_lines = nl;
    size_t blob_cap = (size_t)nl * 32;
    st->blob = malloc(blob_cap);
    if (!st->blob) {
        undo_state_free(st);
        return false;
    }
    size_t off = 0;
    for (uint32_t i = 0; i < nl; i++) {
        uint32_t len = 0;
        if (fread(&len, sizeof(len), 1, fp) != 1 || len > 100000000U) {
            undo_state_free(st);
            return false;
        }
        if (off + (size_t)len + 1 > blob_cap) {
            size_t nc = blob_cap * 2;
            while (nc < off + (size_t)len + 1) nc *= 2;
            char *nb = realloc(st->blob, nc);
            if (!nb) {
                undo_state_free(st);
                return false;
            }
            st->blob = nb;
            blob_cap = nc;
        }
        st->lines[i].off = off;
        st->lines[i].len = len;
        if (len > 0 && fread(st->blob + off, 1, len, fp) != len) {
            undo_state_free(st);
            return false;
        }
        st->blob[off + len] = '\0';
        off += (size_t)len + 1;
    }
    st->blob_len = off;
    if (off > 0 && off < blob_cap) {
        char *shrunk = realloc(st->blob, off);
        if (shrunk) st->blob = shrunk;
    }
    st->row = (size_t)r;
    st->col = (size_t)c;
    st->dirty = (hash_undo_state(st) != disk_hash);
    return true;
}

static void buffer_save_undo(const Buffer *b) {
    if (!b || b->read_only || b->dirty) return;
    char path[PATH_MAX];
    if (!buffer_get_undo_path(b, path, sizeof(path))) return;

    if (b->undo_top == 0 && b->redo_top == 0) {
        unlink(path);
        return;
    }

    char tmp_path[PATH_MAX + 16];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) return;

    const char magic[8] = {'E','T','E','U','N','D','O','1'};
    uint64_t fhash = hash_lines(b->lines, b->num_lines);
    uint32_t utop = (uint32_t)b->undo_top;
    uint32_t rtop = (uint32_t)b->redo_top;

    bool ok = (fwrite(magic, 1, 8, fp) == 8 &&
               fwrite(&fhash, sizeof(fhash), 1, fp) == 1 &&
               fwrite(&utop, sizeof(utop), 1, fp) == 1 &&
               fwrite(&rtop, sizeof(rtop), 1, fp) == 1);
    for (size_t i = 0; ok && i < b->undo_top; i++) {
        ok = undo_write_state(fp, &b->undo_stack[i]);
    }
    for (size_t i = 0; ok && i < b->redo_top; i++) {
        ok = undo_write_state(fp, &b->redo_stack[i]);
    }
    if (fclose(fp) != 0) ok = false;
    if (ok) rename(tmp_path, path);
    else unlink(tmp_path);
}

static void buffer_load_undo(Buffer *b) {
    if (!b || b->read_only) return;
    char path[PATH_MAX];
    if (!buffer_get_undo_path(b, path, sizeof(path))) return;
    FILE *fp = fopen(path, "rb");
    if (!fp) return;

    char magic[8];
    uint64_t fhash = 0;
    uint32_t utop = 0, rtop = 0;
    if (fread(magic, 1, 8, fp) != 8 || memcmp(magic, "ETEUNDO1", 8) != 0 ||
        fread(&fhash, sizeof(fhash), 1, fp) != 1 ||
        fread(&utop, sizeof(utop), 1, fp) != 1 ||
        fread(&rtop, sizeof(rtop), 1, fp) != 1) {
        fclose(fp);
        return;
    }

    uint64_t cur_hash = hash_lines(b->lines, b->num_lines);
    if (fhash != cur_hash || utop > MAX_UNDO || rtop > MAX_UNDO) {
        fclose(fp);
        return;
    }

    for (size_t i = 0; i < b->undo_top; i++) undo_state_free(&b->undo_stack[i]);
    b->undo_top = 0;
    undo_clear_redo(b);

    for (uint32_t i = 0; i < utop; i++) {
        if (!undo_read_state(fp, &b->undo_stack[b->undo_top], cur_hash)) {
            for (size_t j = 0; j < b->undo_top; j++) undo_state_free(&b->undo_stack[j]);
            b->undo_top = 0;
            fclose(fp);
            return;
        }
        b->undo_top++;
    }
    for (uint32_t i = 0; i < rtop; i++) {
        if (!undo_read_state(fp, &b->redo_stack[b->redo_top], cur_hash)) {
            for (size_t j = 0; j < b->undo_top; j++) undo_state_free(&b->undo_stack[j]);
            b->undo_top = 0;
            undo_clear_redo(b);
            fclose(fp);
            return;
        }
        b->redo_top++;
    }
    fclose(fp);
}

static void get_file_dir(const char *filename, char *out, size_t cap) {
    out[0] = '\0';
    if (filename && filename[0]) {
        char tmp[PATH_MAX * 2];
        char abs_p[PATH_MAX];
        if (realpath(filename, abs_p)) {
            snprintf(tmp, sizeof(tmp), "%s", abs_p);
        } else if (filename[0] == '/') {
            snprintf(tmp, sizeof(tmp), "%s", filename);
        } else {
            char cwd[PATH_MAX];
            if (getcwd(cwd, sizeof(cwd))) {
                snprintf(tmp, sizeof(tmp), "%s/%s", cwd, filename);
            } else {
                snprintf(tmp, sizeof(tmp), "%s", filename);
            }
        }
        char *slash = strrchr(tmp, '/');
        if (slash) {
            if (slash == tmp) snprintf(out, cap, "/");
            else {
                *slash = '\0';
                snprintf(out, cap, "%.*s", (int)(cap - 1), tmp);
            }
            return;
        }
    }
    if (!getcwd(out, cap)) snprintf(out, cap, ".");
}

static void buffer_init_git_head(Buffer *b) {
    b->git_branch[0] = '\0';
    b->git_in_repo = false;
    if (b->git_head_tmp[0]) {
        unlink(b->git_head_tmp);
        b->git_head_tmp[0] = '\0';
    }
    if (!b->filename || !b->filename[0]) return;

    char dir[PATH_MAX];
    get_file_dir(b->filename, dir, sizeof(dir));
    char cmd[PATH_MAX * 3];
    snprintf(cmd, sizeof(cmd), "git -C '%s' rev-parse --abbrev-ref HEAD 2>/dev/null", dir);
    FILE *fp = popen(cmd, "r");
    if (fp) {
        if (fgets(b->git_branch, sizeof(b->git_branch), fp)) {
            size_t bl = strlen(b->git_branch);
            while (bl > 0 && (b->git_branch[bl - 1] == '\n' || b->git_branch[bl - 1] == '\r')) {
                b->git_branch[--bl] = '\0';
            }
        }
        pclose(fp);
    }
    if (!b->git_branch[0]) return;

    char abs_file[PATH_MAX];
    if (!realpath(b->filename, abs_file)) return;
    snprintf(cmd, sizeof(cmd), "git -C '%s' ls-files --full-name -- '%s' 2>/dev/null", dir, abs_file);
    char rel_path[PATH_MAX] = {0};
    fp = popen(cmd, "r");
    if (fp) {
        if (fgets(rel_path, sizeof(rel_path), fp)) {
            size_t rl = strlen(rel_path);
            while (rl > 0 && (rel_path[rl - 1] == '\n' || rel_path[rl - 1] == '\r')) {
                rel_path[--rl] = '\0';
            }
        }
        pclose(fp);
    }
    if (!rel_path[0]) return;

    snprintf(b->git_head_tmp, sizeof(b->git_head_tmp), "/tmp/ete_head_%d_%p.tmp", (int)getpid(), (void *)b);
    snprintf(cmd, sizeof(cmd), "git -C '%s' show HEAD:'%s' > '%s' 2>/dev/null", dir, rel_path, b->git_head_tmp);
    if (system(cmd) == 0) {
        b->git_in_repo = true;
    } else {
        unlink(b->git_head_tmp);
        b->git_head_tmp[0] = '\0';
    }
}

static void buffer_update_git(Buffer *b) {
    if (b->num_lines > b->git_marks_cap) {
        size_t ncap = b->num_lines + 64;
        char *nm = realloc(b->git_marks, ncap);
        if (!nm) return;
        b->git_marks = nm;
        b->git_marks_cap = ncap;
    }
    if (b->git_marks) memset(b->git_marks, 0, b->git_marks_cap);
    b->git_seq = b->edit_seq;

    if (!b->git_in_repo || !b->git_head_tmp[0]) return;

    char cur_tmp[128];
    snprintf(cur_tmp, sizeof(cur_tmp), "/tmp/ete_cur_%d.tmp", (int)getpid());
    FILE *cfp = fopen(cur_tmp, "wb");
    if (!cfp) return;
    for (size_t i = 0; i < b->num_lines; i++) {
        if (b->lines[i].len > 0) fwrite(b->lines[i].data, 1, b->lines[i].len, cfp);
        fputc('\n', cfp);
    }
    fclose(cfp);

    char cmd[512];
    snprintf(cmd, sizeof(cmd), "diff -U0 '%s' '%s' 2>/dev/null", b->git_head_tmp, cur_tmp);
    FILE *fp = popen(cmd, "r");
    if (fp) {
        char line[512];
        while (fgets(line, sizeof(line), fp)) {
            if (strncmp(line, "@@ ", 3) == 0) {
                long old_s = 0, old_c = 1, new_s = 0, new_c = 1;
                const char *minus = strchr(line, '-');
                const char *plus = strchr(line, '+');
                if (minus && plus) {
                    if (sscanf(minus, "-%ld,%ld", &old_s, &old_c) < 2) {
                        sscanf(minus, "-%ld", &old_s);
                        old_c = 1;
                    }
                    if (sscanf(plus, "+%ld,%ld", &new_s, &new_c) < 2) {
                        sscanf(plus, "+%ld", &new_s);
                        new_c = 1;
                    }
                    if (old_c == 0 && new_c > 0) {
                        for (long k = 0; k < new_c; k++) {
                            long idx = new_s - 1 + k;
                            if (idx >= 0 && (size_t)idx < b->num_lines) b->git_marks[idx] = '+';
                        }
                    } else if (old_c > 0 && new_c == 0) {
                        long idx = (new_s > 0) ? (new_s - 1) : 0;
                        if (idx >= 0 && (size_t)idx < b->num_lines) b->git_marks[idx] = '-';
                    } else if (old_c > 0 && new_c > 0) {
                        for (long k = 0; k < new_c; k++) {
                            long idx = new_s - 1 + k;
                            if (idx >= 0 && (size_t)idx < b->num_lines) b->git_marks[idx] = '~';
                        }
                    }
                }
            }
        }
        pclose(fp);
    }
    unlink(cur_tmp);
}

static bool is_unsupported_binary_file(const char *filename) {
    if (!filename || !filename[0]) return false;
    const char *dot = strrchr(filename, '.');
    if (dot) {
        static const char *exts[] = {
            ".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".ico", ".tiff",
            ".pdf", ".zip", ".tar", ".gz", ".bz2", ".xz", ".7z", ".rar",
            ".o", ".a", ".so", ".dylib", ".dll", ".exe", ".bin", ".elf",
            ".class", ".pyc", ".mp3", ".mp4", ".mkv", ".avi", ".wav",
            ".flac", ".ogg", ".ttf", ".otf", ".woff", ".woff2", ".db", ".sqlite",
            NULL
        };
        for (int i = 0; exts[i]; i++) {
            if (strcasecmp(dot, exts[i]) == 0) return true;
        }
    }
    FILE *fp = fopen(filename, "rb");
    if (!fp) return false;
    unsigned char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf), fp);
    fclose(fp);
    if (n == 0) return false;
    size_t ctrl = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = buf[i];
        if (c == 0) return true;
        if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r') || c == 0x7f) {
            ctrl++;
        }
    }
    return (ctrl * 100 / n) > 15;
}

static void buffer_load_file(Buffer *b, const char *filename) {
    free(b->filename);
    b->filename = strdup(filename);
    b->read_only = false;
    if (is_unsupported_binary_file(filename)) {
        for (size_t i = 0; i < b->num_lines; i++) free(b->lines[i].data);
        b->num_lines = 0;
        char msg[PATH_MAX + 64];
        snprintf(msg, sizeof(msg), "[Unsupported binary file: %s]", filename);
        buffer_insert_line(b, 0, msg, strlen(msg));
        for (size_t i = 0; i < b->undo_top; i++) undo_state_free(&b->undo_stack[i]);
        b->undo_top = 0;
        undo_clear_redo(b);
        b->dirty = false;
        b->read_only = true;
        set_status(true, "Unsupported binary file: %s", filename);
        return;
    }
    FILE *fp = fopen(filename, "rb");
    if (!fp) {
        if (errno == ENOENT) {
            set_status(false, "\"%s\" [New File]", filename);
            b->dirty = false;
            return;
        }
        set_status(true, "Cannot open \"%s\": %s", filename, strerror(errno));
        return;
    }

    for (size_t i = 0; i < b->num_lines; i++) free(b->lines[i].data);
    b->num_lines = 0;

    char *line = NULL;
    size_t linecap = 0;
    ssize_t linelen;
    while ((linelen = getline(&line, &linecap, fp)) != -1) {
        while (linelen > 0 && (line[linelen - 1] == '\n' || line[linelen - 1] == '\r')) {
            linelen--;
        }
        buffer_insert_line(b, b->num_lines, line, (size_t)linelen);
    }
    free(line);
    fclose(fp);

    if (b->num_lines == 0) {
        buffer_insert_line(b, 0, "", 0);
    }
    for (size_t i = 0; i < b->undo_top; i++) undo_state_free(&b->undo_stack[i]);
    b->undo_top = 0;
    undo_clear_redo(b);
    b->dirty = false;
    buffer_load_undo(b);
    buffer_load_marks(b);
    buffer_init_git_head(b);
    buffer_update_git(b);
    set_status(false, "\"%s\" %zuL", filename, b->num_lines);
}

static bool buffer_save_file(Buffer *b, const char *filename) {
    if (b->read_only && (!filename || !filename[0])) {
        set_status(true, "Read-only binary placeholder; cannot overwrite");
        return false;
    }
    if (filename && filename[0]) {
        free(b->filename);
        b->filename = strdup(filename);
    }
    if (!b->filename || !b->filename[0]) {
        set_status(true, "E32: No file name");
        return false;
    }
    FILE *fp = fopen(b->filename, "wb");
    if (!fp) {
        set_status(true, "E212: Can't open \"%s\" for writing: %s", b->filename, strerror(errno));
        return false;
    }
    size_t total_bytes = 0;
    for (size_t i = 0; i < b->num_lines; i++) {
        if (b->lines[i].len > 0) {
            fwrite(b->lines[i].data, 1, b->lines[i].len, fp);
            total_bytes += b->lines[i].len;
        }
        fputc('\n', fp);
        total_bytes++;
    }
    if (fclose(fp) != 0) {
        set_status(true, "Write error on \"%s\"", b->filename);
        return false;
    }
    b->dirty = false;
    buffer_save_undo(b);
    buffer_save_marks(b);
    buffer_init_git_head(b);
    buffer_update_git(b);
    set_status(false, "\"%s\" %zuL, %zuB written", b->filename, b->num_lines, total_bytes);
    return true;
}

static WinNode *win_create_leaf(Buffer *buf) {
    WinNode *w = calloc(1, sizeof(WinNode));
    if (!w) die("calloc");
    w->type = SPLIT_LEAF;
    w->buf = buf;
    return w;
}

static void win_compute_layout(WinNode *node, int top, int left, int height, int width) {
    if (!node) return;
    node->top = top;
    node->left = left;
    node->height = height;
    node->width = width;
    if (node->type == SPLIT_LEAF) return;

    if (node->type == SPLIT_H) {
        int h1 = height / 2;
        int h2 = height - h1;
        if (h1 < 2) h1 = 2;
        if (h2 < 2) h2 = 2;
        win_compute_layout(node->first, top, left, h1, width);
        win_compute_layout(node->second, top + h1, left, h2, width);
    } else if (node->type == SPLIT_V) {
        int w1 = (width - 1) / 2;
        int w2 = width - 1 - w1;
        if (w1 < 4) w1 = 4;
        if (w2 < 4) w2 = 4;
        win_compute_layout(node->first, top, left, height, w1);
        win_compute_layout(node->second, top, left + w1 + 1, height, w2);
    }
}

static void win_collect_leaves(WinNode *node, WinNode **out, size_t *count, size_t max_out) {
    if (!node || *count >= max_out) return;
    if (node->type == SPLIT_LEAF) {
        out[(*count)++] = node;
    } else {
        win_collect_leaves(node->first, out, count, max_out);
        win_collect_leaves(node->second, out, count, max_out);
    }
}

static WinNode *win_first_leaf(WinNode *node) {
    while (node && node->type != SPLIT_LEAF) {
        node = node->first;
    }
    return node;
}

static void resolve_path_from_cur_file(const char *raw_path, char *out, size_t cap) {
    if (!out || cap == 0) return;
    if (raw_path && raw_path[0] == '~' && (raw_path[1] == '/' || raw_path[1] == '\0')) {
        const char *home = getenv("HOME");
        if (home && home[0]) snprintf(out, cap, "%s%s", home, raw_path + 1);
        else snprintf(out, cap, "%s", raw_path);
        return;
    }
    if (raw_path && raw_path[0] == '/') {
        snprintf(out, cap, "%s", raw_path);
        return;
    }
    char base_dir[PATH_MAX];
    base_dir[0] = '\0';
    if (E.cur_win && E.cur_win->buf && E.cur_win->buf->filename && E.cur_win->buf->filename[0]) {
        const char *fn = E.cur_win->buf->filename;
        const char *sl = strrchr(fn, '/');
        if (sl) {
            if (sl == fn) {
                snprintf(base_dir, sizeof(base_dir), "/");
            } else {
                size_t dlen = (size_t)(sl - fn);
                if (dlen >= sizeof(base_dir)) dlen = sizeof(base_dir) - 1;
                memcpy(base_dir, fn, dlen);
                base_dir[dlen] = '\0';
            }
        }
    }
    if (!base_dir[0]) {
        if (!raw_path || !raw_path[0]) snprintf(out, cap, ".");
        else snprintf(out, cap, "%s", raw_path);
        return;
    }
    if (!raw_path || !raw_path[0]) {
        snprintf(out, cap, "%s", base_dir);
    } else if (strcmp(base_dir, "/") == 0) {
        snprintf(out, cap, "/%s", raw_path);
    } else {
        snprintf(out, cap, "%s/%s", base_dir, raw_path);
    }
}

static void lsp_ensure_for_buffer(Buffer *b);
static void win_split(SplitType st, const char *filename) {
    WinNode *target = E.cur_win;
    Buffer *nbuf = target->buf;
    if (filename && filename[0]) {
        char rpath[PATH_MAX];
        resolve_path_from_cur_file(filename, rpath, sizeof(rpath));
        char rp[PATH_MAX];
        const char *loadp = realpath(rpath, rp) ? rp : rpath;
        nbuf = buffer_create();
        buffer_load_file(nbuf, loadp);
    }
    WinNode *w1 = win_create_leaf(target->buf);
    w1->row = target->row;
    w1->col = target->col;
    w1->pref_col = target->pref_col;
    w1->row_off = target->row_off;
    w1->col_off = target->col_off;

    WinNode *w2 = win_create_leaf(nbuf);
    if (!filename || !filename[0]) {
        w2->row = target->row;
        w2->col = target->col;
        w2->pref_col = target->pref_col;
        w2->row_off = target->row_off;
        w2->col_off = target->col_off;
    }

    target->type = st;
    target->buf = NULL;
    target->first = w1;
    target->second = w2;
    w1->parent = target;
    w2->parent = target;
    E.cur_win = w2;
    if (filename && filename[0]) lsp_ensure_for_buffer(nbuf);
}

static void tab_switch(int idx) {
    if (idx < 0 || idx >= E.num_tabs || idx == E.cur_tab) return;
    if (E.cur_tab >= 0 && E.cur_tab < E.num_tabs) {
        E.tabs[E.cur_tab].root = E.root;
        E.tabs[E.cur_tab].cur_win = E.cur_win;
    }
    E.cur_tab = idx;
    E.root = E.tabs[idx].root;
    E.cur_win = E.tabs[idx].cur_win;
    if (E.cur_win && E.cur_win->buf) lsp_ensure_for_buffer(E.cur_win->buf);
}

static void tab_create(void) {
    if (E.num_tabs >= MAX_TABS) {
        set_status(true, "Max tabs reached");
        return;
    }
    if (E.cur_tab >= 0 && E.cur_tab < E.num_tabs) {
        E.tabs[E.cur_tab].root = E.root;
        E.tabs[E.cur_tab].cur_win = E.cur_win;
    }
    WinNode *cur = E.cur_win;
    Buffer *nb = (cur && cur->buf) ? cur->buf : buffer_create();
    WinNode *nw = win_create_leaf(nb);
    if (cur) {
        nw->row = cur->row;
        nw->col = cur->col;
        nw->pref_col = cur->pref_col;
        nw->row_off = cur->row_off;
        nw->col_off = cur->col_off;
        nw->sub_row_off = cur->sub_row_off;
    }
    int idx = E.num_tabs++;
    E.tabs[idx].root = nw;
    E.tabs[idx].cur_win = nw;
    E.cur_tab = idx;
    E.root = nw;
    E.cur_win = nw;
}

static void tab_next(void) {
    if (E.num_tabs > 1) tab_switch((E.cur_tab + 1) % E.num_tabs);
}

static void tab_prev(void) {
    if (E.num_tabs > 1) tab_switch((E.cur_tab + E.num_tabs - 1) % E.num_tabs);
}

static void render_tabline(ABuf *ab, int ed_left, int ed_cols) {
    if (E.num_tabs <= 1 || ed_cols < 4) return;
    ab_printf(ab, "\x1b[1;%dH", ed_left + 1);
    int used = 0;
    for (int i = 0; i < E.num_tabs && used < ed_cols; i++) {
        WinNode *tw = (i == E.cur_tab) ? E.cur_win : E.tabs[i].cur_win;
        const char *fname = (tw && tw->buf && tw->buf->filename && tw->buf->filename[0]) ? tw->buf->filename : "[No Name]";
        const char *sl = strrchr(fname, '/');
        const char *base = sl ? sl + 1 : fname;
        bool dirty = (tw && tw->buf && tw->buf->dirty);
        char lbl[96];
        snprintf(lbl, sizeof(lbl), " %d:%s%s ", i + 1, base, dirty ? "+" : "");
        int llen = (int)strlen(lbl);
        if (used + llen > ed_cols) llen = ed_cols - used;
        if (llen <= 0) break;
        if (i == E.cur_tab) ab_str(ab, "\x1b[48;5;212;38;5;232;1m");
        else ab_str(ab, "\x1b[48;5;236;38;5;250m");
        ab_append(ab, lbl, (size_t)llen);
        used += llen;
    }
    ab_str(ab, "\x1b[48;5;235m");
    for (int k = used; k < ed_cols; k++) ab_append(ab, " ", 1);
    ab_str(ab, "\x1b[0m");
}

static void win_close_current(bool force) {
    if (E.cur_win == E.root) {
        if (!force && E.cur_win->buf->dirty) {
            set_status(true, "E37: No write since last change (add ! to override)");
            return;
        }
        if (E.num_tabs > 1) {
            free(E.root);
            for (int i = E.cur_tab; i + 1 < E.num_tabs; i++) {
                E.tabs[i] = E.tabs[i + 1];
            }
            E.num_tabs--;
            if (E.cur_tab >= E.num_tabs) E.cur_tab = E.num_tabs - 1;
            E.root = E.tabs[E.cur_tab].root;
            E.cur_win = E.tabs[E.cur_tab].cur_win;
            gc_unused_buffers();
            if (E.cur_win && E.cur_win->buf) lsp_ensure_for_buffer(E.cur_win->buf);
            return;
        }
        E.should_quit = true;
        return;
    }
    WinNode *parent = E.cur_win->parent;
    WinNode *sibling = (parent->first == E.cur_win) ? parent->second : parent->first;
    WinNode *grandparent = parent->parent;

    sibling->parent = grandparent;
    if (!grandparent) {
        E.root = sibling;
    } else if (grandparent->first == parent) {
        grandparent->first = sibling;
    } else {
        grandparent->second = sibling;
    }

    free(E.cur_win);
    free(parent);
    E.cur_win = win_first_leaf(sibling);
}

static void win_cycle_next(void) {
    WinNode *leaves[64];
    size_t count = 0;
    win_collect_leaves(E.root, leaves, &count, 64);
    for (size_t i = 0; i < count; i++) {
        if (leaves[i] == E.cur_win) {
            E.cur_win = leaves[(i + 1) % count];
            return;
        }
    }
}

static void win_move_dir(char dir) {
    WinNode *leaves[64];
    size_t count = 0;
    win_collect_leaves(E.root, leaves, &count, 64);
    if (count <= 1) return;

    WinNode *cur = E.cur_win;
    int cx = cur->left + cur->width / 2;
    int cy = cur->top + cur->height / 2;
    WinNode *best = NULL;
    int best_dist = 1000000;

    for (size_t i = 0; i < count; i++) {
        WinNode *w = leaves[i];
        if (w == cur) continue;
        int wx = w->left + w->width / 2;
        int wy = w->top + w->height / 2;
        bool ok = false;
        if (dir == 'h' && w->left + w->width <= cur->left) ok = true;
        if (dir == 'l' && w->left >= cur->left + cur->width) ok = true;
        if (dir == 'k' && w->top + w->height <= cur->top) ok = true;
        if (dir == 'j' && w->top >= cur->top + cur->height) ok = true;
        if (ok) {
            int d = abs(wx - cx) + abs(wy - cy);
            if (d < best_dist) {
                best_dist = d;
                best = w;
            }
        }
    }
    if (best) E.cur_win = best;
}

static size_t max_col_for_mode(const Line *l, EditorMode mode) {
    if (l->len == 0) return 0;
    if (mode == MODE_INSERT) return l->len;
    return utf8_prev(l->data, l->len);
}

static void clamp_cursor(WinNode *w, EditorMode mode) {
    Buffer *b = w->buf;
    if (w->row >= b->num_lines) w->row = b->num_lines - 1;
    Line *l = &b->lines[w->row];
    size_t mc = max_col_for_mode(l, mode);
    if (w->col > mc) w->col = mc;

    if (w->col > 0 && w->col < l->len && (((unsigned char)l->data[w->col] & 0xC0) == 0x80)) {
        w->col = utf8_prev(l->data, w->col);
    }
}

static void move_left(WinNode *w, EditorMode mode) {
    if (w->col > 0) {
        w->col = utf8_prev(w->buf->lines[w->row].data, w->col);
    } else if (w->row > 0) {
        w->row--;
        w->col = max_col_for_mode(&w->buf->lines[w->row], mode);
    }
    w->pref_col = w->col;
}

static void move_right(WinNode *w, EditorMode mode) {
    Line *l = &w->buf->lines[w->row];
    size_t mc = max_col_for_mode(l, mode);
    if (w->col < mc) {
        w->col = utf8_next(l->data, l->len, w->col);
        if (w->col > mc) w->col = mc;
    } else if (w->row + 1 < w->buf->num_lines) {
        w->row++;
        w->col = 0;
    }
    w->pref_col = w->col;
}

static void move_up(WinNode *w, EditorMode mode) {
    if (w->row > 0) {
        w->row--;
        w->col = w->pref_col;
        clamp_cursor(w, mode);
    }
}

static void move_down(WinNode *w, EditorMode mode) {
    if (w->row + 1 < w->buf->num_lines) {
        w->row++;
        w->col = w->pref_col;
        clamp_cursor(w, mode);
    }
}

static void move_word_forward(WinNode *w, bool big_word, bool for_op) {
    Buffer *b = w->buf;
    size_t r = w->row;
    size_t c = w->col;
    Line *l = &b->lines[r];

    if (c < l->len) {
        if (isspace((unsigned char)l->data[c])) {
            while (c < l->len && isspace((unsigned char)l->data[c])) {
                c = utf8_next(l->data, l->len, c);
            }
        } else {
            bool first_is_word = is_word_char((unsigned char)l->data[c]);
            while (c < l->len) {
                unsigned char ch = (unsigned char)l->data[c];
                if (isspace(ch)) break;
                if (!big_word && is_word_char(ch) != first_is_word) break;
                c = utf8_next(l->data, l->len, c);
            }
            while (c < l->len && isspace((unsigned char)l->data[c])) {
                c = utf8_next(l->data, l->len, c);
            }
        }
        if (c < l->len) {
            w->row = r;
            w->col = c;
            w->pref_col = c;
            return;
        }
        if (for_op) {
            w->row = r;
            w->col = l->len;
            w->pref_col = l->len;
            return;
        }
    }

    if (r + 1 < b->num_lines) {
        r++;
        c = 0;
        l = &b->lines[r];
        while (c < l->len && isspace((unsigned char)l->data[c])) {
            c = utf8_next(l->data, l->len, c);
        }
        w->row = r;
        w->col = c;
        w->pref_col = c;
    } else {
        w->row = r;
        w->col = max_col_for_mode(l, E.mode);
        w->pref_col = w->col;
    }
}

static void move_word_end(WinNode *w, bool big_word) {
    Buffer *b = w->buf;
    size_t r = w->row;
    size_t c = w->col;
    Line *l = &b->lines[r];

    if (c < l->len) {
        c = utf8_next(l->data, l->len, c);
    }
    if (c >= l->len) {
        if (r + 1 >= b->num_lines) {
            w->col = max_col_for_mode(l, E.mode);
            w->pref_col = w->col;
            return;
        }
        r++;
        c = 0;
        l = &b->lines[r];
    }

    while (1) {
        while (c < l->len && isspace((unsigned char)l->data[c])) {
            c = utf8_next(l->data, l->len, c);
        }
        if (c < l->len) break;
        if (r + 1 >= b->num_lines) {
            w->row = r;
            w->col = max_col_for_mode(l, E.mode);
            w->pref_col = w->col;
            return;
        }
        r++;
        c = 0;
        l = &b->lines[r];
    }

    bool first_is_word = is_word_char((unsigned char)l->data[c]);
    while (1) {
        size_t nc = utf8_next(l->data, l->len, c);
        if (nc >= l->len) break;
        unsigned char ch = (unsigned char)l->data[nc];
        if (isspace(ch)) break;
        if (!big_word && is_word_char(ch) != first_is_word) break;
        c = nc;
    }

    w->row = r;
    w->col = c;
    w->pref_col = c;
}

static void move_word_back(WinNode *w, bool big_word) {
    Buffer *b = w->buf;
    size_t r = w->row;
    size_t c = w->col;
    Line *l = &b->lines[r];

    if (c > 0) {
        c = utf8_prev(l->data, c);
    } else {
        if (r == 0) {
            w->pref_col = 0;
            return;
        }
        r--;
        l = &b->lines[r];
        c = (l->len > 0) ? utf8_prev(l->data, l->len) : 0;
    }

    while (1) {
        while (l->len > 0 && isspace((unsigned char)l->data[c])) {
            if (c == 0) break;
            c = utf8_prev(l->data, c);
        }
        if (l->len > 0 && !isspace((unsigned char)l->data[c])) break;
        if (r == 0) {
            w->row = 0;
            w->col = 0;
            w->pref_col = 0;
            return;
        }
        r--;
        l = &b->lines[r];
        c = (l->len > 0) ? utf8_prev(l->data, l->len) : 0;
    }

    bool target_is_word = is_word_char((unsigned char)l->data[c]);
    while (c > 0) {
        size_t pc = utf8_prev(l->data, c);
        unsigned char ch = (unsigned char)l->data[pc];
        if (isspace(ch)) break;
        if (!big_word && is_word_char(ch) != target_is_word) break;
        c = pc;
    }

    w->row = r;
    w->col = c;
    w->pref_col = c;
}

static void move_find_char(WinNode *w, int target, bool forward) {
    Line *l = &w->buf->lines[w->row];
    if (l->len == 0) return;
    if (forward) {
        size_t c = utf8_next(l->data, l->len, w->col);
        while (c < l->len) {
            if ((unsigned char)l->data[c] == (unsigned char)target) {
                w->col = c;
                w->pref_col = c;
                return;
            }
            c = utf8_next(l->data, l->len, c);
        }
    } else {
        size_t c = w->col;
        while (c > 0) {
            c = utf8_prev(l->data, c);
            if ((unsigned char)l->data[c] == (unsigned char)target) {
                w->col = c;
                w->pref_col = c;
                return;
            }
        }
    }
}

static void visual_line_bounds(size_t *start_r, size_t *end_r) {
    if (E.vis_row <= E.cur_win->row) {
        *start_r = E.vis_row;
        *end_r = E.cur_win->row;
    } else {
        *start_r = E.cur_win->row;
        *end_r = E.vis_row;
    }
}

static void visual_char_bounds(size_t *sr, size_t *sc, size_t *er, size_t *ec) {
    size_t r1 = E.vis_row, c1 = E.vis_col;
    size_t r2 = E.cur_win->row, c2 = E.cur_win->col;
    if (r1 < r2 || (r1 == r2 && c1 <= c2)) {
        *sr = r1; *sc = c1; *er = r2; *ec = c2;
    } else {
        *sr = r2; *sc = c2; *er = r1; *ec = c1;
    }
}

static void visual_move_lines(int delta) {
    Buffer *b = E.cur_win->buf;
    size_t sr, er;
    visual_line_bounds(&sr, &er);

    if (delta > 0) {
        if (er + 1 >= b->num_lines) return;
        Line moved = b->lines[er + 1];
        memmove(&b->lines[sr + 1], &b->lines[sr], (er - sr + 1) * sizeof(Line));
        b->lines[sr] = moved;
        E.vis_row++;
        E.cur_win->row++;
        b->dirty = true; b->edit_seq++;
    } else if (delta < 0) {
        if (sr == 0) return;
        Line moved = b->lines[sr - 1];
        memmove(&b->lines[sr - 1], &b->lines[sr], (er - sr + 1) * sizeof(Line));
        b->lines[er] = moved;
        E.vis_row--;
        E.cur_win->row--;
        b->dirty = true; b->edit_seq++;
    }
    clamp_cursor(E.cur_win, E.mode);
}

static bool is_blank_line(const Line *l) {
    for (size_t i = 0; i < l->len; i++) {
        if (!isspace((unsigned char)l->data[i])) return false;
    }
    return true;
}

static void move_paragraph(WinNode *w, bool forward) {
    Buffer *b = w->buf;
    size_t r = w->row;
    if (forward) {
        while (r + 1 < b->num_lines && is_blank_line(&b->lines[r])) r++;
        while (r + 1 < b->num_lines && !is_blank_line(&b->lines[r])) r++;
    } else {
        if (r > 0) r--;
        while (r > 0 && is_blank_line(&b->lines[r])) r--;
        while (r > 0 && !is_blank_line(&b->lines[r - 1])) r--;
        if (r > 0 && is_blank_line(&b->lines[r - 1])) r--;
    }
    w->row = r;
    w->col = 0;
    w->pref_col = 0;
    clamp_cursor(w, E.mode);
}

static void wl_copy_text(const char *data, size_t len) {
    int pfd[2];
    if (pipe(pfd) != 0) return;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return;
    }
    if (pid == 0) {
        close(pfd[1]);
        dup2(pfd[0], STDIN_FILENO);
        close(pfd[0]);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        if (len == 0) {
            execlp("wl-copy", "wl-copy", "--clear", (char *)NULL);
        } else {
            execlp("wl-copy", "wl-copy", (char *)NULL);
        }
        _exit(127);
    }
    close(pfd[0]);
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(pfd[1], data + off, len - off);
        if (w > 0) {
            off += (size_t)w;
        } else if (w < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    close(pfd[1]);
    waitpid(pid, NULL, 0);
}

static char *wl_paste_text(size_t *out_len) {
    *out_len = 0;
    int pfd[2];
    if (pipe(pfd) != 0) return NULL;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return NULL;
    }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        int devnull_in = open("/dev/null", O_RDONLY);
        if (devnull_in >= 0) {
            dup2(devnull_in, STDIN_FILENO);
            close(devnull_in);
        }
        int devnull_err = open("/dev/null", O_WRONLY);
        if (devnull_err >= 0) {
            dup2(devnull_err, STDERR_FILENO);
            close(devnull_err);
        }
        execlp("wl-paste", "wl-paste", "--no-newline", (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    ABuf ab = {0};
    char tmp[4096];
    ssize_t n;
    while ((n = read(pfd[0], tmp, sizeof(tmp))) != 0) {
        if (n > 0) {
            ab_append(&ab, tmp, (size_t)n);
        } else if (errno != EINTR) {
            break;
        }
    }
    close(pfd[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        free(ab.buf);
        return NULL;
    }
    if (!ab.buf) {
        ab.buf = strdup("");
        if (!ab.buf) die("strdup");
    }
    *out_len = ab.len;
    return ab.buf;
}

static void sync_yank_from_clipboard(void) {
    size_t clen = 0;
    char *clip = wl_paste_text(&clen);
    if (!clip) return;

    size_t nlen = 0;
    for (size_t i = 0; i < clen; i++) {
        if (clip[i] == '\r' && i + 1 < clen && clip[i + 1] == '\n') continue;
        clip[nlen++] = clip[i];
    }
    clip[nlen] = '\0';

    if (E.yank_buf && strlen(E.yank_buf) == nlen &&
        (nlen == 0 || memcmp(E.yank_buf, clip, nlen) == 0)) {
        free(clip);
        return;
    }
    free(E.yank_buf);
    E.yank_buf = clip;
    E.yank_is_line = false;
}

static void set_yank(const char *data, size_t len, bool is_line) {
    free(E.yank_buf);
    E.yank_buf = malloc(len + 1);
    if (!E.yank_buf) die("malloc");
    if (len > 0 && data) memcpy(E.yank_buf, data, len);
    E.yank_buf[len] = '\0';
    E.yank_is_line = is_line;
    wl_copy_text(E.yank_buf, len);
}

static void yank_lines_range(Buffer *b, size_t sr, size_t er) {
    if (sr > er) { size_t t = sr; sr = er; er = t; }
    if (er >= b->num_lines) er = b->num_lines - 1;
    ABuf ab = {0};
    for (size_t r = sr; r <= er; r++) {
        if (b->lines[r].len > 0) ab_append(&ab, b->lines[r].data, b->lines[r].len);
        if (r < er) ab_append(&ab, "\n", 1);
    }
    set_yank(ab.buf ? ab.buf : "", ab.len, true);
    free(ab.buf);
}

static void yank_entire_file(Buffer *b) {
    if (!b || b->num_lines == 0) return;
    yank_lines_range(b, 0, b->num_lines - 1);
    set_status(false, "Copied entire file (%zu line%s) to clipboard",
               b->num_lines, b->num_lines == 1 ? "" : "s");
}

static void delete_lines_range(WinNode *w, size_t sr, size_t er) {
    Buffer *b = w->buf;
    if (sr > er) { size_t t = sr; sr = er; er = t; }
    if (er >= b->num_lines) er = b->num_lines - 1;
    for (size_t r = sr; r <= er; r++) {
        buffer_delete_line(b, sr);
    }
    if (sr >= b->num_lines) sr = b->num_lines - 1;
    w->row = sr;
    w->col = 0;
    w->pref_col = 0;
    b->dirty = true; b->edit_seq++;
    clamp_cursor(w, MODE_NORMAL);
}

static void yank_char_range(Buffer *b, size_t sr, size_t sc, size_t er, size_t ec, bool inclusive) {
    ABuf ab = {0};
    if (sr == er) {
        Line *l = &b->lines[sr];
        size_t end = inclusive ? utf8_next(l->data, l->len, ec) : ec;
        if (end > l->len) end = l->len;
        if (end > sc) ab_append(&ab, l->data + sc, end - sc);
    } else {
        Line *first = &b->lines[sr];
        if (sc < first->len) ab_append(&ab, first->data + sc, first->len - sc);
        ab_append(&ab, "\n", 1);
        for (size_t r = sr + 1; r < er; r++) {
            if (b->lines[r].len > 0) ab_append(&ab, b->lines[r].data, b->lines[r].len);
            ab_append(&ab, "\n", 1);
        }
        Line *last = &b->lines[er];
        size_t end = inclusive ? utf8_next(last->data, last->len, ec) : ec;
        if (end > last->len) end = last->len;
        if (end > 0) ab_append(&ab, last->data, end);
    }
    set_yank(ab.buf ? ab.buf : "", ab.len, false);
    free(ab.buf);
}

static void delete_char_range(WinNode *w, size_t sr, size_t sc, size_t er, size_t ec, bool inclusive) {
    Buffer *b = w->buf;
    if (sr == er) {
        Line *l = &b->lines[sr];
        size_t end = inclusive ? utf8_next(l->data, l->len, ec) : ec;
        if (end > l->len) end = l->len;
        if (end > sc) {
            line_delete_range(l, sc, end - sc);
            b->dirty = true; b->edit_seq++;
        }
    } else {
        Line *first = &b->lines[sr];
        Line *last = &b->lines[er];
        size_t tail_start = inclusive ? utf8_next(last->data, last->len, ec) : ec;
        if (tail_start > last->len) tail_start = last->len;
        first->len = sc;
        first->data[sc] = '\0';
        if (tail_start < last->len) {
            line_insert_bytes(first, first->len, last->data + tail_start, last->len - tail_start);
        }
        for (size_t r = sr + 1; r <= er; r++) {
            buffer_delete_line(b, sr + 1);
        }
        b->dirty = true; b->edit_seq++;
    }
    w->row = sr;
    w->col = sc;
    w->pref_col = sc;
    clamp_cursor(w, MODE_NORMAL);
}

static void paste_yank(WinNode *w, bool before, int count) {
    sync_yank_from_clipboard();
    if (!E.yank_buf) return;
    Buffer *b = w->buf;
    if (count < 1) count = 1;

    if (E.yank_is_line) {
        size_t ins_at = before ? w->row : (w->row + 1);
        size_t first_inserted = ins_at;
        for (int rep = 0; rep < count; rep++) {
            const char *p = E.yank_buf;
            while (1) {
                const char *nl = strchr(p, '\n');
                size_t len = nl ? (size_t)(nl - p) : strlen(p);
                buffer_insert_line(b, ins_at, p, len);
                ins_at++;
                if (!nl) break;
                p = nl + 1;
            }
        }
        w->row = first_inserted;
        w->col = 0;
        w->pref_col = 0;
        b->dirty = true; b->edit_seq++;
        clamp_cursor(w, MODE_NORMAL);
    } else {
        Line *l = &b->lines[w->row];
        size_t ins_col = w->col;
        if (!before && l->len > 0 && ins_col < l->len) {
            ins_col = utf8_next(l->data, l->len, ins_col);
        }
        for (int rep = 0; rep < count; rep++) {
            const char *p = E.yank_buf;
            const char *nl = strchr(p, '\n');
            if (!nl) {
                size_t len = strlen(p);
                line_insert_bytes(&b->lines[w->row], ins_col, p, len);
                ins_col += len;
            } else {
                Line *cur = &b->lines[w->row];
                size_t tail_len = cur->len - ins_col;
                char *tail = tail_len ? strdup(cur->data + ins_col) : strdup("");
                cur->len = ins_col;
                cur->data[ins_col] = '\0';
                size_t first_len = (size_t)(nl - p);
                line_insert_bytes(cur, ins_col, p, first_len);
                p = nl + 1;
                size_t cur_r = w->row;
                while ((nl = strchr(p, '\n')) != NULL) {
                    cur_r++;
                    buffer_insert_line(b, cur_r, p, (size_t)(nl - p));
                    p = nl + 1;
                }
                cur_r++;
                size_t last_len = strlen(p);
                buffer_insert_line(b, cur_r, p, last_len);
                ins_col = last_len;
                if (tail_len > 0) {
                    line_insert_bytes(&b->lines[cur_r], last_len, tail, tail_len);
                }
                free(tail);
                w->row = cur_r;
            }
        }
        w->col = (ins_col > 0) ? utf8_prev(b->lines[w->row].data, ins_col) : 0;
        w->pref_col = w->col;
        b->dirty = true; b->edit_seq++;
        clamp_cursor(w, MODE_NORMAL);
    }
}

static void visual_paste_replace(int count) {
    sync_yank_from_clipboard();
    if (!E.yank_buf) {
        E.mode = MODE_NORMAL;
        clamp_cursor(E.cur_win, MODE_NORMAL);
        return;
    }
    WinNode *w = E.cur_win;
    Buffer *b = w->buf;
    if (count < 1) count = 1;
    buffer_push_undo(b, w->row, w->col);

    if (E.mode == MODE_VISUAL_LINE) {
        size_t sr, er;
        visual_line_bounds(&sr, &er);
        if (er >= b->num_lines) er = b->num_lines - 1;
        bool deleted_all = (sr == 0 && er + 1 == b->num_lines);
        for (size_t r = sr; r <= er; r++) {
            buffer_delete_line(b, sr);
        }
        size_t ins_at = deleted_all ? 0 : sr;
        if (ins_at > b->num_lines) ins_at = b->num_lines;
        size_t first_inserted = ins_at;
        for (int rep = 0; rep < count; rep++) {
            const char *p = E.yank_buf;
            while (1) {
                const char *nl = strchr(p, '\n');
                size_t len = nl ? (size_t)(nl - p) : strlen(p);
                buffer_insert_line(b, ins_at, p, len);
                ins_at++;
                if (!nl) break;
                p = nl + 1;
            }
        }
        if (deleted_all && b->num_lines > ins_at) {
            buffer_delete_line(b, ins_at);
        }
        w->row = first_inserted;
        w->col = 0;
        w->pref_col = 0;
        b->dirty = true;
        b->edit_seq++;
        E.mode = MODE_NORMAL;
        clamp_cursor(w, MODE_NORMAL);
    } else if (E.mode == MODE_VISUAL) {
        size_t sr, sc, er, ec;
        visual_char_bounds(&sr, &sc, &er, &ec);
        if (sr == er) {
            Line *l = &b->lines[sr];
            size_t end = utf8_next(l->data, l->len, ec);
            if (end > l->len) end = l->len;
            if (end > sc) {
                line_delete_range(l, sc, end - sc);
            }
        } else {
            Line *first = &b->lines[sr];
            Line *last = &b->lines[er];
            size_t tail_start = utf8_next(last->data, last->len, ec);
            if (tail_start > last->len) tail_start = last->len;
            first->len = sc;
            first->data[sc] = '\0';
            if (tail_start < last->len) {
                line_insert_bytes(first, first->len, last->data + tail_start, last->len - tail_start);
            }
            for (size_t r = sr + 1; r <= er; r++) {
                buffer_delete_line(b, sr + 1);
            }
        }
        w->row = sr;
        size_t ins_col = sc;
        if (ins_col > b->lines[w->row].len) ins_col = b->lines[w->row].len;
        for (int rep = 0; rep < count; rep++) {
            const char *p = E.yank_buf;
            const char *nl = strchr(p, '\n');
            if (!nl) {
                size_t len = strlen(p);
                line_insert_bytes(&b->lines[w->row], ins_col, p, len);
                ins_col += len;
            } else {
                Line *cur = &b->lines[w->row];
                size_t tail_len = cur->len - ins_col;
                char *tail = tail_len ? strdup(cur->data + ins_col) : strdup("");
                cur->len = ins_col;
                cur->data[ins_col] = '\0';
                size_t first_len = (size_t)(nl - p);
                line_insert_bytes(cur, ins_col, p, first_len);
                p = nl + 1;
                size_t cur_r = w->row;
                while ((nl = strchr(p, '\n')) != NULL) {
                    cur_r++;
                    buffer_insert_line(b, cur_r, p, (size_t)(nl - p));
                    p = nl + 1;
                }
                cur_r++;
                size_t last_len = strlen(p);
                buffer_insert_line(b, cur_r, p, last_len);
                ins_col = last_len;
                if (tail_len > 0) {
                    line_insert_bytes(&b->lines[cur_r], last_len, tail, tail_len);
                }
                free(tail);
                w->row = cur_r;
            }
        }
        w->col = (ins_col > 0) ? utf8_prev(b->lines[w->row].data, ins_col) : 0;
        w->pref_col = w->col;
        b->dirty = true;
        b->edit_seq++;
        E.mode = MODE_NORMAL;
        clamp_cursor(w, MODE_NORMAL);
    }
}

static void paste_clipboard_any_mode(void) {
    sync_yank_from_clipboard();
    if (!E.yank_buf || !E.yank_buf[0]) return;

    if (E.mode == MODE_COMMAND || E.mode == MODE_SEARCH) {
        for (const char *p = E.yank_buf; *p && E.cmd_len + 1 < sizeof(E.cmd_buf); p++) {
            if (*p == '\n' || *p == '\r') break;
            E.cmd_buf[E.cmd_len++] = *p;
        }
        E.cmd_buf[E.cmd_len] = '\0';
        return;
    }

    WinNode *w = E.cur_win;
    Buffer *b = w->buf;

    if (E.mode == MODE_INSERT) {
        E.comp_open = false;
        const char *p = E.yank_buf;
        const char *nl = strchr(p, '\n');
        if (!nl) {
            size_t len = strlen(p);
            line_insert_bytes(&b->lines[w->row], w->col, p, len);
            w->col += len;
        } else {
            Line *cur = &b->lines[w->row];
            size_t tail_len = cur->len - w->col;
            char *tail = tail_len ? strdup(cur->data + w->col) : strdup("");
            cur->len = w->col;
            cur->data[w->col] = '\0';
            line_insert_bytes(cur, w->col, p, (size_t)(nl - p));
            p = nl + 1;
            size_t cur_r = w->row;
            while ((nl = strchr(p, '\n')) != NULL) {
                cur_r++;
                buffer_insert_line(b, cur_r, p, (size_t)(nl - p));
                p = nl + 1;
            }
            cur_r++;
            size_t last_len = strlen(p);
            buffer_insert_line(b, cur_r, p, last_len);
            if (tail_len > 0) {
                line_insert_bytes(&b->lines[cur_r], last_len, tail, tail_len);
            }
            free(tail);
            w->row = cur_r;
            w->col = last_len;
        }
        w->pref_col = w->col;
        b->dirty = true;
        b->edit_seq++;
        clamp_cursor(w, MODE_INSERT);
        lsp_did_change(b);
        return;
    }

    if (E.mode == MODE_VISUAL || E.mode == MODE_VISUAL_LINE) {
        clear_pending();
        visual_paste_replace(1);
        return;
    }

    clear_pending();
    buffer_push_undo(b, w->row, w->col);
    paste_yank(w, false, 1);
}

static void visual_yank_selection(void) {
    WinNode *w = E.cur_win;
    Buffer *b = w->buf;
    if (E.mode == MODE_VISUAL_LINE) {
        size_t sr, er;
        visual_line_bounds(&sr, &er);
        yank_lines_range(b, sr, er);
        w->row = sr;
        w->col = 0;
        w->pref_col = 0;
        set_status(false, "%zu line%s yanked", er - sr + 1, (er == sr) ? "" : "s");
    } else if (E.mode == MODE_VISUAL) {
        size_t sr, sc, er, ec;
        visual_char_bounds(&sr, &sc, &er, &ec);
        yank_char_range(b, sr, sc, er, ec, true);
        w->row = sr;
        w->col = sc;
        w->pref_col = sc;
    }
    E.mode = MODE_NORMAL;
    clamp_cursor(w, MODE_NORMAL);
}

static bool toggle_case_at(Line *l, size_t *idx) {
    size_t i = *idx;
    if (i >= l->len) return false;
    unsigned char c0 = (unsigned char)l->data[i];
    bool changed = false;
    if (c0 < 0x80) {
        if (c0 >= 'a' && c0 <= 'z') {
            l->data[i] = (char)(c0 - 32);
            changed = true;
        } else if (c0 >= 'A' && c0 <= 'Z') {
            l->data[i] = (char)(c0 + 32);
            changed = true;
        }
        *idx = i + 1;
        return changed;
    }
    if (i + 1 < l->len) {
        unsigned char c1 = (unsigned char)l->data[i + 1];
        if (c0 == 0xD0 && c1 >= 0x90 && c1 <= 0x9F) {
            l->data[i + 1] = (char)(c1 ^ 0x20);
            changed = true;
        } else if (c0 == 0xD0 && c1 >= 0xB0 && c1 <= 0xBF) {
            l->data[i + 1] = (char)(c1 ^ 0x20);
            changed = true;
        } else if (c0 == 0xD0 && c1 >= 0xA0 && c1 <= 0xAF) {
            l->data[i] = (char)0xD1;
            l->data[i + 1] = (char)(c1 - 0x20);
            changed = true;
        } else if (c0 == 0xD1 && c1 >= 0x80 && c1 <= 0x8F) {
            l->data[i] = (char)0xD0;
            l->data[i + 1] = (char)(c1 + 0x20);
            changed = true;
        } else if (c0 == 0xD0 && c1 == 0x81) {
            l->data[i] = (char)0xD1;
            l->data[i + 1] = (char)0x91;
            changed = true;
        } else if (c0 == 0xD1 && c1 == 0x91) {
            l->data[i] = (char)0xD0;
            l->data[i + 1] = (char)0x81;
            changed = true;
        }
    }
    *idx = utf8_next(l->data, l->len, i);
    return changed;
}

static void visual_toggle_case(void) {
    WinNode *w = E.cur_win;
    Buffer *b = w->buf;
    bool any = false;
    if (E.mode == MODE_VISUAL_LINE) {
        size_t sr, er;
        visual_line_bounds(&sr, &er);
        for (size_t r = sr; r <= er; r++) {
            size_t c = 0;
            while (c < b->lines[r].len) {
                if (toggle_case_at(&b->lines[r], &c)) any = true;
            }
        }
        w->row = sr;
        w->col = 0;
        w->pref_col = 0;
    } else if (E.mode == MODE_VISUAL) {
        size_t sr, sc, er, ec;
        visual_char_bounds(&sr, &sc, &er, &ec);
        for (size_t r = sr; r <= er; r++) {
            Line *l = &b->lines[r];
            if (l->len == 0) continue;
            size_t start_c = (r == sr) ? sc : 0;
            size_t end_c = (r == er) ? ec : (l->len - 1);
            size_t c = start_c;
            while (c < l->len && c <= end_c) {
                if (toggle_case_at(l, &c)) any = true;
            }
        }
        w->row = sr;
        w->col = sc;
        w->pref_col = sc;
    }
    if (any) {
        b->dirty = true;
        b->edit_seq++;
        lsp_did_change(b);
    }
    E.mode = MODE_NORMAL;
    clamp_cursor(w, MODE_NORMAL);
}

static void visual_delete_selection(void) {
    WinNode *w = E.cur_win;
    if (E.mode == MODE_VISUAL_LINE) {
        size_t sr, er;
        visual_line_bounds(&sr, &er);
        delete_lines_range(w, sr, er);
    } else if (E.mode == MODE_VISUAL) {
        size_t sr, sc, er, ec;
        visual_char_bounds(&sr, &sc, &er, &ec);
        delete_char_range(w, sr, sc, er, ec, true);
    }
    E.mode = MODE_NORMAL;
    clamp_cursor(w, MODE_NORMAL);
}

static void insert_char_at_cursor(int c) {
    WinNode *w = E.cur_win;
    Line *l = &w->buf->lines[w->row];
    char ch = (char)c;
    line_insert_bytes(l, w->col, &ch, 1);
    w->col++;
    w->pref_col = w->col;
    w->buf->dirty = true; w->buf->edit_seq++;
}


static size_t compute_base_indent(const Line *l, size_t upto, char *out, size_t cap);
static size_t compute_auto_indent(const Buffer *b, const Line *l, size_t upto, char *out, size_t cap);

static void insert_newline_at_cursor(void) {
    WinNode *w = E.cur_win;
    Buffer *b = w->buf;
    Line *l = &b->lines[w->row];
    char base_ind[256];
    char next_ind[256];
    size_t base_len = compute_base_indent(l, w->col, base_ind, sizeof(base_ind));
    size_t next_len = compute_auto_indent(b, l, w->col, next_ind, sizeof(next_ind));

    size_t prev_end = w->col;
    while (prev_end > 0 && isspace((unsigned char)l->data[prev_end - 1])) prev_end--;
    char open_ch = (prev_end > 0) ? l->data[prev_end - 1] : 0;

    size_t tail_len = l->len - w->col;
    const char *tail_raw = l->data + w->col;
    size_t tail_skip = 0;
    while (tail_skip < tail_len && (tail_raw[tail_skip] == ' ' || tail_raw[tail_skip] == '\t')) tail_skip++;
    char close_ch = (tail_skip < tail_len) ? tail_raw[tail_skip] : 0;
    bool split_pair = ((open_ch == '{' && close_ch == '}') ||
                       (open_ch == '(' && close_ch == ')') ||
                       (open_ch == '[' && close_ch == ']'));

    char *tail = tail_len ? strdup(tail_raw) : strdup("");
    l->len = w->col;
    l->data[l->len] = '\0';

    if (split_pair) {
        buffer_insert_line(b, w->row + 1, next_ind, next_len);
        size_t tlen = strlen(tail);
        ABuf tb = {0};
        if (base_len > 0) ab_append(&tb, base_ind, base_len);
        if (tlen > tail_skip) ab_append(&tb, tail + tail_skip, tlen - tail_skip);
        buffer_insert_line(b, w->row + 2, tb.buf ? tb.buf : "", tb.len);
        free(tb.buf);
    } else {
        ABuf nb = {0};
        if (next_len > 0) ab_append(&nb, next_ind, next_len);
        size_t tlen = strlen(tail);
        if (tlen > 0) ab_append(&nb, tail, tlen);
        buffer_insert_line(b, w->row + 1, nb.buf ? nb.buf : "", nb.len);
        free(nb.buf);
    }
    free(tail);
    w->row++;
    w->col = next_len;
    w->pref_col = next_len;
    b->dirty = true; b->edit_seq++;
}

static void insert_backspace(void) {
    WinNode *w = E.cur_win;
    Buffer *b = w->buf;
    if (w->col > 0) {
        Line *l = &b->lines[w->row];
        size_t prev = utf8_prev(l->data, w->col);
        line_delete_range(l, prev, w->col - prev);
        w->col = prev;
        w->pref_col = prev;
        b->dirty = true; b->edit_seq++;
    } else if (w->row > 0) {
        Line *prev_l = &b->lines[w->row - 1];
        Line *cur_l = &b->lines[w->row];
        size_t new_col = prev_l->len;
        if (cur_l->len > 0) {
            line_insert_bytes(prev_l, prev_l->len, cur_l->data, cur_l->len);
        }
        buffer_delete_line(b, w->row);
        w->row--;
        w->col = new_col;
        w->pref_col = new_col;
        b->dirty = true; b->edit_seq++;
    }
}

static void insert_delete_word_back(void) {
    WinNode *w = E.cur_win;
    Line *l = &w->buf->lines[w->row];
    if (w->col == 0) {
        insert_backspace();
        return;
    }
    size_t end = w->col;
    size_t p = utf8_prev(l->data, end);
    while (p > 0 && isspace((unsigned char)l->data[p])) {
        p = utf8_prev(l->data, p);
    }
    if (!isspace((unsigned char)l->data[p])) {
        bool wc = is_word_char((unsigned char)l->data[p]);
        while (p > 0) {
            size_t pp = utf8_prev(l->data, p);
            unsigned char ch = (unsigned char)l->data[pp];
            if (isspace(ch) || is_word_char(ch) != wc) break;
            p = pp;
        }
    }
    line_delete_range(l, p, end - p);
    w->col = p;
    w->pref_col = p;
    w->buf->dirty = true; w->buf->edit_seq++;
}

static void delete_word_forward(void) {
    WinNode *w = E.cur_win;
    Line *l = &w->buf->lines[w->row];
    if (w->col >= l->len) {
        if (w->row + 1 < w->buf->num_lines) {
            Line *nl = &w->buf->lines[w->row + 1];
            if (nl->len > 0) line_insert_bytes(l, l->len, nl->data, nl->len);
            buffer_delete_line(w->buf, w->row + 1);
            w->buf->dirty = true; w->buf->edit_seq++;
        }
        return;
    }
    size_t start = w->col;
    size_t p = start;
    while (p < l->len && isspace((unsigned char)l->data[p])) {
        p = utf8_next(l->data, l->len, p);
    }
    if (p < l->len) {
        bool wc = is_word_char((unsigned char)l->data[p]);
        while (p < l->len) {
            unsigned char ch = (unsigned char)l->data[p];
            if (isspace(ch) || is_word_char(ch) != wc) break;
            p = utf8_next(l->data, l->len, p);
        }
    }
    line_delete_range(l, start, p - start);
    w->pref_col = w->col;
    w->buf->dirty = true; w->buf->edit_seq++;
}

static bool pat_is_icase(const char *pat) {
    if (!pat) return true;
    size_t len = strlen(pat);
    for (size_t i = 0; i < len; ) {
        uint32_t cp = 0;
        size_t step = utf8_decode_at(pat, len, i, &cp);
        if (cp_is_upper(cp)) return false;
        i += step ? step : 1;
    }
    return true;
}

static bool match_pat_at(const char *line, size_t line_len, size_t pos,
                         const char *pat, bool icase, size_t *out_end) {
    size_t pat_len = strlen(pat);
    size_t p_off = 0;
    while (p_off < pat_len) {
        if (pat[p_off] == '\\' && p_off + 1 < pat_len && pat[p_off + 1] == ',') {
            if (pos >= line_len || line[pos] != ',') return false;
            pos++;
            p_off += 2;
        } else if (pat[p_off] == ',') {
            if (pos >= line_len) return false;
            pos = utf8_next(line, line_len, pos);
            p_off++;
        } else {
            if (pos >= line_len) return false;
            uint32_t lcp = 0, pcp = 0;
            size_t lstep = utf8_decode_at(line, line_len, pos, &lcp);
            size_t pstep = utf8_decode_at(pat, pat_len, p_off, &pcp);
            if (icase) {
                if (cp_tolower(lcp) != cp_tolower(pcp)) return false;
            } else {
                if (lcp != pcp) return false;
            }
            pos += lstep ? lstep : 1;
            p_off += pstep ? pstep : 1;
        }
    }
    *out_end = pos;
    return true;
}

static bool find_in_line(const char *line, size_t start_off, const char *pat,
                         bool icase, size_t *out_start, size_t *out_end) {
    if (!pat || !pat[0]) return false;
    size_t len = strlen(line);
    for (size_t pos = start_off; pos <= len; pos++) {
        size_t end = 0;
        if (match_pat_at(line, len, pos, pat, icase, &end)) {
            *out_start = pos;
            *out_end = end;
            return true;
        }
        if (pos < len && (((unsigned char)line[pos] & 0xC0) == 0x80)) continue;
    }
    return false;
}

static void perform_search(const char *pat, bool forward) {
    if (!pat || !pat[0]) return;
    E.search_hl_active = true;
    WinNode *w = E.cur_win;
    Buffer *b = w->buf;

    size_t start_r = w->row;
    size_t total = b->num_lines;

    if (forward) {
        for (size_t step = 0; step <= total; step++) {
            size_t r = (start_r + step) % total;
            Line *l = &b->lines[r];
            size_t off = (step == 0) ? utf8_next(l->data, l->len, w->col) : 0;
            if (off <= l->len) {
                size_t ms, me;
                if (find_in_line(l->data, off, pat, pat_is_icase(pat), &ms, &me)) {
                    w->row = r;
                    w->col = ms;
                    w->pref_col = ms;
                    if (step > 0 && r < start_r) set_status(false, "Search hit BOTTOM, continuing at TOP");
                    else set_status(false, "/%s", pat);
                    return;
                }
            }
        }
    } else {
        for (size_t step = 0; step <= total; step++) {
            size_t r = (start_r + total - (step % total)) % total;
            Line *l = &b->lines[r];
            size_t limit = (step == 0) ? w->col : l->len;
            size_t off = 0;
            size_t best_s = 0;
            bool found = false;
            size_t ms, me;
            while (off <= limit && find_in_line(l->data, off, pat, pat_is_icase(pat), &ms, &me)) {
                if (ms >= limit) break;
                best_s = ms;
                found = true;
                off = (me > ms) ? me : ms + 1;
            }
            if (found) {
                w->row = r;
                w->col = best_s;
                w->pref_col = best_s;
                if (step > 0 && r > start_r) set_status(false, "Search hit TOP, continuing at BOTTOM");
                else set_status(false, "?%s", pat);
                return;
            }
        }
    }

    set_status(true, "E486: Pattern not found: %s", pat);
}

static bool parse_sub_segment(const char **p, char delim, char *out, size_t out_cap) {
    size_t len = 0;
    const char *s = *p;
    while (*s && *s != delim) {
        if (*s == '\\' && s[1] == delim) {
            if (len + 1 < out_cap) out[len++] = delim;
            s += 2;
        } else {
            if (len + 1 < out_cap) out[len++] = *s;
            s++;
        }
    }
    out[len] = '\0';
    if (*s == delim) {
        *p = s + 1;
        return true;
    }
    *p = s;
    return false;
}

static void execute_substitute(const char *cmd, bool all_lines, bool default_global) {
    if (!cmd[0]) {
        set_status(true, "E471: Argument required");
        return;
    }
    char delim = *cmd++;
    char pat[256] = {0};
    char repl[256] = {0};
    if (!parse_sub_segment(&cmd, delim, pat, sizeof(pat))) {
        set_status(true, "E486: Invalid substitute syntax");
        return;
    }
    parse_sub_segment(&cmd, delim, repl, sizeof(repl));

    bool global = default_global;
    bool icase = pat_is_icase(pat);
    for (const char *f = cmd; *f; f++) {
        if (*f == 'g') global = true;
        else if (*f == 'i') icase = true;
        else if (*f == 'I') icase = false;
    }

    if (!pat[0]) {
        set_status(true, "E35: No previous regular expression");
        return;
    }

    Buffer *b = E.cur_win->buf;
    size_t r_start = all_lines ? 0 : E.cur_win->row;
    size_t r_end = all_lines ? (b->num_lines - 1) : E.cur_win->row;
    bool vis_char = false;
    size_t vis_sc = 0, vis_ec = 0;
    if (E.prev_mode == MODE_VISUAL_LINE) {
        visual_line_bounds(&r_start, &r_end);
        if (r_end >= b->num_lines) r_end = b->num_lines - 1;
    } else if (E.prev_mode == MODE_VISUAL) {
        visual_char_bounds(&r_start, &vis_sc, &r_end, &vis_ec);
        if (r_end >= b->num_lines) r_end = b->num_lines - 1;
        vis_char = true;
    }
    size_t repl_len = strlen(repl);
    int total_subs = 0;
    int total_lines = 0;
    bool has_sub_pos = false;
    bool sub_visible = false;
    size_t sub_row = 0, sub_col = 0;
    WinNode *w = E.cur_win;
    int text_rows = (w->height > 1) ? (w->height - 1) : 1;

    for (size_t r = r_start; r <= r_end; r++) {
        Line *l = &b->lines[r];
        size_t col_min = 0;
        size_t col_max = l->len;
        if (vis_char) {
            if (r == r_start) col_min = vis_sc;
            if (r == r_end) {
                col_max = (vis_ec < l->len) ? utf8_next(l->data, l->len, vis_ec) : l->len;
            }
        }
        size_t off = 0;
        int line_subs = 0;
        ABuf nb = {0};

        while (off <= l->len) {
            size_t ms, me;
            if (!find_in_line(l->data, off, pat, icase, &ms, &me)) break;
            if (vis_char) {
                if (me > col_max) break;
                if (ms < col_min) {
                    size_t next_off = (me > ms) ? me : (ms + 1);
                    if (next_off > off) ab_append(&nb, l->data + off, next_off - off);
                    off = next_off;
                    continue;
                }
            }
            if (!has_sub_pos) {
                has_sub_pos = true;
                sub_row = r;
                sub_col = ms;
            }
            if (r >= w->row_off && r < w->row_off + (size_t)text_rows) {
                sub_visible = true;
            }
            if (ms > off) ab_append(&nb, l->data + off, ms - off);
            ab_append(&nb, repl, repl_len);
            line_subs++;
            if (me == ms) {
                if (ms < l->len) ab_append(&nb, l->data + ms, 1);
                off = ms + 1;
            } else {
                off = me;
            }
            if (!global) break;
        }

        if (line_subs > 0) {
            if (off < l->len) ab_append(&nb, l->data + off, l->len - off);
            free(l->data);
            l->data = nb.buf ? nb.buf : strdup("");
            l->len = nb.len;
            l->cap = nb.cap ? nb.cap : 1;
            total_subs += line_subs;
            total_lines++;
        } else {
            free(nb.buf);
        }
    }


    if (total_subs > 0) {
        b->dirty = true; b->edit_seq++;
        if (has_sub_pos && !sub_visible) {
            w->row = sub_row;
            w->col = sub_col;
            w->pref_col = sub_col;
        }
        clamp_cursor(E.cur_win, E.mode);
        set_status(false, "%d substitution%s on %d line%s",
                   total_subs, total_subs == 1 ? "" : "s",
                   total_lines, total_lines == 1 ? "" : "s");
    } else {
        set_status(true, "E486: Pattern not found: %s", pat);
    }
}

static void lsp_get_uri(const Buffer *b, char *out, size_t cap) {
    char abs_path[PATH_MAX];
    if (b->filename && b->filename[0]) {
        if (realpath(b->filename, abs_path)) {
            snprintf(out, cap, "file://%s", abs_path);
            return;
        }
        if (b->filename[0] == '/') {
            snprintf(out, cap, "file://%s", b->filename);
            return;
        }
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd))) {
            snprintf(out, cap, "file://%s/%s", cwd, b->filename);
            return;
        }
    }
    snprintf(out, cap, "file:///tmp/untitled.c");
}

static void ab_append_json_str(ABuf *ab, const char *s, size_t len) {
    ab_append(ab, "\"", 1);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\"' || c == '\\') {
            ab_append(ab, "\\", 1);
            ab_append(ab, (const char *)&c, 1);
        } else if (c == '\n') {
            ab_append(ab, "\\n", 2);
        } else if (c == '\r') {
            ab_append(ab, "\\r", 2);
        } else if (c == '\t') {
            ab_append(ab, "\\t", 2);
        } else if (c >= 32) {
            ab_append(ab, (const char *)&c, 1);
        }
    }
    ab_append(ab, "\"", 1);
}

static void lsp_send_msg(const char *json, size_t len) {
    if (!E.lsp_active || E.lsp_to_fd < 0) return;
    char hdr[64];
    int hlen = snprintf(hdr, sizeof(hdr), "Content-Length: %zu\r\n\r\n", len);
    if (hlen > 0) {
        ssize_t r1 = write(E.lsp_to_fd, hdr, (size_t)hlen);
        ssize_t r2 = write(E.lsp_to_fd, json, len);
        (void)r1;
        (void)r2;
    }
}

static void lsp_did_open(Buffer *b) {
    if (!E.lsp_active) return;
    char uri[PATH_MAX + 16];
    lsp_get_uri(b, uri, sizeof(uri));
    const char *lang = "c";
    if (b->filename) {
        const char *ext = strrchr(b->filename, '.');
        if (ext) {
            if (strcasecmp(ext, ".py") == 0) lang = "python";
            else if (strcasecmp(ext, ".js") == 0) lang = "javascript";
            else if (strcasecmp(ext, ".jsx") == 0) lang = "javascriptreact";
            else if (strcasecmp(ext, ".ts") == 0) lang = "typescript";
            else if (strcasecmp(ext, ".tsx") == 0) lang = "typescriptreact";
            else if (strcasecmp(ext, ".rs") == 0) lang = "rust";
            else if (strcasecmp(ext, ".go") == 0) lang = "go";
            else if (strcasecmp(ext, ".lua") == 0) lang = "lua";
            else if (strcasecmp(ext, ".sh") == 0 || strcasecmp(ext, ".bash") == 0 || strcasecmp(ext, ".zsh") == 0) lang = "shellscript";
            else if (strcasecmp(ext, ".fish") == 0) lang = "fish";
            else if (strcasecmp(ext, ".json") == 0) lang = "json";
            else if (strcasecmp(ext, ".html") == 0 || strcasecmp(ext, ".htm") == 0) lang = "html";
            else if (strcasecmp(ext, ".css") == 0 || strcasecmp(ext, ".scss") == 0) lang = "css";
            else if (strcasecmp(ext, ".cpp") == 0 || strcasecmp(ext, ".cc") == 0 || strcasecmp(ext, ".cxx") == 0 || strcasecmp(ext, ".hpp") == 0 || strcasecmp(ext, ".hh") == 0 || strcasecmp(ext, ".hxx") == 0) lang = "cpp";
        }
    }
    ABuf ab = {0};
    ab_printf(&ab, "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":{\"uri\":");
    ab_append_json_str(&ab, uri, strlen(uri));
    ab_printf(&ab, ",\"languageId\":\"%s\",\"version\":%d,\"text\":\"", lang, ++b->lsp_version);
    for (size_t i = 0; i < b->num_lines; i++) {
        for (size_t j = 0; j < b->lines[i].len; j++) {
            unsigned char c = (unsigned char)b->lines[i].data[j];
            if (c == '\"' || c == '\\') { ab_append(&ab, "\\", 1); ab_append(&ab, (const char *)&c, 1); }
            else if (c == '\t') ab_append(&ab, "\\t", 2);
            else if (c >= 32) ab_append(&ab, (const char *)&c, 1);
        }
        if (i + 1 < b->num_lines) ab_append(&ab, "\\n", 2);
    }
    ab_append(&ab, "\"}}} ", 4);
    lsp_send_msg(ab.buf, ab.len);
    free(ab.buf);
}

static void lsp_did_change(Buffer *b) {
    if (!E.lsp_active) return;
    char uri[PATH_MAX + 16];
    lsp_get_uri(b, uri, sizeof(uri));
    ABuf ab = {0};
    ab_printf(&ab, "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didChange\",\"params\":{\"textDocument\":{\"uri\":");
    ab_append_json_str(&ab, uri, strlen(uri));
    ab_printf(&ab, ",\"version\":%d},\"contentChanges\":[{\"text\":\"", ++b->lsp_version);
    for (size_t i = 0; i < b->num_lines; i++) {
        for (size_t j = 0; j < b->lines[i].len; j++) {
            unsigned char c = (unsigned char)b->lines[i].data[j];
            if (c == '\"' || c == '\\') { ab_append(&ab, "\\", 1); ab_append(&ab, (const char *)&c, 1); }
            else if (c == '\t') ab_append(&ab, "\\t", 2);
            else if (c >= 32) ab_append(&ab, (const char *)&c, 1);
        }
        if (i + 1 < b->num_lines) ab_append(&ab, "\\n", 2);
    }
    ab_append(&ab, "\"}]}}", 5);
    lsp_send_msg(ab.buf, ab.len);
    free(ab.buf);
}

static void lsp_request_pos(const char *method, int *out_id) {
    if (!E.lsp_active) {
        set_status(true, "LSP not active (use :lsp <server>)");
        return;
    }
    WinNode *w = E.cur_win;
    char uri[PATH_MAX + 16];
    lsp_get_uri(w->buf, uri, sizeof(uri));
    int id = ++E.lsp_next_id;
    *out_id = id;
    ABuf ab = {0};
    ab_printf(&ab, "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"%s\",\"params\":{\"textDocument\":{\"uri\":", id, method);
    ab_append_json_str(&ab, uri, strlen(uri));
    ab_printf(&ab, "},\"position\":{\"line\":%zu,\"character\":%zu}}}", w->row, w->col);
    lsp_send_msg(ab.buf, ab.len);
    free(ab.buf);
}

static void lsp_stop(void) {
    if (E.lsp_active) {
        if (E.lsp_to_fd >= 0) close(E.lsp_to_fd);
        if (E.lsp_from_fd >= 0) close(E.lsp_from_fd);
        if (E.lsp_pid > 0) {
            kill(E.lsp_pid, SIGTERM);
            waitpid(E.lsp_pid, NULL, WNOHANG);
        }
        E.lsp_to_fd = -1;
        E.lsp_from_fd = -1;
        E.lsp_pid = -1;
    E.term_fd = -1;
    E.term_pid = -1;
        E.lsp_active = false;
        E.lsp_num_diags = 0;
        free(E.lsp_rx);
        E.lsp_rx = NULL;
        E.lsp_rx_len = 0;
        E.lsp_rx_cap = 0;
    }
}

static void lsp_start(const char *cmd) {
    lsp_stop();
    if (!cmd || !cmd[0]) {
        set_status(true, "Usage: :lsp <server_cmd>");
        return;
    }
    snprintf(E.lsp_cmd, sizeof(E.lsp_cmd), "%s", cmd);
    int to_srv[2], from_srv[2];
    if (pipe(to_srv) != 0 || pipe(from_srv) != 0) {
        set_status(true, "LSP pipe failed");
        return;
    }
    pid_t pid = fork();
    if (pid < 0) {
        set_status(true, "LSP fork failed");
        return;
    }
    if (pid == 0) {
        dup2(to_srv[0], STDIN_FILENO);
        dup2(from_srv[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) { dup2(devnull, STDERR_FILENO); close(devnull); }
        close(to_srv[0]); close(to_srv[1]);
        close(from_srv[0]); close(from_srv[1]);
        char *argv[16];
        int argc = 0;
        char *dup = strdup(cmd);
        char *tok = strtok(dup, " ");
        while (tok && argc < 15) { argv[argc++] = tok; tok = strtok(NULL, " "); }
        argv[argc] = NULL;
        execvp(argv[0], argv);
        _exit(127);
    }
    close(to_srv[0]);
    close(from_srv[1]);
    fcntl(from_srv[0], F_SETFL, O_NONBLOCK);
    E.lsp_to_fd = to_srv[1];
    E.lsp_from_fd = from_srv[0];
    E.lsp_pid = pid;
    E.lsp_active = true;
    E.lsp_next_id = 1;

    char init_msg[512];
    int ilen = snprintf(init_msg, sizeof(init_msg),
        "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"initialize\",\"params\":{\"processId\":%d,\"rootUri\":null,\"capabilities\":{}}}",
        E.lsp_next_id, (int)getpid());
    lsp_send_msg(init_msg, (size_t)ilen);
    const char *inited = "{\"jsonrpc\":\"2.0\",\"method\":\"initialized\",\"params\":{}}";
    lsp_send_msg(inited, strlen(inited));
    lsp_did_open(E.cur_win->buf);
    set_status(false, "LSP started: %s", cmd);
}

static bool cmd_in_path(const char *cmd) {
    if (!cmd || !cmd[0]) return false;
    char bin[256];
    size_t i = 0;
    while (cmd[i] && cmd[i] != ' ' && i + 1 < sizeof(bin)) {
        bin[i] = cmd[i];
        i++;
    }
    bin[i] = '\0';
    if (!bin[0]) return false;
    if (strchr(bin, '/')) return access(bin, X_OK) == 0;
    const char *path_env = getenv("PATH");
    if (!path_env || !path_env[0]) return false;
    char *copy = strdup(path_env);
    if (!copy) return false;
    bool found = false;
    char *saveptr = NULL;
    for (char *tok = strtok_r(copy, ":", &saveptr); tok; tok = strtok_r(NULL, ":", &saveptr)) {
        char full[PATH_MAX];
        snprintf(full, sizeof(full), "%s/%s", tok[0] ? tok : ".", bin);
        if (access(full, X_OK) == 0) {
            found = true;
            break;
        }
    }
    free(copy);
    return found;
}

static const char *lsp_server_for_filename(const char *filename) {
    if (!filename || !filename[0]) return NULL;
    const char *slash = strrchr(filename, '/');
    const char *base = slash ? slash + 1 : filename;
    const char *ext = strrchr(base, '.');
    if (!ext || !ext[1]) return NULL;
    if (strcasecmp(ext, ".c") == 0 || strcasecmp(ext, ".h") == 0 ||
        strcasecmp(ext, ".cpp") == 0 || strcasecmp(ext, ".cc") == 0 ||
        strcasecmp(ext, ".cxx") == 0 || strcasecmp(ext, ".hpp") == 0 ||
        strcasecmp(ext, ".hh") == 0 || strcasecmp(ext, ".hxx") == 0) {
        if (cmd_in_path("clangd")) return "clangd";
    } else if (strcasecmp(ext, ".py") == 0) {
        if (cmd_in_path("pyright-langserver")) return "pyright-langserver --stdio";
        if (cmd_in_path("pylsp")) return "pylsp";
        if (cmd_in_path("jedi-language-server")) return "jedi-language-server";
    } else if (strcasecmp(ext, ".rs") == 0) {
        if (cmd_in_path("rust-analyzer")) return "rust-analyzer";
    } else if (strcasecmp(ext, ".go") == 0) {
        if (cmd_in_path("gopls")) return "gopls";
    } else if (strcasecmp(ext, ".js") == 0 || strcasecmp(ext, ".jsx") == 0 ||
               strcasecmp(ext, ".ts") == 0 || strcasecmp(ext, ".tsx") == 0) {
        if (cmd_in_path("typescript-language-server")) return "typescript-language-server --stdio";
    } else if (strcasecmp(ext, ".lua") == 0) {
        if (cmd_in_path("lua-language-server")) return "lua-language-server";
    } else if (strcasecmp(ext, ".sh") == 0 || strcasecmp(ext, ".bash") == 0 || strcasecmp(ext, ".zsh") == 0) {
        if (cmd_in_path("bash-language-server")) return "bash-language-server start";
    } else if (strcasecmp(ext, ".fish") == 0) {
        if (cmd_in_path("fish-lsp")) return "fish-lsp start";
    } else if (strcasecmp(ext, ".json") == 0) {
        if (cmd_in_path("vscode-json-language-server")) return "vscode-json-language-server --stdio";
    } else if (strcasecmp(ext, ".html") == 0 || strcasecmp(ext, ".htm") == 0) {
        if (cmd_in_path("vscode-html-language-server")) return "vscode-html-language-server --stdio";
    } else if (strcasecmp(ext, ".css") == 0 || strcasecmp(ext, ".scss") == 0) {
        if (cmd_in_path("vscode-css-language-server")) return "vscode-css-language-server --stdio";
    }
    return NULL;
}

static void lsp_ensure_for_buffer(Buffer *b) {
    if (!b || !b->filename || !b->filename[0]) return;
    const char *srv = lsp_server_for_filename(b->filename);
    if (!srv) return;
    if (E.lsp_active && strcmp(E.lsp_cmd, srv) == 0) {
        if (b->lsp_version == 0) lsp_did_open(b);
        return;
    }
    lsp_start(srv);
}


static bool json_find_int(const char *s, const char *key, long *out) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(s, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ') p++;
    if (*p != '-' && !isdigit((unsigned char)*p)) return false;
    *out = strtol(p, NULL, 10);
    return true;
}

static void lsp_handle_json(const char *json) {
    if (strstr(json, "\"textDocument/publishDiagnostics\"")) {
        E.lsp_num_diags = 0;
        const char *p = strstr(json, "\"diagnostics\"");
        if (p) {
            while ((p = strstr(p, "\"range\"")) != NULL && E.lsp_num_diags < 128) {
                long ln = 0, ch = 0, sev = 1;
                const char *sp = strstr(p, "\"start\"");
                if (sp) {
                    json_find_int(sp, "line", &ln);
                    json_find_int(sp, "character", &ch);
                }
                const char *sv = strstr(p, "\"severity\"");
                if (sv && sv < p + 256) json_find_int(sv, "severity", &sev);
                const char *mp = strstr(p, "\"message\":\"");
                char msg[128] = {0};
                if (mp && mp < p + 512) {
                    mp += 11;
                    size_t ml = 0;
                    while (*mp && *mp != '\"' && ml + 1 < sizeof(msg)) {
                        if (*mp == '\\' && mp[1]) mp++;
                        msg[ml++] = *mp++;
                    }
                    msg[ml] = '\0';
                }
                E.lsp_diags[E.lsp_num_diags].line = (ln >= 0) ? (size_t)ln : 0;
                E.lsp_diags[E.lsp_num_diags].col = (ch >= 0) ? (size_t)ch : 0;
                E.lsp_diags[E.lsp_num_diags].severity = (int)sev;
                snprintf(E.lsp_diags[E.lsp_num_diags].msg, sizeof(E.lsp_diags[0].msg), "%s", msg);
                E.lsp_num_diags++;
                p += 7;
            }
        }
        return;
    }

    long id = 0;
    if (json_find_int(json, "id", &id)) {
        if (id == E.lsp_def_id && E.lsp_def_id > 0) {
            E.lsp_def_id = 0;
            const char *sp = strstr(json, "\"start\"");
            long ln = 0, ch = 0;
            if (sp && json_find_int(sp, "line", &ln) && json_find_int(sp, "character", &ch)) {
                WinNode *w = E.cur_win;
                if (ln >= 0 && (size_t)ln < w->buf->num_lines) {
                    w->row = (size_t)ln;
                    w->col = (ch >= 0) ? (size_t)ch : 0;
                    clamp_cursor(w, E.mode);
                    set_status(false, "Jumped to definition (%ld:%ld)", ln + 1, ch + 1);
                }
            } else {
                set_status(false, "Definition not found");
            }
        } else if (id == E.lsp_comp_id && E.lsp_comp_id > 0) {
            E.lsp_comp_id = 0;
            if (E.mode == MODE_INSERT) {
                const char *p = json;
                int cnt = 0;
                while ((p = strstr(p, "\"label\":\"")) != NULL && cnt < 12) {
                    p += 9;
                    char lbl[64] = {0};
                    size_t ll = 0;
                    while (*p && *p != '\"' && ll + 1 < sizeof(lbl)) {
                        if (*p == '\\' && p[1]) p++;
                        lbl[ll++] = *p++;
                    }
                    lbl[ll] = '\0';
                    if (lbl[0]) {
                        bool dup = false;
                        for (int k = 0; k < cnt; k++) {
                            if (strcmp(E.comp_items[k], lbl) == 0) { dup = true; break; }
                        }
                        if (!dup) {
                            snprintf(E.comp_items[cnt], sizeof(E.comp_items[0]), "%s", lbl);
                            snprintf(E.comp_kinds[cnt], sizeof(E.comp_kinds[0]), "LSP");
                            cnt++;
                        }
                    }
                }
                if (cnt > 0) {
                    E.comp_count = cnt;
                    E.comp_sel = 0;
                    E.comp_open = true;
                }
            }
        } else if (id == E.lsp_hover_id && E.lsp_hover_id > 0) {
            E.lsp_hover_id = 0;
            const char *vp = strstr(json, "\"value\":\"");
            if (vp) {
                vp += 9;
                char hmsg[200] = {0};
                size_t hl = 0;
                while (*vp && *vp != '\"' && hl + 1 < sizeof(hmsg)) {
                    if (*vp == '\\' && vp[1] == 'n') { hmsg[hl++] = ' '; vp += 2; continue; }
                    if (*vp == '\\' && vp[1]) vp++;
                    hmsg[hl++] = *vp++;
                }
                set_status(false, "%s", hmsg[0] ? hmsg : "No hover info");
            }
        }
    }
}

static void lsp_poll(void) {
    if (!E.lsp_active || E.lsp_from_fd < 0) return;
    char tmp[4096];
    ssize_t n;
    while ((n = read(E.lsp_from_fd, tmp, sizeof(tmp))) > 0) {
        if (E.lsp_rx_len + (size_t)n + 1 > E.lsp_rx_cap) {
            size_t nc = E.lsp_rx_cap ? E.lsp_rx_cap * 2 : 8192;
            while (nc < E.lsp_rx_len + (size_t)n + 1) nc *= 2;
            E.lsp_rx = realloc(E.lsp_rx, nc);
            if (!E.lsp_rx) die("realloc");
            E.lsp_rx_cap = nc;
        }
        memcpy(E.lsp_rx + E.lsp_rx_len, tmp, (size_t)n);
        E.lsp_rx_len += (size_t)n;
        E.lsp_rx[E.lsp_rx_len] = '\0';
    }
    while (E.lsp_rx && E.lsp_rx_len > 0) {
        char *hdr_end = strstr(E.lsp_rx, "\r\n\r\n");
        if (!hdr_end) break;
        const char *cl = strstr(E.lsp_rx, "Content-Length:");
        if (!cl || cl > hdr_end) {
            size_t drop = (size_t)(hdr_end + 4 - E.lsp_rx);
            memmove(E.lsp_rx, hdr_end + 4, E.lsp_rx_len - drop + 1);
            E.lsp_rx_len -= drop;
            continue;
        }
        size_t body_len = (size_t)strtoul(cl + 15, NULL, 10);
        size_t hdr_size = (size_t)(hdr_end + 4 - E.lsp_rx);
        if (E.lsp_rx_len < hdr_size + body_len) break;
        char *body = malloc(body_len + 1);
        if (!body) die("malloc");
        memcpy(body, E.lsp_rx + hdr_size, body_len);
        body[body_len] = '\0';
        lsp_handle_json(body);
        free(body);
        size_t total = hdr_size + body_len;
        memmove(E.lsp_rx, E.lsp_rx + total, E.lsp_rx_len - total + 1);
        E.lsp_rx_len -= total;
    }
}

static void cmd_out_close(void) {
    if (E.cmd_out_lines) {
        for (size_t i = 0; i < E.cmd_out_count; i++) free(E.cmd_out_lines[i]);
        free(E.cmd_out_lines);
        E.cmd_out_lines = NULL;
    }
    E.cmd_out_count = 0;
    E.cmd_out_off = 0;
    E.cmd_out_open = false;
}

static void strip_ansi_in_place(char *s) {
    char *dst = s;
    const char *src = s;
    while (*src) {
        unsigned char c = (unsigned char)*src;
        if (c == 0x1b) {
            src++;
            if (*src == '[') {
                src++;
                while (*src && ((unsigned char)*src < 0x40 || (unsigned char)*src > 0x7E)) {
                    src++;
                }
                if (*src) src++;
            } else if (*src == ']' || *src == 'P' || *src == 'X' || *src == '^' || *src == '_') {
                src++;
                while (*src) {
                    if ((unsigned char)*src == 0x07) {
                        src++;
                        break;
                    }
                    if ((unsigned char)*src == 0x1b && src[1] == '\\') {
                        src += 2;
                        break;
                    }
                    src++;
                }
            } else if (*src == '(' || *src == ')' || *src == '*' || *src == '+' || *src == '#') {
                src++;
                if (*src) src++;
            } else if (*src) {
                src++;
            }
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

static void execute_shell_cmd(const char *cmd) {
    while (*cmd == ' ') cmd++;
    if (!cmd[0]) return;
    cmd_out_close();

    char old_cwd[PATH_MAX];
    bool has_old = (getcwd(old_cwd, sizeof(old_cwd)) != NULL);
    char fdir[PATH_MAX];
    get_file_dir(E.cur_win->buf->filename, fdir, sizeof(fdir));
    if (fdir[0]) { int r = chdir(fdir); (void)r; }

    int pfd[2];
    FILE *fp = NULL;
    pid_t pid = -1;
    if (pipe(pfd) == 0) {
        pid = fork();
        if (pid == 0) {
            close(pfd[0]);
            dup2(pfd[1], STDOUT_FILENO);
            dup2(pfd[1], STDERR_FILENO);
            close(pfd[1]);
            setenv("NVIM", "ete", 1);
            execlp("fish", "fish", "-c", cmd, (char *)NULL);
            execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
            _exit(127);
        }
        close(pfd[1]);
        if (pid > 0) fp = fdopen(pfd[0], "r");
        else close(pfd[0]);
    }
    size_t cap = 16;
    E.cmd_out_lines = malloc(cap * sizeof(char *));
    if (!E.cmd_out_lines) die("malloc");
    E.cmd_out_count = 0;
    if (fp) {
        char *line = NULL;
        size_t lcap = 0;
        ssize_t llen;
        while ((llen = getline(&line, &lcap, fp)) != -1) {
            while (llen > 0 && (line[llen - 1] == '\n' || line[llen - 1] == '\r')) {
                line[--llen] = '\0';
            }
            strip_ansi_in_place(line);
            if (E.cmd_out_count == cap) {
                cap *= 2;
                E.cmd_out_lines = realloc(E.cmd_out_lines, cap * sizeof(char *));
                if (!E.cmd_out_lines) die("realloc");
            }
            E.cmd_out_lines[E.cmd_out_count++] = strdup(line);
        }
        free(line);
        fclose(fp);
        if (pid > 0) waitpid(pid, NULL, 0);
    }
    if (E.cmd_out_count == 0) {
        E.cmd_out_lines[E.cmd_out_count++] = strdup("(no output)");
    }
    if (has_old) { int r = chdir(old_cwd); (void)r; }

    if (E.cur_win && E.cur_win->buf) {
        buffer_init_git_head(E.cur_win->buf);
        buffer_update_git(E.cur_win->buf);
    }
    snprintf(E.cmd_out_title, sizeof(E.cmd_out_title), " :! %.*s ", 200, cmd);
    E.cmd_out_off = 0;
    E.cmd_out_open = true;
}


static void tree_rebuild(void);
static void open_file_in_current_win(const char *raw_path) {
    if (!raw_path || !raw_path[0] || !E.cur_win) return;
    char path[PATH_MAX];
    resolve_path_from_cur_file(raw_path, path, sizeof(path));

    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        char rp_dir[PATH_MAX];
        if (realpath(path, rp_dir)) {
            snprintf(E.tree_root, sizeof(E.tree_root), "%s", rp_dir);
        } else {
            snprintf(E.tree_root, sizeof(E.tree_root), "%s", path);
        }
        tree_rebuild();
        E.tree_open = true;
        E.tree_focused = true;
        E.term_focused = false;
        set_status(false, "%s", E.tree_root);
        return;
    }

    char rp[PATH_MAX];
    const char *cmp_path = realpath(path, rp) ? rp : path;
    Buffer *found = NULL;
    for (size_t i = 0; i < E.num_buffers; i++) {
        if (!E.buffers[i]->filename) continue;
        char brp[PATH_MAX];
        const char *bcmp = realpath(E.buffers[i]->filename, brp) ? brp : E.buffers[i]->filename;
        if (strcmp(bcmp, cmp_path) == 0) {
            found = E.buffers[i];
            break;
        }
    }
    if (!found) {
        found = buffer_create();
        buffer_load_file(found, cmp_path);
    }
    E.cur_win->buf = found;
    E.cur_win->row = 0;
    E.cur_win->col = 0;
    E.cur_win->pref_col = 0;
    E.cur_win->row_off = 0;
    E.cur_win->col_off = 0;
    E.cur_win->sub_row_off = 0;
    gc_unused_buffers();
    lsp_ensure_for_buffer(found);
}

static void execute_command(const char *raw) {
    while (*raw == ' ') raw++;
    if (!raw[0]) return;

    if (raw[0] == '!') {
        execute_shell_cmd(raw + 1);
        return;
    }

    if (raw[0] == '/') {
        buffer_push_undo(E.cur_win->buf, E.cur_win->row, E.cur_win->col);
        execute_substitute(raw, true, true);
        lsp_did_change(E.cur_win->buf);
        return;
    }
    if (strncmp(raw, "%s", 2) == 0 && raw[2] != '\0' && !isalnum((unsigned char)raw[2])) {
        buffer_push_undo(E.cur_win->buf, E.cur_win->row, E.cur_win->col);
        execute_substitute(raw + 2, true, false);
        lsp_did_change(E.cur_win->buf);
        return;
    }
    if (raw[0] == 's' && raw[1] != '\0' && !isalnum((unsigned char)raw[1]) &&
        strncmp(raw, "sp", 2) != 0) {
        buffer_push_undo(E.cur_win->buf, E.cur_win->row, E.cur_win->col);
        execute_substitute(raw + 1, false, false);
        lsp_did_change(E.cur_win->buf);
        return;
    }
    if (strncmp(raw, "lsp ", 4) == 0) {
        const char *scmd = raw + 4;
        while (*scmd == ' ') scmd++;
        lsp_start(scmd);
        return;
    }
    if (strcmp(raw, "lsp-stop") == 0) {
        lsp_stop();
        set_status(false, "LSP stopped");
        return;
    }

    if (strcmp(raw, "q") == 0 || strcmp(raw, "close") == 0) {
        win_close_current(false);
    } else if (strcmp(raw, "q!") == 0) {
        win_close_current(true);
    } else if (strcmp(raw, "w") == 0) {
        buffer_save_file(E.cur_win->buf, NULL);
    } else if (strncmp(raw, "w ", 2) == 0) {
        const char *fn = raw + 2;
        while (*fn == ' ') fn++;
        buffer_save_file(E.cur_win->buf, fn);
    } else if (strcmp(raw, "wq") == 0 || strcmp(raw, "x") == 0) {
        if (!E.cur_win->buf->dirty && strcmp(raw, "x") == 0) {
            win_close_current(false);
        } else if (buffer_save_file(E.cur_win->buf, NULL)) {
            win_close_current(true);
        }
    } else if (strcmp(raw, "x!") == 0 || strcmp(raw, "wq!") == 0) {
        if (buffer_save_file(E.cur_win->buf, NULL)) {
            win_close_current(true);
        }
    } else if (strncmp(raw, "open ", 5) == 0 || strncmp(raw, "o ", 2) == 0 || strncmp(raw, "e ", 2) == 0) {
        const char *fn = (strncmp(raw, "open ", 5) == 0) ? (raw + 5) : (raw + 2);
        while (*fn == ' ') fn++;
        if (!fn[0]) {
            set_status(true, "E471: Filename required");
        } else {
            open_file_in_current_win(fn);
        }
    } else if (strcmp(raw, "sp") == 0 || strncmp(raw, "sp ", 3) == 0) {
        const char *fn = (raw[2] == ' ') ? raw + 3 : NULL;
        while (fn && *fn == ' ') fn++;
        win_split(SPLIT_H, fn);
    } else if (strcmp(raw, "vsp") == 0 || strncmp(raw, "vsp ", 4) == 0) {
        const char *fn = (raw[3] == ' ') ? raw + 4 : NULL;
        while (fn && *fn == ' ') fn++;
        win_split(SPLIT_V, fn);
    } else {
        char *endp = NULL;
        long lno = strtol(raw, &endp, 10);
        if (endp != raw && *endp == '\0' && lno >= 1) {
            size_t target = (size_t)(lno - 1);
            if (target >= E.cur_win->buf->num_lines) target = E.cur_win->buf->num_lines - 1;
            E.cur_win->row = target;
            clamp_cursor(E.cur_win, MODE_NORMAL);
        } else {
            set_status(true, "E492: Not an editor command: %s", raw);
        }
    }
}

typedef enum {
    LANG_GENERIC = 0,
    LANG_C,
    LANG_FISH,
    LANG_SH,
    LANG_MAKE,
    LANG_PY,
    LANG_JS,
    LANG_RS,
    LANG_GO,
    LANG_LUA,
    LANG_DATA,
    LANG_MD
} FileLang;

static FileLang detect_buf_lang(const Buffer *b) {
    if (!b || !b->filename || !b->filename[0]) return LANG_GENERIC;
    const char *slash = strrchr(b->filename, '/');
    const char *base = slash ? slash + 1 : b->filename;
    if (strcasecmp(base, "Makefile") == 0 || strcasecmp(base, "GNUmakefile") == 0) return LANG_MAKE;
    if (strcmp(base, "PKGBUILD") == 0 || strcmp(base, ".bashrc") == 0 ||
        strcmp(base, ".zshrc") == 0 || strcmp(base, ".profile") == 0) return LANG_SH;
    const char *dot = strrchr(base, '.');
    if (!dot) return LANG_GENERIC;
    if (strcasecmp(dot, ".c") == 0 || strcasecmp(dot, ".h") == 0 ||
        strcasecmp(dot, ".cpp") == 0 || strcasecmp(dot, ".hpp") == 0 ||
        strcasecmp(dot, ".cc") == 0 || strcasecmp(dot, ".cxx") == 0) return LANG_C;
    if (strcasecmp(dot, ".fish") == 0) return LANG_FISH;
    if (strcasecmp(dot, ".sh") == 0 || strcasecmp(dot, ".bash") == 0 ||
        strcasecmp(dot, ".zsh") == 0 || strcasecmp(dot, ".ksh") == 0) return LANG_SH;
    if (strcasecmp(dot, ".mk") == 0) return LANG_MAKE;
    if (strcasecmp(dot, ".py") == 0) return LANG_PY;
    if (strcasecmp(dot, ".js") == 0 || strcasecmp(dot, ".ts") == 0 ||
        strcasecmp(dot, ".jsx") == 0 || strcasecmp(dot, ".tsx") == 0 ||
        strcasecmp(dot, ".mjs") == 0) return LANG_JS;
    if (strcasecmp(dot, ".rs") == 0) return LANG_RS;
    if (strcasecmp(dot, ".go") == 0) return LANG_GO;
    if (strcasecmp(dot, ".lua") == 0) return LANG_LUA;
    if (strcasecmp(dot, ".json") == 0 || strcasecmp(dot, ".toml") == 0 ||
        strcasecmp(dot, ".yaml") == 0 || strcasecmp(dot, ".yml") == 0 ||
        strcasecmp(dot, ".ini") == 0 || strcasecmp(dot, ".conf") == 0 ||
        strcasecmp(dot, ".cfg") == 0 || strcasecmp(dot, ".service") == 0 ||
        strcasecmp(dot, ".desktop") == 0) return LANG_DATA;
    if (strcasecmp(dot, ".md") == 0) return LANG_MD;
    return LANG_GENERIC;
}


static bool line_starts_kw(const char *s, size_t len, const char *kw) {
    size_t klen = strlen(kw);
    if (len < klen || memcmp(s, kw, klen) != 0) return false;
    return len == klen || isspace((unsigned char)s[klen]) || s[klen] == '(' || s[klen] == ';';
}

static bool line_ends_kw(const char *s, size_t len, const char *kw) {
    size_t klen = strlen(kw);
    if (len < klen || memcmp(s + len - klen, kw, klen) != 0) return false;
    return len == klen || isspace((unsigned char)s[len - klen - 1]) || s[len - klen - 1] == ';';
}

static size_t compute_base_indent(const Line *l, size_t upto, char *out, size_t cap) {
    size_t ind = 0;
    while (ind < upto && ind < l->len && (l->data[ind] == ' ' || l->data[ind] == '\t')) ind++;
    size_t n = (ind < cap - 1) ? ind : (cap - 1);
    if (n > 0) memcpy(out, l->data, n);
    out[n] = '\0';
    return n;
}

static size_t compute_auto_indent(const Buffer *b, const Line *l, size_t upto, char *out, size_t cap) {
    size_t base_len = compute_base_indent(l, upto, out, cap);
    size_t ind = 0;
    while (ind < upto && ind < l->len && (l->data[ind] == ' ' || l->data[ind] == '\t')) ind++;
    size_t end = (upto <= l->len) ? upto : l->len;
    while (end > ind && isspace((unsigned char)l->data[end - 1])) end--;
    if (end <= ind) return base_len;

    const char *trim = l->data + ind;
    size_t tlen = end - ind;
    char last_ch = trim[tlen - 1];
    FileLang lang = detect_buf_lang(b);
    bool inc = false;

    if (last_ch == '{' || last_ch == '(' || last_ch == '[') {
        inc = true;
    } else if (lang == LANG_PY || lang == LANG_DATA) {
        if (last_ch == ':') inc = true;
    } else if (lang == LANG_FISH) {
        if (line_starts_kw(trim, tlen, "function") || line_starts_kw(trim, tlen, "if") ||
            line_starts_kw(trim, tlen, "else") || line_starts_kw(trim, tlen, "for") ||
            line_starts_kw(trim, tlen, "while") || line_starts_kw(trim, tlen, "switch") ||
            line_starts_kw(trim, tlen, "case") || line_starts_kw(trim, tlen, "begin")) {
            if (!line_ends_kw(trim, tlen, "end")) inc = true;
        }
    } else if (lang == LANG_SH) {
        if (line_ends_kw(trim, tlen, "then") || line_ends_kw(trim, tlen, "do") ||
            line_ends_kw(trim, tlen, "else")) {
            inc = true;
        }
    } else if (lang == LANG_LUA) {
        if (line_ends_kw(trim, tlen, "then") || line_ends_kw(trim, tlen, "do") ||
            line_ends_kw(trim, tlen, "else") || line_ends_kw(trim, tlen, "repeat") ||
            line_starts_kw(trim, tlen, "function") ||
            (tlen >= 14 && memcmp(trim, "local function", 14) == 0 &&
             (tlen == 14 || isspace((unsigned char)trim[14])))) {
            inc = true;
        }
    } else if (E.lsp_active && E.lsp_cmd[0]) {
        if ((strstr(E.lsp_cmd, "py") || strstr(E.lsp_cmd, "ruff")) && last_ch == ':') inc = true;
    }

    if (inc) {
        bool use_tab = (base_len > 0 && out[0] == '\t');
        const char *unit = use_tab ? "\t" : "    ";
        size_t ulen = use_tab ? 1 : TAB_WIDTH;
        if (base_len + ulen < cap) {
            memcpy(out + base_len, unit, ulen);
            base_len += ulen;
            out[base_len] = '\0';
        }
    }
    return base_len;
}


static bool word_in_list(const char *s, size_t len, const char *const *list) {
    for (int i = 0; list[i]; i++) {
        if (strlen(list[i]) == len && memcmp(s, list[i], len) == 0) return true;
    }
    return false;
}

static const char *syntax_word_color(FileLang lang, const Line *l, size_t i, size_t j) {
    const char *w = l->data + i;
    size_t len = j - i;

    static const char *c_kws[] = {
        "if","else","for","while","do","switch","case","default","break",
        "continue","return","struct","typedef","enum","union","static","const",
        "extern","inline","sizeof","volatile","register","goto","auto",NULL
    };
    static const char *c_tps[] = {
        "void","int","char","long","short","float","double","unsigned",
        "signed","bool","size_t","ssize_t","pid_t","uint8_t","uint16_t","uint32_t",
        "uint64_t","int8_t","int16_t","int32_t","int64_t","FILE","Line","Buffer",
        "WinNode","TreeEntry","true","false","NULL",NULL
    };
    static const char *fish_kws[] = {
        "function","end","if","else","for","in","while","switch","case",
        "break","continue","return","and","or","not","begin",NULL
    };
    static const char *fish_bi[] = {
        "set","echo","printf","test","alias","source","eval","exec","cd","pwd",
        "exit","read","disown","fish_add_path","set_color","command","builtin",
        "status","true","false","string","math","count","contains","type",
        "functions","complete","bind","ulimit","clear","grep","sed","awk",
        "ls","mkdir","rm","cp","mv","cat","chmod","chown","ln","find",NULL
    };
    static const char *sh_kws[] = {
        "if","then","else","elif","fi","for","in","while","until","do","done",
        "case","esac","function","select","return","break","continue","local",
        "export","readonly","unset","shift","source","eval","exec","trap",NULL
    };
    static const char *make_kws[] = {
        "ifeq","ifneq","ifdef","ifndef","else","endif","include","define",
        "endef","export","unexport","override","vpath","PHONY","DEFAULT",NULL
    };
    static const char *py_kws[] = {
        "def","class","import","from","as","if","elif","else","for","while",
        "return","yield","with","try","except","finally","raise","pass","break",
        "continue","lambda","and","or","not","in","is","async","await","global",
        "nonlocal","del","assert",NULL
    };
    static const char *py_bi[] = {
        "True","False","None","self","cls","print","len","range","dict","list",
        "set","tuple","str","int","float","bool","open","enumerate","zip","map",
        "filter","sorted","isinstance","super",NULL
    };
    static const char *other_kws[] = {
        "if","else","for","while","do","switch","case","default","break",
        "continue","return","fn","func","function","let","mut","var","const",
        "pub","impl","trait","struct","enum","type","interface","package",
        "import","export","from","as","async","await","match","use","mod",
        "crate","defer","go","chan","select","local","then","elseif","end",
        "true","false","nil","null","undefined","try","catch","finally","throw",NULL
    };
    static const char *data_vals[] = {"true","false","null","yes","no","on","off",NULL};

    if (lang == LANG_FISH) {
        if (word_in_list(w, len, fish_kws)) return "\x1b[38;5;141;1m";
        if (word_in_list(w, len, fish_bi)) return "\x1b[38;5;75m";
    } else if (lang == LANG_SH) {
        if (word_in_list(w, len, sh_kws)) return "\x1b[38;5;141;1m";
        if (word_in_list(w, len, fish_bi)) return "\x1b[38;5;75m";
    } else if (lang == LANG_MAKE) {
        if (word_in_list(w, len, make_kws)) return "\x1b[38;5;141;1m";
        size_t k = j;
        while (k < l->len && (l->data[k] == ' ' || l->data[k] == '\t')) k++;
        if (k < l->len && (l->data[k] == '=' || strncmp(l->data + k, ":=", 2) == 0 ||
            strncmp(l->data + k, "+=", 2) == 0 || strncmp(l->data + k, "?=", 2) == 0)) {
            return "\x1b[38;5;221m";
        }
        if (i == 0 && k < l->len && l->data[k] == ':') return "\x1b[38;5;75;1m";
    } else if (lang == LANG_PY) {
        if (word_in_list(w, len, py_kws)) return "\x1b[38;5;141;1m";
        if (word_in_list(w, len, py_bi)) return "\x1b[38;5;81m";
    } else if (lang == LANG_DATA) {
        if (word_in_list(w, len, data_vals)) return "\x1b[38;5;215m";
        size_t k = j;
        while (k < l->len && (l->data[k] == ' ' || l->data[k] == '\t')) k++;
        if (k < l->len && (l->data[k] == '=' || l->data[k] == ':')) return "\x1b[38;5;75m";
    } else if (lang == LANG_C || lang == LANG_GENERIC) {
        if (word_in_list(w, len, c_tps)) return "\x1b[38;5;81m";
        if (word_in_list(w, len, c_kws)) return "\x1b[38;5;141;1m";
    } else {
        if (word_in_list(w, len, other_kws)) return "\x1b[38;5;141;1m";
    }

    if (j < l->len && l->data[j] == '(') return "\x1b[38;5;75m";
    return NULL;
}

static const char *syntax_color_at(FileLang lang, const Line *l, size_t i,
                                   bool *in_str, char *str_delim, bool *in_cmt, size_t *tok_end) {
    if (*in_cmt) return "\x1b[38;5;244;3m";

    if (*in_str) {
        if ((lang == LANG_FISH || lang == LANG_SH || lang == LANG_MAKE) &&
            *str_delim == '"' && l->data[i] == '$' && i + 1 < l->len &&
            (isalpha((unsigned char)l->data[i + 1]) || l->data[i + 1] == '_' ||
             l->data[i + 1] == '{' || l->data[i + 1] == '(')) {
            size_t j = i + 1;
            if (l->data[j] == '{') { while (j < l->len && l->data[j] != '}') j++; if (j < l->len) j++; }
            else { while (j < l->len && (isalnum((unsigned char)l->data[j]) || l->data[j] == '_')) j++; }
            *tok_end = j;
            return "\x1b[38;5;81m";
        }
        if (l->data[i] == *str_delim && (i == 0 || l->data[i - 1] != '\\')) {
            *in_str = false;
            *str_delim = 0;
            *tok_end = i + 1;
            return "\x1b[38;5;114m";
        }
        return "\x1b[38;5;114m";
    }

    if (i < *tok_end) return NULL;

    if (lang == LANG_FISH || lang == LANG_SH || lang == LANG_MAKE ||
        lang == LANG_PY || lang == LANG_DATA) {
        if (l->data[i] == '#') {
            *in_cmt = true;
            return "\x1b[38;5;244;3m";
        }
    } else if (lang == LANG_LUA) {
        if (l->data[i] == '-' && i + 1 < l->len && l->data[i + 1] == '-') {
            *in_cmt = true;
            return "\x1b[38;5;244;3m";
        }
    } else if (lang == LANG_MD) {
        if (i == 0 && l->data[i] == '#') {
            *in_cmt = true;
            return "\x1b[38;5;75;1m";
        }
    } else {
        if (l->data[i] == '/' && i + 1 < l->len && l->data[i + 1] == '/') {
            *in_cmt = true;
            return "\x1b[38;5;244;3m";
        }
        if (l->data[i] == '#') {
            *tok_end = l->len;
            return "\x1b[38;5;205m";
        }
    }

    if (l->data[i] == '"' || l->data[i] == '\'' || (lang == LANG_MD && l->data[i] == '`')) {
        *in_str = true;
        *str_delim = l->data[i];
        return "\x1b[38;5;114m";
    }

    if ((lang == LANG_FISH || lang == LANG_SH || lang == LANG_MAKE) && l->data[i] == '$') {
        size_t j = i + 1;
        if (j < l->len && (l->data[j] == '{' || l->data[j] == '(')) {
            char close_c = (l->data[j] == '{') ? '}' : ')';
            j++;
            while (j < l->len && l->data[j] != close_c) j++;
            if (j < l->len) j++;
        } else if (j < l->len && (l->data[j] == '@' || l->data[j] == '<' || l->data[j] == '^' || l->data[j] == '*')) {
            j++;
        } else {
            while (j < l->len && (isalnum((unsigned char)l->data[j]) || l->data[j] == '_')) j++;
        }
        *tok_end = j;
        return "\x1b[38;5;81m";
    }

    if ((lang == LANG_FISH || lang == LANG_SH) && l->data[i] == '-' &&
        (i == 0 || isspace((unsigned char)l->data[i - 1])) &&
        i + 1 < l->len && (isalpha((unsigned char)l->data[i + 1]) || l->data[i + 1] == '-')) {
        size_t j = i + 1;
        while (j < l->len && (isalnum((unsigned char)l->data[j]) || l->data[j] == '-' || l->data[j] == '_')) j++;
        *tok_end = j;
        return "\x1b[38;5;81m";
    }

    if (lang == LANG_DATA && i == 0 && l->data[i] == '[') {
        size_t j = i + 1;
        while (j < l->len && l->data[j] != ']') j++;
        if (j < l->len) j++;
        *tok_end = j;
        return "\x1b[38;5;212;1m";
    }

    if (isdigit((unsigned char)l->data[i]) &&
        (i == 0 || !is_word_char((unsigned char)l->data[i - 1]))) {
        size_t j = i;
        while (j < l->len && (isxdigit((unsigned char)l->data[j]) || l->data[j] == 'x' ||
               l->data[j] == 'X' || l->data[j] == '.')) j++;
        *tok_end = j;
        return "\x1b[38;5;215m";
    }

    if (isalpha((unsigned char)l->data[i]) || l->data[i] == '_' || (lang == LANG_MAKE && l->data[i] == '.')) {
        if (i == 0 || !is_word_char((unsigned char)l->data[i - 1])) {
            size_t j = i + 1;
            while (j < l->len && (isalnum((unsigned char)l->data[j]) || l->data[j] == '_')) j++;
            const char *wc = syntax_word_color(lang, l, i, j);
            if (wc) {
                *tok_end = j;
                return wc;
            }
        }
    }

    if (strchr("|>&<=!+*/~", l->data[i]) && !(lang == LANG_C && l->data[i] == '<')) {
        *tok_end = i + 1;
        return "\x1b[38;5;117m";
    }

    return NULL;
}

static void get_active_highlight_pattern(char *out, size_t cap, bool *is_regex) {
    out[0] = '\0';
    *is_regex = false;
    if (E.mode == MODE_SEARCH) {
        snprintf(out, cap, "%s", E.cmd_buf);
        return;
    }
    if (E.mode == MODE_COMMAND) {
        const char *p = E.cmd_buf;
        while (*p == ' ') p++;
        if (p[0] == '/') {
            const char *s = p + 1;
            parse_sub_segment(&s, '/', out, cap);
            *is_regex = true;
            return;
        }
        if (strncmp(p, "%s", 2) == 0 && p[2] != '\0' && !isalnum((unsigned char)p[2])) {
            char delim = p[2];
            const char *s = p + 3;
            parse_sub_segment(&s, delim, out, cap);
            *is_regex = true;
            return;
        }
        if (p[0] == 's' && p[1] != '\0' && !isalnum((unsigned char)p[1]) && strncmp(p, "sp", 2) != 0) {
            char delim = p[1];
            const char *s = p + 2;
            parse_sub_segment(&s, delim, out, cap);
            *is_regex = true;
            return;
        }
    }
    if (E.search_hl_active && E.search_query[0]) {
        snprintf(out, cap, "%s", E.search_query);
    }
}

static size_t line_byte_to_vcol(const Line *l, size_t byte_col) {
    size_t vcol = 0;
    for (size_t i = 0; i < byte_col && i < l->len; ) {
        if (l->data[i] == '\t') {
            vcol += TAB_WIDTH - (vcol % TAB_WIDTH);
            i++;
        } else {
            vcol++;
            i = utf8_next(l->data, l->len, i);
        }
    }
    return vcol;
}

static void preview_jump_to_match_if_hidden(void) {
    char pat[512];
    bool is_re = false;
    get_active_highlight_pattern(pat, sizeof(pat), &is_re);
    (void)is_re;
    if (!pat[0]) return;
    bool icase = pat_is_icase(pat);

    if (E.tree_open && E.tree_focused) {
        int rows = E.screen_rows - 2;
        if (rows < 1) rows = 1;
        size_t end_i = E.tree_off + (size_t)rows;
        if (end_i > E.tree_count) end_i = E.tree_count;
        for (size_t i = E.tree_off; i < end_i; i++) {
            size_t ms = 0, me = 0;
            if (find_in_line(E.tree_items[i].name, 0, pat, icase, &ms, &me)) {
                return;
            }
        }
        for (size_t step = 1; step <= E.tree_count; step++) {
            size_t idx = (E.search_orig_tree_sel + step) % E.tree_count;
            size_t ms = 0, me = 0;
            if (find_in_line(E.tree_items[idx].name, 0, pat, icase, &ms, &me)) {
                E.tree_sel = idx;
                return;
            }
        }
        return;
    }

    WinNode *w = E.cur_win;
    if (!w || !w->buf) return;
    Buffer *b = w->buf;
    int text_rows = (w->height > 1) ? (w->height - 1) : 1;
    int gw = gutter_width(b);
    int text_cols = (w->width > gw) ? (w->width - gw) : 1;

    size_t vis_end = w->row_off + (size_t)text_rows;
    if (vis_end > b->num_lines) vis_end = b->num_lines;
    for (size_t r = w->row_off; r < vis_end; r++) {
        Line *l = &b->lines[r];
        size_t off = 0, ms = 0, me = 0;
        while (off <= l->len && find_in_line(l->data, off, pat, icase, &ms, &me)) {
            size_t vc = line_byte_to_vcol(l, ms);
            if (vc >= w->col_off && vc < w->col_off + (size_t)text_cols) {
                return;
            }
            off = (me > ms) ? me : ms + 1;
        }
    }

    size_t start_r = E.search_orig_row;
    if (start_r >= b->num_lines) start_r = 0;
    for (size_t step = 0; step <= b->num_lines; step++) {
        size_t r = (start_r + step) % b->num_lines;
        Line *l = &b->lines[r];
        size_t off = (step == 0 && E.search_orig_col < l->len) ? E.search_orig_col : 0;
        size_t ms = 0, me = 0;
        if (find_in_line(l->data, off, pat, icase, &ms, &me)) {
            w->row = r;
            w->col = ms;
            w->pref_col = ms;
            return;
        }
    }
}

static int diag_severity_for_line(size_t line) {
    int best = 0;
    for (size_t i = 0; i < E.lsp_num_diags; i++) {
        if (E.lsp_diags[i].line == line) {
            if (best == 0 || E.lsp_diags[i].severity < best) best = E.lsp_diags[i].severity;
        }
    }
    return best;
}

static int gutter_width(const Buffer *b) {
    int digits = 1;
    size_t n = b->num_lines;
    while (n >= 10) { n /= 10; digits++; }
    if (digits < 3) digits = 3;
    return digits + 2;
}

static bool is_cell_selected(const WinNode *w, size_t r, size_t c) {
    if (w != E.cur_win) return false;
    if (E.mode == MODE_VISUAL_LINE) {
        size_t sr, er;
        visual_line_bounds(&sr, &er);
        return r >= sr && r <= er;
    }
    if (E.mode == MODE_VISUAL) {
        size_t sr, sc, er, ec;
        visual_char_bounds(&sr, &sc, &er, &ec);
        if (r < sr || r > er) return false;
        if (sr == er) return c >= sc && c <= ec;
        if (r == sr) return c >= sc;
        if (r == er) return c <= ec;
        return true;
    }
    return false;
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static bool color_literal_at(const Line *l, size_t pos, size_t *out_end, int *out_r, int *out_g, int *out_b) {
    if (!l || pos >= l->len) return false;
    const char *s = l->data;
    size_t len = l->len;

    if (s[pos] == '#') {
        if (pos > 0 && isalnum((unsigned char)s[pos - 1])) return false;
        size_t j = pos + 1;
        while (j < len && isxdigit((unsigned char)s[j])) j++;
        size_t dlen = j - (pos + 1);
        if (j < len && isalnum((unsigned char)s[j])) return false;
        if (dlen == 3) {
            int r = hex_val(s[pos + 1]);
            int g = hex_val(s[pos + 2]);
            int b = hex_val(s[pos + 3]);
            *out_r = r * 17;
            *out_g = g * 17;
            *out_b = b * 17;
            *out_end = j;
            return true;
        }
        if (dlen == 6 || dlen == 8) {
            *out_r = hex_val(s[pos + 1]) * 16 + hex_val(s[pos + 2]);
            *out_g = hex_val(s[pos + 3]) * 16 + hex_val(s[pos + 4]);
            *out_b = hex_val(s[pos + 5]) * 16 + hex_val(s[pos + 6]);
            *out_end = j;
            return true;
        }
        return false;
    }

    if ((s[pos] == 'r' || s[pos] == 'R') && pos + 4 < len) {
        if (pos > 0 && is_word_char((unsigned char)s[pos - 1])) return false;
        bool is_rgba = false;
        size_t p = pos;
        if (strncasecmp(s + pos, "rgba", 4) == 0) {
            is_rgba = true;
            p = pos + 4;
        } else if (strncasecmp(s + pos, "rgb", 3) == 0) {
            p = pos + 3;
        } else {
            return false;
        }
        while (p < len && s[p] == ' ') p++;
        if (p >= len || s[p] != '(') return false;
        p++;
        int vals[3] = {0, 0, 0};
        for (int k = 0; k < 3; k++) {
            while (p < len && s[p] == ' ') p++;
            if (p >= len || !isdigit((unsigned char)s[p])) return false;
            long v = 0;
            while (p < len && isdigit((unsigned char)s[p])) {
                v = v * 10 + (s[p] - '0');
                if (v > 255) return false;
                p++;
            }
            vals[k] = (int)v;
            while (p < len && s[p] == ' ') p++;
            if (k < 2) {
                if (p >= len || s[p] != ',') return false;
                p++;
            }
        }
        if (is_rgba) {
            while (p < len && s[p] == ' ') p++;
            if (p < len && s[p] == ',') {
                p++;
                while (p < len && s[p] != ')') {
                    if (s[p] == '\0' || s[p] == '(') return false;
                    p++;
                }
            }
        }
        while (p < len && s[p] == ' ') p++;
        if (p >= len || s[p] != ')') return false;
        *out_r = vals[0];
        *out_g = vals[1];
        *out_b = vals[2];
        *out_end = p + 1;
        return true;
    }
    return false;
}

static void line_pos_to_wrap_coords(const Line *l, size_t byte_col, int text_cols,
                                    size_t *out_wrow, int *out_wcol) {
    if (text_cols < 1) text_cols = 1;
    if (byte_col > l->len) byte_col = l->len;
    size_t wrow = 0;
    int wcol = 0;
    size_t vcol = 0;
    size_t swatch_at = (size_t)-1;
    for (size_t i = 0; i < byte_col; ) {
        if (i == swatch_at) {
            for (int k = 0; k < 2; k++) {
                if (wcol >= text_cols) {
                    wrow++;
                    wcol = 0;
                }
                wcol++;
            }
            swatch_at = (size_t)-1;
        }
        size_t cend = 0;
        int cr = 0, cg = 0, cb = 0;
        if (swatch_at == (size_t)-1 && color_literal_at(l, i, &cend, &cr, &cg, &cb)) {
            swatch_at = cend;
        }
        if (l->data[i] == '\t') {
            size_t adv = TAB_WIDTH - (vcol % TAB_WIDTH);
            for (size_t s = 0; s < adv; s++) {
                if (wcol >= text_cols) {
                    wrow++;
                    wcol = 0;
                }
                wcol++;
                vcol++;
            }
            i++;
        } else {
            if (wcol >= text_cols) {
                wrow++;
                wcol = 0;
            }
            wcol++;
            vcol++;
            i = utf8_next(l->data, l->len, i);
        }
    }
    if (wcol >= text_cols) {
        wrow++;
        wcol = 0;
    }
    *out_wrow = wrow;
    *out_wcol = wcol;
}

static size_t line_wrap_rows(const Line *l, int text_cols) {
    if (text_cols < 1) text_cols = 1;
    if (l->len == 0) return 1;
    size_t wrow = 0;
    int wcol = 0;
    size_t vcol = 0;
    size_t swatch_at = (size_t)-1;
    for (size_t i = 0; i < l->len; ) {
        if (i == swatch_at) {
            for (int k = 0; k < 2; k++) {
                if (wcol >= text_cols) {
                    wrow++;
                    wcol = 0;
                }
                wcol++;
            }
            swatch_at = (size_t)-1;
        }
        size_t cend = 0;
        int cr = 0, cg = 0, cb = 0;
        if (swatch_at == (size_t)-1 && color_literal_at(l, i, &cend, &cr, &cg, &cb)) {
            swatch_at = cend;
        }
        if (l->data[i] == '\t') {
            size_t adv = TAB_WIDTH - (vcol % TAB_WIDTH);
            for (size_t s = 0; s < adv; s++) {
                if (wcol >= text_cols) {
                    wrow++;
                    wcol = 0;
                }
                wcol++;
                vcol++;
            }
            i++;
        } else {
            if (wcol >= text_cols) {
                wrow++;
                wcol = 0;
            }
            wcol++;
            vcol++;
            i = utf8_next(l->data, l->len, i);
        }
    }
    if (swatch_at == l->len) {
        for (int k = 0; k < 2; k++) {
            if (wcol >= text_cols) {
                wrow++;
                wcol = 0;
            }
            wcol++;
        }
    }
    return wrow + 1;
}

static void scroll_window(WinNode *w, EditorMode mode) {
    (void)mode;
    int text_rows = w->height - 1;
    if (text_rows < 1) text_rows = 1;
    int gw = gutter_width(w->buf);
    int text_cols = w->width - gw;
    if (text_cols < 1) text_cols = 1;

    w->col_off = 0;
    if (w->row < w->row_off) {
        w->row_off = w->row;
        w->sub_row_off = 0;
    }

    size_t cwrow = 0;
    int cwcol = 0;
    line_pos_to_wrap_coords(&w->buf->lines[w->row], w->col, text_cols, &cwrow, &cwcol);

    if (w->row == w->row_off && cwrow < w->sub_row_off) {
        w->sub_row_off = cwrow;
    }

    while (w->row_off < w->row) {
        size_t y_dist = cwrow;
        size_t first_rows = line_wrap_rows(&w->buf->lines[w->row_off], text_cols);
        size_t first_vis = (first_rows > w->sub_row_off) ? (first_rows - w->sub_row_off) : 0;
        y_dist += first_vis;
        for (size_t r = w->row_off + 1; r < w->row; r++) {
            y_dist += line_wrap_rows(&w->buf->lines[r], text_cols);
            if (y_dist >= (size_t)text_rows) break;
        }
        if (y_dist < (size_t)text_rows) break;
        w->row_off++;
        w->sub_row_off = 0;
    }

    if (w->row_off == w->row) {
        if (cwrow < w->sub_row_off) w->sub_row_off = cwrow;
        if (cwrow >= w->sub_row_off + (size_t)text_rows) {
            w->sub_row_off = cwrow - (size_t)text_rows + 1;
        }
    } else {
        w->sub_row_off = 0;
    }
}

static void render_window(ABuf *ab, WinNode *node) {
    if (!node) return;
    if (node->type == SPLIT_V) {
        render_window(ab, node->first);
        render_window(ab, node->second);
        int div_col = node->first->left + node->first->width + 1;
        for (int r = 0; r < node->height; r++) {
            ab_printf(ab, "\x1b[%d;%dH\x1b[38;5;61m│\x1b[0m", node->top + r + 1, div_col);
        }
        return;
    }
    if (node->type == SPLIT_H) {
        render_window(ab, node->first);
        render_window(ab, node->second);
        return;
    }

    WinNode *w = node;
    Buffer *b = w->buf;
    EditorMode eff_mode = (w == E.cur_win) ? E.mode : MODE_NORMAL;
    scroll_window(w, eff_mode);

    int text_rows = w->height - 1;
    int gw = gutter_width(b);
    int text_cols = w->width - gw;
    if (text_cols < 1) text_cols = 1;

    int y = 0;
    size_t filerow = w->row_off;
    size_t skip_sub = w->sub_row_off;
    while (y < text_rows) {
        if (filerow >= b->num_lines) {
            ab_printf(ab, "\x1b[%d;%dH", w->top + y + 1, w->left + 1);
            ab_append(ab, "\x1b[38;5;60m~", 12);
            for (int k = 1; k < w->width; k++) ab_append(ab, " ", 1);
            ab_append(ab, "\x1b[0m", 4);
            y++;
            filerow++;
            continue;
        }

        Line *l = &b->lines[filerow];
        char hl_pat[512];
        bool hl_re_mode = false;
        get_active_highlight_pattern(hl_pat, sizeof(hl_pat), &hl_re_mode);
        (void)hl_re_mode;
        bool has_hl = (w == E.cur_win && hl_pat[0] != '\0');
        size_t hl_spans[64][2];
        int hl_count = 0;
        if (has_hl) {
            size_t hoff = 0, ms = 0, me = 0;
            while (hoff <= l->len && hl_count < 64 &&
                   find_in_line(l->data, hoff, hl_pat, pat_is_icase(hl_pat), &ms, &me)) {
                if (me > ms) {
                    hl_spans[hl_count][0] = ms;
                    hl_spans[hl_count][1] = me;
                    hl_count++;
                    hoff = me;
                } else {
                    hoff = ms + 1;
                }
            }
        }

        bool is_cur_line = (w == E.cur_win && filerow == w->row);
        const char *line_bg = is_cur_line ? "\x1b[48;5;236m" : "";
        size_t line_bg_len = is_cur_line ? 11 : 0;

        size_t sub_row = 0;
        int printed_cols = 0;
        size_t vcol = 0;
        size_t i = 0;
        FileLang lang = detect_buf_lang(b);
        bool in_sel = false;
        bool in_str = false;
        char str_delim = 0;
        bool in_cmt = false;
        size_t tok_end = 0;
        const char *cur_col = NULL;
        bool row_started = false;
        size_t swatch_at = (size_t)-1;
        int sw_r = 0, sw_g = 0, sw_b = 0;

        if (skip_sub == 0) {
            ab_printf(ab, "\x1b[%d;%dH", w->top + y + 1, w->left + 1);
            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
            int dsev = (E.lsp_active && w == E.cur_win) ? diag_severity_for_line(filerow) : 0;
            char gm = (b->git_marks && filerow < b->git_marks_cap) ? b->git_marks[filerow] : 0;
            if (dsev == 1) ab_str(ab, "\x1b[31;1mE\x1b[0m");
            else if (dsev == 2) ab_str(ab, "\x1b[33mW\x1b[0m");
            else if (gm == '+') ab_str(ab, "\x1b[38;5;77;1m+\x1b[0m");
            else if (gm == '~') ab_str(ab, "\x1b[38;5;75;1m~\x1b[0m");
            else if (gm == '-') ab_str(ab, "\x1b[38;5;203;1m-\x1b[0m");
            else ab_str(ab, " ");
            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
            const char *num_col = is_cur_line ? "\x1b[38;5;220;1m" : "\x1b[38;5;243m";
            ab_printf(ab, "%s%*zu \x1b[0m", num_col, gw - 2, filerow + 1);
            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
            row_started = true;
        }

        while (i < l->len && y < text_rows) {
            if (i == swatch_at) {
                for (int k = 0; k < 2 && y < text_rows; k++) {
                    if (printed_cols >= text_cols) {
                        if (sub_row >= skip_sub) {
                            if (in_sel) { ab_append(ab, "\x1b[0m", 4); in_sel = false; }
                            else if (is_cur_line) ab_append(ab, "\x1b[0m", 4);
                            y++;
                            if (y >= text_rows) break;
                        }
                        sub_row++;
                        printed_cols = 0;
                        row_started = false;
                    }
                    if (sub_row >= skip_sub) {
                        if (!row_started) {
                            ab_printf(ab, "\x1b[%d;%dH", w->top + y + 1, w->left + 1);
                            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                            for (int g = 0; g < gw; g++) ab_append(ab, " ", 1);
                            row_started = true;
                        }
                        if (in_sel) {
                            ab_append(ab, "\x1b[0m", 4);
                            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                            in_sel = false;
                        }
                        if (k == 0) {
                            ab_append(ab, " ", 1);
                        } else {
                            ab_printf(ab, "\x1b[38;2;%d;%d;%dm\xe2\x96\xa0\x1b[0m", sw_r, sw_g, sw_b);
                            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                        }
                    }
                    printed_cols++;
                }
                swatch_at = (size_t)-1;
                if (y >= text_rows) break;
            }
            if (swatch_at == (size_t)-1) {
                size_t cend = 0;
                int cr = 0, cg = 0, cb = 0;
                if (color_literal_at(l, i, &cend, &cr, &cg, &cb)) {
                    swatch_at = cend;
                    sw_r = cr; sw_g = cg; sw_b = cb;
                }
            }
            bool sel = is_cell_selected(w, filerow, i);
            bool hl = false;
            for (int h = 0; h < hl_count; h++) {
                if (i >= hl_spans[h][0] && i < hl_spans[h][1]) { hl = true; break; }
            }
            size_t next_i = utf8_next(l->data, l->len, i);
            if (i >= tok_end && !in_str && !in_cmt) cur_col = NULL;
            const char *scol = syntax_color_at(lang, l, i, &in_str, &str_delim, &in_cmt, &tok_end);
            if (scol) cur_col = scol;
            else if (in_str && i >= tok_end) cur_col = "\x1b[38;5;114m";

            if (l->data[i] == '\t') {
                size_t adv = TAB_WIDTH - (vcol % TAB_WIDTH);
                for (size_t s = 0; s < adv && y < text_rows; s++) {
                    if (printed_cols >= text_cols) {
                        if (sub_row >= skip_sub) {
                            if (in_sel) { ab_append(ab, "\x1b[0m", 4); in_sel = false; }
                            else if (is_cur_line) ab_append(ab, "\x1b[0m", 4);
                            y++;
                            if (y >= text_rows) break;
                        }
                        sub_row++;
                        printed_cols = 0;
                        row_started = false;
                    }
                    if (sub_row >= skip_sub) {
                        if (!row_started) {
                            ab_printf(ab, "\x1b[%d;%dH", w->top + y + 1, w->left + 1);
                            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                            for (int g = 0; g < gw; g++) ab_append(ab, " ", 1);
                            row_started = true;
                        }
                        if (sel && !in_sel) { ab_append(ab, "\x1b[48;5;24;38;5;255m", 19); in_sel = true; }
                        else if (!sel && in_sel) {
                            ab_append(ab, "\x1b[0m", 4);
                            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                            in_sel = false;
                        }
                        if (!sel && hl) ab_append(ab, "\x1b[48;5;220;38;5;232;1m", 22);
                        ab_append(ab, " ", 1);
                        if (!sel && hl) {
                            ab_append(ab, "\x1b[0m", 4);
                            if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                        }
                    }
                    printed_cols++;
                    vcol++;
                }
            } else {
                if (printed_cols >= text_cols) {
                    if (sub_row >= skip_sub) {
                        if (in_sel) { ab_append(ab, "\x1b[0m", 4); in_sel = false; }
                        else if (is_cur_line) ab_append(ab, "\x1b[0m", 4);
                        y++;
                        if (y >= text_rows) break;
                    }
                    sub_row++;
                    printed_cols = 0;
                    row_started = false;
                }
                if (sub_row >= skip_sub) {
                    if (!row_started) {
                        ab_printf(ab, "\x1b[%d;%dH", w->top + y + 1, w->left + 1);
                        if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                        for (int g = 0; g < gw; g++) ab_append(ab, " ", 1);
                        row_started = true;
                    }
                    if (sel && !in_sel) { ab_append(ab, "\x1b[48;5;24;38;5;255m", 19); in_sel = true; }
                    else if (!sel && in_sel) {
                        ab_append(ab, "\x1b[0m", 4);
                        if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                        in_sel = false;
                    }
                    if (!sel && hl) ab_append(ab, "\x1b[48;5;220;38;5;232;1m", 22);
                    else if (!sel && cur_col) ab_append(ab, cur_col, strlen(cur_col));
                    if (next_i - i == 1 && (((unsigned char)l->data[i] < 0x20) || (unsigned char)l->data[i] == 0x7f)) {
                        ab_append(ab, ".", 1);
                    } else {
                        ab_append(ab, l->data + i, next_i - i);
                    }
                    if (!sel && (hl || cur_col)) {
                        ab_append(ab, "\x1b[0m", 4);
                        if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                    }
                }
                printed_cols++;
                vcol++;
            }
            i = next_i;
        }

        if (swatch_at == l->len && y < text_rows) {
            for (int k = 0; k < 2 && y < text_rows; k++) {
                if (printed_cols >= text_cols) {
                    if (sub_row >= skip_sub) {
                        if (in_sel) { ab_append(ab, "\x1b[0m", 4); in_sel = false; }
                        else if (is_cur_line) ab_append(ab, "\x1b[0m", 4);
                        y++;
                        if (y >= text_rows) break;
                    }
                    sub_row++;
                    printed_cols = 0;
                    row_started = false;
                }
                if (sub_row >= skip_sub) {
                    if (!row_started) {
                        ab_printf(ab, "\x1b[%d;%dH", w->top + y + 1, w->left + 1);
                        if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                        for (int g = 0; g < gw; g++) ab_append(ab, " ", 1);
                        row_started = true;
                    }
                    if (in_sel) {
                        ab_append(ab, "\x1b[0m", 4);
                        if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                        in_sel = false;
                    }
                    if (k == 0) {
                        ab_append(ab, " ", 1);
                    } else {
                        ab_printf(ab, "\x1b[38;2;%d;%d;%dm\xe2\x96\xa0\x1b[0m", sw_r, sw_g, sw_b);
                        if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                    }
                }
                printed_cols++;
            }
        }
        if (y < text_rows) {
            if (!row_started) {
                ab_printf(ab, "\x1b[%d;%dH", w->top + y + 1, w->left + 1);
                if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                for (int g = 0; g < gw; g++) ab_append(ab, " ", 1);
            }
            if (w == E.cur_win && E.mode == MODE_VISUAL_LINE && is_cell_selected(w, filerow, 0) && printed_cols == 0) {
                ab_append(ab, "\x1b[48;5;24;38;5;255m \x1b[0m", 24);
                if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
                printed_cols = 1;
                in_sel = false;
            }
            if (in_sel) {
                ab_append(ab, "\x1b[0m", 4);
                if (is_cur_line) ab_append(ab, line_bg, line_bg_len);
            }
            for (int k = printed_cols; k < text_cols; k++) {
                ab_append(ab, " ", 1);
            }
            if (is_cur_line) ab_append(ab, "\x1b[0m", 4);
            y++;
        } else if (in_sel || is_cur_line) {
            ab_append(ab, "\x1b[0m", 4);
        }

        filerow++;
        skip_sub = 0;
    }

    int srow = w->top + text_rows + 1;
    ab_printf(ab, "\x1b[%d;%dH", srow, w->left + 1);
    bool active_ed = (w == E.cur_win && !E.term_focused && !E.tree_focused);
    const char *mstr = "NORMAL";
    const char *mcol = "\x1b[48;5;63;38;5;231;1m";
    if (active_ed) {
        switch (E.mode) {
            case MODE_INSERT: mstr = "INSERT"; mcol = "\x1b[48;5;35;38;5;231;1m"; break;
            case MODE_VISUAL: mstr = "VISUAL"; mcol = "\x1b[48;5;134;38;5;231;1m"; break;
            case MODE_VISUAL_LINE: mstr = "V-LINE"; mcol = "\x1b[48;5;134;38;5;231;1m"; break;
            case MODE_COMMAND: mstr = "COMMAND"; mcol = "\x1b[48;5;208;38;5;232;1m"; break;
            case MODE_SEARCH: mstr = "SEARCH"; mcol = "\x1b[48;5;208;38;5;232;1m"; break;
            default: mstr = "NORMAL"; mcol = "\x1b[48;5;63;38;5;231;1m"; break;
        }
    } else {
        mcol = "\x1b[48;5;238;38;5;248m";
    }

    char mode_seg[32], file_seg[256], right_st[64];
    snprintf(mode_seg, sizeof(mode_seg), " %s ", mstr);
    const char *fname = (b->filename && b->filename[0]) ? b->filename : "[No Name]";
    if (b->git_branch[0]) snprintf(file_seg, sizeof(file_seg), " (%s) %s%s", b->git_branch, fname, b->dirty ? " [+]" : "");
    else snprintf(file_seg, sizeof(file_seg), " %s%s", fname, b->dirty ? " [+]" : "");
    int pct = (b->num_lines > 0) ? (int)(((w->row + 1) * 100) / b->num_lines) : 100;
    snprintf(right_st, sizeof(right_st), " %zu:%zu (%d%%) ", w->row + 1, w->col + 1, pct);

    int mlen = (int)strlen(mode_seg);
    int flen = (int)strlen(file_seg);
    int rlen = (int)strlen(right_st);
    if (mlen > w->width) mlen = w->width;
    ab_append(ab, mcol, strlen(mcol));
    ab_append(ab, mode_seg, (size_t)mlen);
    const char *fcol = active_ed ? "\x1b[0;38;5;254m" : "\x1b[0;38;5;245m";
    ab_append(ab, fcol, strlen(fcol));
    if (mlen + flen > w->width) flen = w->width - mlen;
    if (flen > 0) ab_append(ab, file_seg, (size_t)flen);
    int used = mlen + (flen > 0 ? flen : 0);
    int pad = w->width - used - rlen;
    if (pad > 0) {
        for (int k = 0; k < pad; k++) ab_append(ab, " ", 1);
        const char *rcol = active_ed ? "\x1b[0;38;5;222m" : "\x1b[0;38;5;245m";
        ab_append(ab, rcol, strlen(rcol));
        ab_append(ab, right_st, (size_t)rlen);
    } else {
        for (int k = used; k < w->width; k++) ab_append(ab, " ", 1);
    }
    ab_append(ab, "\x1b[0m", 4);
}

static void term_clear_cell(int y, int x) {
    if (!E.term_cells || y < 0 || y >= E.term_rows || x < 0 || x >= E.term_cols) return;
    size_t idx = (size_t)y * (size_t)E.term_cols + (size_t)x;
    E.term_cells[idx].ch[0] = ' ';
    E.term_cells[idx].ch[1] = '\0';
    E.term_cells[idx].fg = -1;
    E.term_cells[idx].bg = -1;
    E.term_cells[idx].bold = false;
}

static void term_free_grid(void) {
    free(E.term_cells);
    E.term_cells = NULL;
}

static void term_alloc_grid(int rows, int cols) {
    term_free_grid();
    E.term_rows = rows > 1 ? rows : 2;
    E.term_cols = cols > 4 ? cols : 4;
    size_t total = (size_t)E.term_rows * (size_t)E.term_cols;
    E.term_cells = calloc(total, sizeof(*E.term_cells));
    if (!E.term_cells) die("calloc");
    for (int y = 0; y < E.term_rows; y++) {
        for (int x = 0; x < E.term_cols; x++) {
            term_clear_cell(y, x);
        }
    }
    E.term_cx = 0;
    E.term_cy = 0;
    E.term_fg = -1;
    E.term_bg = -1;
    E.term_bold = false;
    E.term_esc_state = 0;
    E.term_esc_len = 0;
    E.term_utf8_len = 0;
    E.term_utf8_need = 0;
}

static void term_close(void) {
    if (E.term_open) {
        if (E.term_fd >= 0) close(E.term_fd);
        if (E.term_pid > 0) {
            kill(E.term_pid, SIGTERM);
            waitpid(E.term_pid, NULL, WNOHANG);
        }
        E.term_fd = -1;
        E.term_pid = -1;
        E.term_open = false;
        E.term_focused = false;
        term_free_grid();
    }
}

static void term_scroll_up(int count) {
    if (!E.term_cells || E.term_rows <= 0) return;
    if (count <= 0) count = 1;
    if (count >= E.term_rows) {
        for (int y = 0; y < E.term_rows; y++)
            for (int x = 0; x < E.term_cols; x++) term_clear_cell(y, x);
        return;
    }
    size_t move_rows = (size_t)(E.term_rows - count);
    memmove(E.term_cells, E.term_cells + (size_t)count * (size_t)E.term_cols,
            move_rows * (size_t)E.term_cols * sizeof(*E.term_cells));
    for (int y = E.term_rows - count; y < E.term_rows; y++) {
        for (int x = 0; x < E.term_cols; x++) term_clear_cell(y, x);
    }
}

static void term_scroll_down(int count) {
    if (!E.term_cells || E.term_rows <= 0) return;
    if (count <= 0) count = 1;
    if (count >= E.term_rows) {
        for (int y = 0; y < E.term_rows; y++)
            for (int x = 0; x < E.term_cols; x++) term_clear_cell(y, x);
        return;
    }
    size_t move_rows = (size_t)(E.term_rows - count);
    memmove(E.term_cells + (size_t)count * (size_t)E.term_cols, E.term_cells,
            move_rows * (size_t)E.term_cols * sizeof(*E.term_cells));
    for (int y = 0; y < count; y++) {
        for (int x = 0; x < E.term_cols; x++) term_clear_cell(y, x);
    }
}

static void term_put_glyph(const char *g, size_t glen) {
    if (!E.term_cells) return;
    if (E.term_cx >= E.term_cols) {
        E.term_cx = 0;
        E.term_cy++;
        if (E.term_cy >= E.term_rows) {
            term_scroll_up(1);
            E.term_cy = E.term_rows - 1;
        }
    }
    size_t idx = (size_t)E.term_cy * (size_t)E.term_cols + (size_t)E.term_cx;
    if (glen > 4) glen = 4;
    memcpy(E.term_cells[idx].ch, g, glen);
    E.term_cells[idx].ch[glen] = '\0';
    E.term_cells[idx].fg = E.term_fg;
    E.term_cells[idx].bg = E.term_bg;
    E.term_cells[idx].bold = E.term_bold;
    E.term_cx++;
}

static void term_handle_sgr(const int *p, int np) {
    if (np == 0) {
        E.term_fg = -1;
        E.term_bg = -1;
        E.term_bold = false;
        return;
    }
    for (int i = 0; i < np; i++) {
        int v = p[i];
        if (v == 0) { E.term_fg = -1; E.term_bg = -1; E.term_bold = false; }
        else if (v == 1) E.term_bold = true;
        else if (v == 22) E.term_bold = false;
        else if (v >= 30 && v <= 37) E.term_fg = v - 30;
        else if (v == 39) E.term_fg = -1;
        else if (v >= 40 && v <= 47) E.term_bg = v - 40;
        else if (v == 49) E.term_bg = -1;
        else if (v >= 90 && v <= 97) E.term_fg = (v - 90) + 8;
        else if (v >= 100 && v <= 107) E.term_bg = (v - 100) + 8;
        else if (v == 38 && i + 2 < np && p[i + 1] == 5) { E.term_fg = p[i + 2]; i += 2; }
        else if (v == 48 && i + 2 < np && p[i + 1] == 5) { E.term_bg = p[i + 2]; i += 2; }
        else if (v == 38 && i + 4 < np && p[i + 1] == 2) { i += 4; }
        else if (v == 48 && i + 4 < np && p[i + 1] == 2) { i += 4; }
    }
}

static void term_exec_csi(char final_ch) {
    E.term_esc_buf[E.term_esc_len] = '\0';
    const char *s = E.term_esc_buf;
    char prefix = 0;
    if (*s == '?' || *s == '>' || *s == '=' || *s == '!') prefix = *s++;

    int p[16] = {0};
    int np = 0;
    bool in_num = false;
    while (*s && np < 16) {
        if (*s >= '0' && *s <= '9') {
            if (!in_num) { p[np] = 0; in_num = true; }
            p[np] = p[np] * 10 + (*s - '0');
        } else if (*s == ';' || *s == ':') {
            if (!in_num) p[np] = 0;
            np++;
            in_num = false;
        }
        s++;
    }
    if (in_num && np < 16) np++;

    int p1 = (np >= 1 && p[0] > 0) ? p[0] : 1;
    int p2 = (np >= 2 && p[1] > 0) ? p[1] : 1;

    if (prefix == '>' && final_ch == 'c' && E.term_fd >= 0) {
        ssize_t r = write(E.term_fd, "\x1b[>0;10;1c", 11);
        (void)r;
        return;
    }
    if (prefix) return;

    switch (final_ch) {
        case 'A':
            E.term_cy -= p1;
            if (E.term_cy < 0) E.term_cy = 0;
            break;
        case 'B':
            E.term_cy += p1;
            if (E.term_cy >= E.term_rows) E.term_cy = E.term_rows - 1;
            break;
        case 'C':
            E.term_cx += p1;
            if (E.term_cx >= E.term_cols) E.term_cx = E.term_cols - 1;
            break;
        case 'D':
            E.term_cx -= p1;
            if (E.term_cx < 0) E.term_cx = 0;
            break;
        case 'E':
            E.term_cy += p1;
            if (E.term_cy >= E.term_rows) E.term_cy = E.term_rows - 1;
            E.term_cx = 0;
            break;
        case 'F':
            E.term_cy -= p1;
            if (E.term_cy < 0) E.term_cy = 0;
            E.term_cx = 0;
            break;
        case 'G':
            E.term_cx = p1 - 1;
            if (E.term_cx < 0) E.term_cx = 0;
            if (E.term_cx >= E.term_cols) E.term_cx = E.term_cols - 1;
            break;
        case 'd':
            E.term_cy = p1 - 1;
            if (E.term_cy < 0) E.term_cy = 0;
            if (E.term_cy >= E.term_rows) E.term_cy = E.term_rows - 1;
            break;
        case 'H':
        case 'f':
            E.term_cy = p1 - 1;
            E.term_cx = p2 - 1;
            if (E.term_cy < 0) E.term_cy = 0;
            if (E.term_cy >= E.term_rows) E.term_cy = E.term_rows - 1;
            if (E.term_cx < 0) E.term_cx = 0;
            if (E.term_cx >= E.term_cols) E.term_cx = E.term_cols - 1;
            break;
        case 'J': {
            int mode = (np >= 1) ? p[0] : 0;
            if (mode == 0) {
                for (int x = E.term_cx; x < E.term_cols; x++) term_clear_cell(E.term_cy, x);
                for (int y = E.term_cy + 1; y < E.term_rows; y++)
                    for (int x = 0; x < E.term_cols; x++) term_clear_cell(y, x);
            } else if (mode == 1) {
                for (int y = 0; y < E.term_cy; y++)
                    for (int x = 0; x < E.term_cols; x++) term_clear_cell(y, x);
                for (int x = 0; x <= E.term_cx && x < E.term_cols; x++) term_clear_cell(E.term_cy, x);
            } else if (mode == 2 || mode == 3) {
                for (int y = 0; y < E.term_rows; y++)
                    for (int x = 0; x < E.term_cols; x++) term_clear_cell(y, x);
            }
            break;
        }
        case 'K': {
            int mode = (np >= 1) ? p[0] : 0;
            if (mode == 0) {
                for (int x = E.term_cx; x < E.term_cols; x++) term_clear_cell(E.term_cy, x);
            } else if (mode == 1) {
                for (int x = 0; x <= E.term_cx && x < E.term_cols; x++) term_clear_cell(E.term_cy, x);
            } else if (mode == 2) {
                for (int x = 0; x < E.term_cols; x++) term_clear_cell(E.term_cy, x);
            }
            break;
        }
        case 'P': {
            int cnt = p1;
            if (E.term_cx + cnt > E.term_cols) cnt = E.term_cols - E.term_cx;
            size_t row_off = (size_t)E.term_cy * (size_t)E.term_cols;
            for (int x = E.term_cx; x < E.term_cols - cnt; x++) {
                E.term_cells[row_off + (size_t)x] = E.term_cells[row_off + (size_t)(x + cnt)];
            }
            for (int x = E.term_cols - cnt; x < E.term_cols; x++) term_clear_cell(E.term_cy, x);
            break;
        }
        case '@': {
            int cnt = p1;
            if (E.term_cx + cnt > E.term_cols) cnt = E.term_cols - E.term_cx;
            size_t row_off = (size_t)E.term_cy * (size_t)E.term_cols;
            for (int x = E.term_cols - 1; x >= E.term_cx + cnt; x--) {
                E.term_cells[row_off + (size_t)x] = E.term_cells[row_off + (size_t)(x - cnt)];
            }
            for (int x = E.term_cx; x < E.term_cx + cnt; x++) term_clear_cell(E.term_cy, x);
            break;
        }
        case 'X': {
            int cnt = p1;
            for (int x = E.term_cx; x < E.term_cx + cnt && x < E.term_cols; x++) {
                term_clear_cell(E.term_cy, x);
            }
            break;
        }
        case 'S':
            term_scroll_up(p1);
            break;
        case 'T':
            term_scroll_down(p1);
            break;
        case 'm':
            term_handle_sgr(p, np);
            break;
        case 's':
            E.term_saved_cx = E.term_cx;
            E.term_saved_cy = E.term_cy;
            break;
        case 'u':
            E.term_cx = E.term_saved_cx;
            E.term_cy = E.term_saved_cy;
            break;
        case 'c':
            if (E.term_fd >= 0) {
                ssize_t r = write(E.term_fd, "\x1b[?62;c", 7);
                (void)r;
            }
            break;
        case 'n':
            if (E.term_fd >= 0) {
                if (np >= 1 && p[0] == 6) {
                    char dsr[32];
                    int dl = snprintf(dsr, sizeof(dsr), "\x1b[%d;%dR", E.term_cy + 1, E.term_cx + 1);
                    if (dl > 0) { ssize_t r = write(E.term_fd, dsr, (size_t)dl); (void)r; }
                } else if (np >= 1 && p[0] == 5) {
                    ssize_t r = write(E.term_fd, "\x1b[0n", 4);
                    (void)r;
                }
            }
            break;
    }
}

static void term_feed(const char *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (E.term_esc_state == 0) {
            if (c == 27) {
                E.term_esc_state = 1;
                E.term_esc_len = 0;
                E.term_utf8_len = 0;
                E.term_utf8_need = 0;
            } else if (c == '\r') {
                E.term_cx = 0;
            } else if (c == '\n') {
                E.term_cy++;
                if (E.term_cy >= E.term_rows) {
                    term_scroll_up(1);
                    E.term_cy = E.term_rows - 1;
                }
            } else if (c == '\b' || c == 127) {
                if (E.term_cx > 0) E.term_cx--;
            } else if (c == '\t') {
                int next = (E.term_cx + 4) & ~3;
                while (E.term_cx < next && E.term_cx < E.term_cols) {
                    term_put_glyph(" ", 1);
                }
            } else if (c >= 32 && c < 127) {
                char g[2] = {(char)c, '\0'};
                term_put_glyph(g, 1);
            } else if (c >= 0xC0) {
                E.term_utf8_buf[0] = c;
                E.term_utf8_len = 1;
                E.term_utf8_need = (int)utf8_char_len(c);
            } else if ((c & 0xC0) == 0x80 && E.term_utf8_need > 0) {
                if (E.term_utf8_len < 4) E.term_utf8_buf[E.term_utf8_len++] = c;
                if (E.term_utf8_len >= E.term_utf8_need) {
                    term_put_glyph((const char *)E.term_utf8_buf, (size_t)E.term_utf8_len);
                    E.term_utf8_len = 0;
                    E.term_utf8_need = 0;
                }
            }
        } else if (E.term_esc_state == 1) {
            if (c == '[') {
                E.term_esc_state = 2;
                E.term_esc_len = 0;
            } else if (c == ']' || c == 'P' || c == 'X' || c == '^' || c == '_') {
                E.term_esc_state = 3;
                E.term_esc_len = 0;
            } else if (c == '7') {
                E.term_saved_cx = E.term_cx;
                E.term_saved_cy = E.term_cy;
                E.term_esc_state = 0;
            } else if (c == '8') {
                E.term_cx = E.term_saved_cx;
                E.term_cy = E.term_saved_cy;
                E.term_esc_state = 0;
            } else if (c == 'M') {
                if (E.term_cy > 0) E.term_cy--;
                else term_scroll_down(1);
                E.term_esc_state = 0;
            } else if (c == '(' || c == ')' || c == '*' || c == '+') {
                E.term_esc_state = 5;
            } else {
                E.term_esc_state = 0;
            }
        } else if (E.term_esc_state == 2) {
            if (c >= 0x40 && c <= 0x7E) {
                term_exec_csi((char)c);
                E.term_esc_state = 0;
                E.term_esc_len = 0;
            } else if (E.term_esc_len + 1 < sizeof(E.term_esc_buf)) {
                E.term_esc_buf[E.term_esc_len++] = (char)c;
            }
        } else if (E.term_esc_state == 3) {
            if (c == 7) {
                E.term_esc_state = 0;
            } else if (c == 27) {
                E.term_esc_state = 4;
            }
        } else if (E.term_esc_state == 4) {
            if (c == '\\') E.term_esc_state = 0;
            else E.term_esc_state = 3;
        } else if (E.term_esc_state == 5) {
            E.term_esc_state = 0;
        }
    }
}

static bool layout_get_cache_path(char *out, size_t cap) {
    const char *home = getenv("HOME");
    if (!home || !home[0]) return false;
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s/.cache", home);
    mkdir(dir, 0755);
    snprintf(dir, sizeof(dir), "%s/.cache/ete", home);
    mkdir(dir, 0755);
    snprintf(out, cap, "%s/.cache/ete/layout.cache", home);
    return true;
}

static void layout_load_cache(void) {
    char path[PATH_MAX];
    if (!layout_get_cache_path(path, sizeof(path))) return;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[128];
    while (fgets(line, sizeof(line), fp)) {
        int val = 0;
        if (sscanf(line, "tree_ratio=%d", &val) == 1) {
            if (val >= 50 && val <= 950) E.tree_ratio = val;
        } else if (sscanf(line, "term_ratio=%d", &val) == 1) {
            if (val >= 50 && val <= 950) E.term_ratio = val;
        }
    }
    fclose(fp);
}

static void layout_save_cache(void) {
    char path[PATH_MAX];
    if (!layout_get_cache_path(path, sizeof(path))) return;
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fprintf(fp, "tree_ratio=%d\nterm_ratio=%d\n", E.tree_ratio, E.term_ratio);
    fclose(fp);
}

static int get_side_panel_width_ex(bool is_tree, bool is_term) {
    int ratio = is_tree ? E.tree_ratio : (is_term ? E.term_ratio : 0);
    int tw;
    if (ratio > 0 && E.screen_cols > 0) {
        tw = (ratio * E.screen_cols + 500) / 1000;
    } else {
        tw = (E.side_width > 0) ? E.side_width : 30;
        if (E.side_width <= 0 && tw > E.screen_cols / 3) tw = E.screen_cols / 3;
    }
    int max_w = E.screen_cols - 16;
    if (max_w < 14) max_w = 14;
    if (tw > max_w) tw = max_w;
    if (tw < 14) tw = 14;
    return tw;
}

static int get_side_panel_width(void) {
    return get_side_panel_width_ex(E.tree_open, E.term_open);
}

static void resize_side_panel(int delta) {
    if (!E.tree_open && !E.term_open) return;
    int cur = get_side_panel_width();
    int step = E.tree_open ? delta : -delta;
    int nw = cur + step;
    int max_w = E.screen_cols - 16;
    if (max_w < 14) max_w = 14;
    if (nw < 14) nw = 14;
    if (nw > max_w) nw = max_w;
    E.side_width = nw;
    if (E.screen_cols > 0) {
        int ratio = (nw * 1000 + E.screen_cols / 2) / E.screen_cols;
        if (ratio < 50) ratio = 50;
        if (ratio > 950) ratio = 950;
        if (E.tree_open) E.tree_ratio = ratio;
        if (E.term_open) E.term_ratio = ratio;
        layout_save_cache();
    }
}

static void tree_close_reset(void);
static void term_toggle_right(void) {
    if (E.term_open) {
        term_close();
        cmd_out_close();
        return;
    }
    if (E.mode != MODE_NORMAL) return;
    if (E.tree_open) {
        tree_close_reset();
    }
    int tw = get_side_panel_width_ex(false, true);
    int th = E.screen_rows - 2;
    if (th < 2) th = 2;

    int master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0 || grantpt(master) != 0 || unlockpt(master) != 0) {
        if (master >= 0) close(master);
        set_status(true, "Failed to open PTY for terminal");
        return;
    }
    char *sname = ptsname(master);
    if (!sname) { close(master); return; }

    pid_t pid = fork();
    if (pid < 0) {
        close(master);
        set_status(true, "Failed to fork terminal");
        return;
    }
    if (pid == 0) {
        setsid();
        int slave = open(sname, O_RDWR);
        if (slave < 0) _exit(127);
        ioctl(slave, TIOCSCTTY, 0);
        struct winsize ws = { (unsigned short)th, (unsigned short)tw, 0, 0 };
        ioctl(slave, TIOCSWINSZ, &ws);
        dup2(slave, STDIN_FILENO);
        dup2(slave, STDOUT_FILENO);
        dup2(slave, STDERR_FILENO);
        if (slave > 2) close(slave);
        close(master);
        char fdir[PATH_MAX];
        get_file_dir(E.cur_win->buf->filename, fdir, sizeof(fdir));
        if (fdir[0]) { int r = chdir(fdir); (void)r; }
        const char *sh = getenv("SHELL");
        if (!sh || !sh[0]) sh = "/bin/sh";
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        setenv("NVIM", "ete", 1);
        execl(sh, sh, "-i", NULL);
        _exit(127);
    }

    fcntl(master, F_SETFL, O_NONBLOCK);
    struct winsize ws = { (unsigned short)th, (unsigned short)tw, 0, 0 };
    ioctl(master, TIOCSWINSZ, &ws);

    E.term_fd = master;
    E.term_pid = pid;
    E.term_open = true;
    E.term_focused = true;
    E.term_top = 0;
    E.term_left = E.screen_cols - tw;
    term_alloc_grid(th, tw);

}

static void term_poll(void) {
    if (!E.term_open || E.term_fd < 0) return;
    char buf[8192];
    ssize_t n;
    int budget = 8;
    while (budget-- > 0 && (n = read(E.term_fd, buf, sizeof(buf))) > 0) {
        term_feed(buf, (size_t)n);
    }
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        int st = 0;
        if (waitpid(E.term_pid, &st, WNOHANG) > 0) {
            term_close();
            set_status(false, "Terminal exited");
        }
    }
}

static void term_render(ABuf *ab) {
    if (!E.term_open || !E.term_cells) return;
    int div_col = E.term_left;
    for (int r = 0; r < E.screen_rows - 1; r++) {
        ab_printf(ab, "\x1b[%d;%dH\x1b[38;5;37m│\x1b[0m", r + 1, div_col);
    }
    for (int y = 0; y < E.term_rows; y++) {
        ab_printf(ab, "\x1b[%d;%dH", y + 1, E.term_left + 1);
        int last_fg = -2, last_bg = -2;
        bool last_bold = false;
        for (int x = 0; x < E.term_cols; x++) {
            size_t idx = (size_t)y * (size_t)E.term_cols + (size_t)x;
            int fg = E.term_cells[idx].fg;
            int bg = E.term_cells[idx].bg;
            bool bld = E.term_cells[idx].bold;
            if (fg != last_fg || bg != last_bg || bld != last_bold) {
                ab_append(ab, "\x1b[0", 4);
                if (bld) ab_append(ab, ";1", 2);
                if (fg >= 0) ab_printf(ab, ";38;5;%d", fg);
                if (bg >= 0) ab_printf(ab, ";48;5;%d", bg);
                ab_append(ab, "m", 1);
                last_fg = fg;
                last_bg = bg;
                last_bold = bld;
            }
            ab_append(ab, E.term_cells[idx].ch, strlen(E.term_cells[idx].ch));
        }
        ab_append(ab, "\x1b[0m", 4);
    }
    int srow = E.term_rows + 1;
    ab_printf(ab, "\x1b[%d;%dH", srow, E.term_left + 1);
    const char *mcol = E.term_focused ? "\x1b[48;5;37;38;5;231;1m" : "\x1b[48;5;238;38;5;248m";
    const char *lbl = " TERMINAL ";
    int llen = (int)strlen(lbl);
    ab_append(ab, mcol, strlen(mcol));
    ab_append(ab, lbl, (size_t)llen);
    ab_append(ab, "\x1b[48;5;236;38;5;250m", 20);
    for (int k = llen; k < E.term_cols; k++) ab_append(ab, " ", 1);
    ab_append(ab, "\x1b[0m", 4);
}

static bool comp_char_ok(FileLang lang, unsigned char c) {
    if (isalnum(c) || c == '_') return true;
    if ((lang == LANG_FISH || lang == LANG_SH || lang == LANG_MAKE) && c == '-') return true;
    return false;
}

static void comp_add_cand(int *cnt, const char *cand, const char *kind) {
    if (*cnt >= 16) return;
    for (int k = 0; k < *cnt; k++) {
        if (strcmp(E.comp_items[k], cand) == 0) return;
    }
    snprintf(E.comp_items[*cnt], sizeof(E.comp_items[0]), "%s", cand);
    snprintf(E.comp_kinds[*cnt], sizeof(E.comp_kinds[0]), "%s", kind);
    (*cnt)++;
}

static void comp_update_ex(size_t min_len) {
    WinNode *w = E.cur_win;
    FileLang lang = detect_buf_lang(w->buf);
    Line *l = &w->buf->lines[w->row];
    size_t end = w->col;
    size_t start = end;
    while (start > 0 && comp_char_ok(lang, (unsigned char)l->data[start - 1])) {
        start--;
    }
    size_t plen = end - start;
    if (plen < min_len) {
        E.comp_open = false;
        E.comp_count = 0;
        return;
    }
    char prefix[64];
    if (plen >= sizeof(prefix)) plen = sizeof(prefix) - 1;
    memcpy(prefix, l->data + start, plen);
    prefix[plen] = '\0';

    if (E.lsp_active) {
        lsp_did_change(w->buf);
        lsp_request_pos("textDocument/completion", &E.lsp_comp_id);
    }

    int cnt = 0;
    for (int pass = 0; pass < 2 && cnt < 16; pass++) {
        for (size_t bi = 0; bi < E.num_buffers && cnt < 16; bi++) {
            Buffer *sb = E.buffers[bi];
            for (size_t r = 0; r < sb->num_lines && cnt < 16; r++) {
                Line *bl = &sb->lines[r];
                size_t i = 0;
                while (i < bl->len && cnt < 16) {
                    if (isalpha((unsigned char)bl->data[i]) || bl->data[i] == '_') {
                        size_t j = i;
                        while (j < bl->len && comp_char_ok(lang, (unsigned char)bl->data[j])) j++;
                        size_t wlen = j - i;
                        if (!(sb == w->buf && r == w->row && i == start) && wlen > plen && wlen < 63) {
                            bool match = (pass == 0)
                                ? (memcmp(bl->data + i, prefix, plen) == 0)
                                : (strncasecmp(bl->data + i, prefix, plen) == 0);
                            if (match) {
                                char cand[64];
                                memcpy(cand, bl->data + i, wlen);
                                cand[wlen] = '\0';
                                comp_add_cand(&cnt, cand, "BUF");
                            }
                        }
                        i = j;
                    } else {
                        i++;
                    }
                }
            }
        }
    }

    static const char *c_kws[] = {
        "return","struct","typedef","static","const","sizeof","switch","default",
        "continue","unsigned","fprintf","snprintf","printf","malloc","calloc",
        "realloc","strlen","memcpy","memmove","memset","strcmp","strncmp","strdup",
        "while","break","include","define","ifdef","endif","uint8_t","size_t",NULL
    };
    static const char *fish_kws[] = {
        "function","end","if","else","for","while","switch","case","return",
        "set","echo","printf","test","alias","source","disown","fish_add_path",
        "set_color","fish_git_prompt","prompt_pwd","status","string","contains",
        "command","builtin","functions","complete",NULL
    };
    static const char *sh_kws[] = {
        "function","elif","then","done","esac","local","export","readonly",
        "source","printf","return","continue","break","while","until","select",NULL
    };
    static const char *make_kws[] = {
        "PHONY","ifeq","ifneq","ifdef","ifndef","endif","include","wildcard",
        "patsubst","shell","clean","install","all","CFLAGS","LDFLAGS",NULL
    };
    static const char *py_kws[] = {
        "def","class","import","from","return","yield","async","await","lambda",
        "elif","except","finally","raise","assert","enumerate","isinstance","range",
        "sorted","print","True","False","None","self",NULL
    };
    const char *const *lang_kws = c_kws;
    if (lang == LANG_FISH) lang_kws = fish_kws;
    else if (lang == LANG_SH) lang_kws = sh_kws;
    else if (lang == LANG_MAKE) lang_kws = make_kws;
    else if (lang == LANG_PY) lang_kws = py_kws;

    for (int i = 0; lang_kws[i] && cnt < 16; i++) {
        if (strlen(lang_kws[i]) > plen && strncasecmp(lang_kws[i], prefix, plen) == 0) {
            comp_add_cand(&cnt, lang_kws[i], "KW");
        }
    }

    E.comp_count = cnt;
    E.comp_sel = 0;
    E.comp_open = (cnt > 0);
}


static int cmp_str_ptr(const void *a, const void *b) {
    int c = strcasecmp(*(const char *const *)a, *(const char *const *)b);
    return c != 0 ? c : strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void comp_fill_path_candidates(const char *raw_prefix) {
    char dir_part[PATH_MAX];
    const char *file_part = raw_prefix;
    const char *slash = strrchr(raw_prefix, '/');
    if (slash) {
        size_t dlen = (size_t)(slash - raw_prefix + 1);
        if (dlen >= sizeof(dir_part)) dlen = sizeof(dir_part) - 1;
        memcpy(dir_part, raw_prefix, dlen);
        dir_part[dlen] = '\0';
        file_part = slash + 1;
    } else {
        dir_part[0] = '\0';
    }

    char fs_dir[PATH_MAX];
    resolve_path_from_cur_file(dir_part, fs_dir, sizeof(fs_dir));

    DIR *d = opendir(fs_dir);
    if (!d) {
        E.comp_open = false;
        E.comp_count = 0;
        return;
    }

    char *cands[64];
    bool is_dirs[64];
    int n = 0;
    size_t flen = strlen(file_part);
    bool icase = pat_is_icase(file_part);
    struct dirent *de;
    while ((de = readdir(d)) != NULL && n < 64) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (file_part[0] != '.' && de->d_name[0] == '.') continue;
        if (flen > 0) {
            int cmp = icase ? strncasecmp(de->d_name, file_part, flen)
                            : strncmp(de->d_name, file_part, flen);
            if (cmp != 0) continue;
        }
        char full[PATH_MAX + 300];
        if (strcmp(fs_dir, "/") == 0) snprintf(full, sizeof(full), "/%s", de->d_name);
        else {
            size_t fl = strlen(fs_dir);
            if (fl > 0 && fs_dir[fl - 1] == '/') snprintf(full, sizeof(full), "%s%s", fs_dir, de->d_name);
            else snprintf(full, sizeof(full), "%s/%s", fs_dir, de->d_name);
        }
        struct stat st;
        bool isdir = (stat(full, &st) == 0 && S_ISDIR(st.st_mode));
        size_t nl = strlen(de->d_name);
        char *item = malloc(nl + 2);
        if (!item) continue;
        memcpy(item, de->d_name, nl);
        if (isdir) { item[nl] = '/'; item[nl + 1] = '\0'; }
        else item[nl] = '\0';
        cands[n] = item;
        is_dirs[n] = isdir;
        (void)is_dirs[n];
        n++;
    }
    closedir(d);

    if (n > 1) qsort(cands, (size_t)n, sizeof(char *), cmp_str_ptr);
    int cnt = 0;
    for (int i = 0; i < n && cnt < 16; i++) {
        size_t cl = strlen(cands[i]);
        bool isdir = (cl > 0 && cands[i][cl - 1] == '/');
        snprintf(E.comp_items[cnt], sizeof(E.comp_items[0]), "%s", cands[i]);
        snprintf(E.comp_kinds[cnt], sizeof(E.comp_kinds[0]), "%s", isdir ? "DIR" : "FILE");
        cnt++;
    }
    for (int i = 0; i < n; i++) free(cands[i]);

    E.comp_count = cnt;
    E.comp_sel = 0;
    E.comp_open = (cnt > 0);
}

static bool insert_extract_path_prefix(const Line *l, size_t col, size_t *out_tok_start, size_t *out_file_start, char *out, size_t cap) {
    if (col > l->len) col = l->len;
    size_t s = col;
    while (s > 0) {
        unsigned char c = (unsigned char)l->data[s - 1];
        if (isspace(c) || strchr("\"'()[]{},;=<>|&", c)) break;
        s--;
    }
    size_t len = col - s;
    if (len == 0 || len >= cap) return false;
    memcpy(out, l->data + s, len);
    out[len] = '\0';
    const char *sl = strrchr(out, '/');
    if (!sl) return false;
    *out_tok_start = s;
    *out_file_start = s + (size_t)(sl - out + 1);
    return true;
}

static void comp_update_path_insert(void) {
    WinNode *w = E.cur_win;
    Line *l = &w->buf->lines[w->row];
    size_t ts = 0, fs = 0;
    char pref[PATH_MAX];
    if (!insert_extract_path_prefix(l, w->col, &ts, &fs, pref, sizeof(pref))) {
        E.comp_open = false;
        E.comp_count = 0;
        return;
    }
    comp_fill_path_candidates(pref);
}

static int cmd_get_path_arg_offset(const char *cmd) {
    const char *p = cmd;
    int off = 0;
    while (p[off] == ' ') off++;
    static const char *cmds[] = {"open ", "o ", "e ", "sp ", "vsp ", "w ", NULL};
    for (int i = 0; cmds[i]; i++) {
        size_t cl = strlen(cmds[i]);
        if (strncmp(p + off, cmds[i], cl) == 0) {
            off += (int)cl;
            while (p[off] == ' ') off++;
            return off;
        }
    }
    return -1;
}

static void comp_update_path_cmd(void) {
    int arg_off = cmd_get_path_arg_offset(E.cmd_buf);
    if (arg_off < 0) {
        E.comp_open = false;
        E.comp_count = 0;
        return;
    }
    comp_fill_path_candidates(E.cmd_buf + arg_off);
}

static void comp_accept(void) {
    if (!E.comp_open || E.comp_count <= 0) return;
    WinNode *w = E.cur_win;
    Line *l = &w->buf->lines[w->row];
    size_t ts = 0, fs = 0;
    char pref[PATH_MAX];
    bool is_path = insert_extract_path_prefix(l, w->col, &ts, &fs, pref, sizeof(pref));
    size_t end = w->col;
    size_t start = end;
    if (is_path) {
        start = fs;
    } else {
        FileLang lang = detect_buf_lang(w->buf);
        while (start > 0 && comp_char_ok(lang, (unsigned char)l->data[start - 1])) {
            start--;
        }
    }
    const char *word = E.comp_items[E.comp_sel];
    size_t wlen = strlen(word);
    bool is_dir = (wlen > 0 && word[wlen - 1] == '/');
    line_delete_range(l, start, end - start);
    line_insert_bytes(l, start, word, wlen);
    w->col = start + wlen;
    w->pref_col = w->col;
    w->buf->dirty = true; w->buf->edit_seq++;
    E.comp_open = false;
    if (is_path && is_dir) comp_update_path_insert();
}

static void render_cmd_out_panel(ABuf *ab) {
    if (!E.cmd_out_open) return;
    int box_w = (E.screen_cols * 4) / 5;
    if (box_w < 42) box_w = 42;
    if (box_w > E.screen_cols - 2) box_w = E.screen_cols - 2;
    if (box_w < 16) return;
    int inner_w = box_w - 2;
    int left_col = (E.screen_cols - box_w) / 2 + 1;

    int max_body = (E.screen_rows * 3) / 5;
    if (max_body < 5) max_body = 5;
    if (max_body > E.screen_rows - 4) max_body = E.screen_rows - 4;
    if (max_body < 1) max_body = 1;
    int body_h = (int)E.cmd_out_count;
    if (body_h < 3) body_h = 3;
    if (body_h > max_body) body_h = max_body;
    int total_h = body_h + 2;
    int top_row = (E.screen_rows - total_h) / 2 + 1;
    if (top_row < 1) top_row = 1;

    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;211m\xe2\x95\xad", top_row, left_col);
    for (int hdr_used = 0; hdr_used < inner_w; hdr_used++) {
        ab_str(ab, "\xe2\x94\x80");
    }
    ab_str(ab, "\xe2\x95\xae\x1b[0m");

    int text_w = inner_w - 2;
    for (int y = 0; y < body_h; y++) {
        size_t idx = E.cmd_out_off + (size_t)y;
        ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;211m\xe2\x94\x82\x1b[38;5;252m ", top_row + 1 + y, left_col);
        int col = 0;
        if (idx < E.cmd_out_count) {
            const char *ln = E.cmd_out_lines[idx];
            for (const char *p = ln; *p && col < text_w; ) {
                unsigned char c = (unsigned char)*p;
                if (c == '\t') {
                    int adv = TAB_WIDTH - (col % TAB_WIDTH);
                    for (int s = 0; s < adv && col < text_w; s++) {
                        ab_append(ab, " ", 1);
                        col++;
                    }
                    p++;
                } else if (c < 0x20 || c == 0x7f) {
                    ab_append(ab, ".", 1);
                    col++;
                    p++;
                } else {
                    size_t clen = 1;
                    if ((c & 0xE0) == 0xC0) clen = 2;
                    else if ((c & 0xF0) == 0xE0) clen = 3;
                    else if ((c & 0xF8) == 0xF0) clen = 4;
                    ab_append(ab, p, clen);
                    p += clen;
                    col++;
                }
            }
        }
        while (col < text_w) {
            ab_append(ab, " ", 1);
            col++;
        }
        ab_str(ab, " \x1b[38;5;211m\xe2\x94\x82\x1b[0m");
    }

    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;211m\xe2\x95\xb0", top_row + 1 + body_h, left_col);
    for (int ftr_used = 0; ftr_used < inner_w; ftr_used++) {
        ab_str(ab, "\xe2\x94\x80");
    }
    ab_str(ab, "\xe2\x95\xaf\x1b[0m");
}


static const char *const help_lines[] = {
    "=== NAVIGATION ===",
    "  h / j / k / l, Arrows   Move cursor (wraps at line ends)",
    "  Ctrl+Left / Ctrl+Right  Jump by word",
    "  w / W, e / E / Ctrl+L   Word forward / word end",
    "  b / B / Ctrl+H          Word backward",
    "  0 / Tab / Home          Line start",
    "  ^ / q                   First non-blank char",
    "  $ / Ctrl+A / End        Line end",
    "  gg / G, [[ / ]]         Top / bottom of file",
    "  { / }                   Previous / next paragraph",
    "  H / M / L               Top / middle / bottom of screen",
    "  Ctrl+B / PageUp         Page up",
    "  Ctrl+F / PageDown       Page down",
    "  f<c> / F<c>             Find char forward / backward on line",
    "  Space h / j / k / l     Move focus between split panes",
    "  Space i / u             Vertical / horizontal split",
    "  Space c                 Create new tab",
    "  Space n / Space p       Next / previous tab",
    "  Space 1..9              Switch to tab by number",
    "  Space x                 Close current split pane or tab",
    "  Space c h               Open this keybindings window (/, n, N search)",
    "  m                       Open file manager",
    "",
    "=== FILE MANAGER (m) ===",
    "  j / k / g / G           Move down / up / top / bottom",
    "  Enter / l, h / BS       Open file or enter dir / parent dir",
    "  / , n / N               Search files / next / prev match",
    "  : or ;                  Run command (rm, cp, mv, mkdir, touch, cd, open, pwd)",
    "  d / r / c / a / + / x   Quick rm / mv / cp / touch / mkdir / chmod +x",
    "  L / . / R               Quick ln -s / toggle dotfiles / refresh",
    "  q / Esc / m             Close file manager",
    "",
    "=== EDITING (NORMAL) ===",
    "  i / a / I / A           Enter Insert mode",
    "  o / O                   Open line below / above in Insert mode",
    "  Enter                   Insert empty line above (stay in Normal)",
    "  Ctrl+O                  Insert empty line below (stay in Normal)",
    "  s / S                   Substitute char / line",
    "  x                       Delete char under cursor or empty line",
    "  z                       Toggle case (char in Normal, selection in Visual)",
    "  dd / dw / d$ / c / y    Delete / change / yank (with motion)",
    "  D                       Delete line contents (keep empty line)",
    "  yy / Y                  Yank line(s)",
    "  p / P                   Paste after / before",
    "  Ctrl+X                  Paste from clipboard",
    "  Ctrl+C                  Copy entire file to clipboard",
    "  Ctrl+W / Ctrl+E         Delete word back / forward",
    "  Ctrl+J / Ctrl+K         Move current line down / up",
    "  > / <                   Indent / unindent line(s)",
    "  gc                      Comment / uncomment line(s)",
    "  u / Ctrl+Z              Undo",
    "  Ctrl+R                  Redo",
    "",
    "=== INSERT MODE ===",
    "  Esc                     Return to Normal mode",
    "  Ctrl+X                  Paste from clipboard",
    "  Ctrl+W / Ctrl+E         Delete word back / forward",
    "  Ctrl+Z / Ctrl+R         Undo / Redo",
    "  Ctrl+Left / Ctrl+Right  Jump by word",
    "  Ctrl+H / J / K / L      Move cursor",
    "  Ctrl+N / Ctrl+P         Manual completion menu",
    "  Ctrl+T / Ctrl+Q         Marks menu / Force quit",
    "",
    "=== VISUAL MODE (v / V) ===",
    "  v / V                   Charwise / Linewise Visual mode",
    "  gv                      Re-select last visual selection",
    "  d / x / c / s / y       Delete / change / yank selection",
    "  p / P / Ctrl+X          Replace selection with clipboard",
    "  > / <                   Indent / unindent lines (keeps selection)",
    "  gc                      Comment / uncomment selected lines",
    "  Ctrl+J / Ctrl+K         Move selected lines down / up",
    "  :/old/new               Replace all occurrences in selection",
    "",
    "=== SEARCH & REPLACE ===",
    "  /text                   Incremental search",
    "  n / N                   Next / previous match",
    "  :/old/new               Replace all occurrences in file",
    "",
    "=== MARKS, TREE, TERMINAL & COMMANDS ===",
    "  .                       Add bookmark mark at cursor",
    "  Ctrl+T                  Marks menu (l/Enter jump, h del, Ctrl+X clear)",
    "  Ctrl+N                  Toggle file tree (Normal mode only)",
    "  Ctrl+D                  Toggle right terminal (Normal mode only)",
    "  Alt+H / Alt+L           Resize side panel",
    "  : / ;                   Command mode",
    "  :w  :q  :close  :wq     Save / close / quit",
    "  :open / :e <file>       Open file in current pane",
    "  :sp  :vsp               Horizontal / vertical split",
    "  :!cmd                   Run shell command",
    "  :lsp <cmd>  :lsp-stop   Start / stop LSP server",
    "  K                       Open manual (man) for word in terminal",
    "  Ctrl+Q                  Force quit"
};

static size_t help_line_count(void) {
    return sizeof(help_lines) / sizeof(help_lines[0]);
}

static void help_find_match(size_t start_line, int dir) {
    if (!E.help_query[0]) {
        E.help_has_match = false;
        return;
    }
    size_t total = help_line_count();
    if (total == 0) return;
    int box_h = (E.screen_rows * 4) / 5;
    if (box_h < 12) box_h = 12;
    if (box_h > E.screen_rows - 2) box_h = E.screen_rows - 2;
    int inner_h = box_h - 2;
    if (inner_h < 1) inner_h = 1;
    size_t max_off = (total > (size_t)inner_h) ? (total - (size_t)inner_h) : 0;

    for (size_t step = 0; step < total; step++) {
        size_t idx = (dir >= 0)
            ? ((start_line + step) % total)
            : ((start_line + total - (step % total)) % total);
        size_t ms = 0, me = 0;
        if (find_in_line(help_lines[idx], 0, E.help_query, true, &ms, &me)) {
            E.help_has_match = true;
            E.help_match_line = idx;
            if (idx < E.help_off || idx >= E.help_off + (size_t)inner_h) {
                E.help_off = (idx > (size_t)(inner_h / 2)) ? (idx - (size_t)(inner_h / 2)) : 0;
                if (E.help_off > max_off) E.help_off = max_off;
            }
            return;
        }
    }
    E.help_has_match = false;
}

static int fm_cmp_entry(const void *a, const void *b) {
    const FMEntry *ea = (const FMEntry *)a;
    const FMEntry *eb = (const FMEntry *)b;
    if (strcmp(ea->name, "..") == 0) return -1;
    if (strcmp(eb->name, "..") == 0) return 1;
    if (ea->is_dir != eb->is_dir) return ea->is_dir ? -1 : 1;
    int c = strcasecmp(ea->name, eb->name);
    return c != 0 ? c : strcmp(ea->name, eb->name);
}

static void fm_rebuild(void) {
    free(E.fm_items);
    E.fm_items = NULL;
    E.fm_count = 0;
    DIR *d = opendir(E.fm_dir);
    if (!d) return;
    size_t cap = 64;
    FMEntry *items = malloc(cap * sizeof(FMEntry));
    if (!items) { closedir(d); return; }
    size_t cnt = 0;

    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (!E.fm_show_hidden && de->d_name[0] == '.') continue;
        if (cnt >= cap) {
            cap *= 2;
            FMEntry *ni = realloc(items, cap * sizeof(FMEntry));
            if (!ni) break;
            items = ni;
        }
        char full[PATH_MAX + 300];
        if (strcmp(E.fm_dir, "/") == 0) snprintf(full, sizeof(full), "/%s", de->d_name);
        else snprintf(full, sizeof(full), "%s/%s", E.fm_dir, de->d_name);
        struct stat st;
        bool isdir = false;
        off_t sz = 0;
        if (stat(full, &st) == 0) {
            isdir = S_ISDIR(st.st_mode);
            sz = st.st_size;
        }
        memset(&items[cnt], 0, sizeof(FMEntry));
        snprintf(items[cnt].name, sizeof(items[cnt].name), "%s", de->d_name);
        items[cnt].is_dir = isdir;
        items[cnt].size = sz;
        cnt++;
    }
    closedir(d);
    if (cnt > 1) qsort(items, cnt, sizeof(FMEntry), fm_cmp_entry);
    E.fm_items = items;
    E.fm_count = cnt;
    if (E.fm_sel >= E.fm_count) E.fm_sel = E.fm_count > 0 ? E.fm_count - 1 : 0;
    if (E.fm_off > E.fm_sel) E.fm_off = E.fm_sel;
}

static void fm_open_panel(void) {
    char dir[PATH_MAX];
    resolve_path_from_cur_file("", dir, sizeof(dir));
    char rp[PATH_MAX];
    if (realpath(dir, rp)) snprintf(E.fm_dir, sizeof(E.fm_dir), "%s", rp);
    else snprintf(E.fm_dir, sizeof(E.fm_dir), "%s", dir);
    E.fm_sel = 0;
    E.fm_off = 0;
    E.fm_cmd_active = false;
    E.fm_cmd_len = 0;
    E.fm_cmd[0] = '\0';
    E.fm_search_active = false;
    E.fm_qlen = 0;
    E.fm_query[0] = '\0';
    E.fm_msg[0] = '\0';
    E.fm_msg_err = false;
    fm_rebuild();
    E.fm_open = true;
}

static void fm_close(void) {
    E.fm_open = false;
    E.fm_cmd_active = false;
    E.fm_search_active = false;
    free(E.fm_items);
    E.fm_items = NULL;
    E.fm_count = 0;
}

static void fm_enter_dir(const char *sub) {
    char prev_name[256];
    prev_name[0] = '\0';
    if (strcmp(sub, "..") == 0) {
        const char *sl = strrchr(E.fm_dir, '/');
        if (sl && sl[1]) snprintf(prev_name, sizeof(prev_name), "%.255s", sl + 1);
    }
    char cand[PATH_MAX + 300];
    if (sub[0] == '/') snprintf(cand, sizeof(cand), "%s", sub);
    else if (strcmp(E.fm_dir, "/") == 0) snprintf(cand, sizeof(cand), "/%s", sub);
    else snprintf(cand, sizeof(cand), "%s/%s", E.fm_dir, sub);
    char rp[PATH_MAX];
    if (realpath(cand, rp)) snprintf(E.fm_dir, sizeof(E.fm_dir), "%s", rp);
    else snprintf(E.fm_dir, sizeof(E.fm_dir), "%.4095s", cand);
    E.fm_sel = 0;
    E.fm_off = 0;
    fm_rebuild();
    if (prev_name[0]) {
        for (size_t i = 0; i < E.fm_count; i++) {
            if (E.fm_items[i].is_dir && strcmp(E.fm_items[i].name, prev_name) == 0) {
                E.fm_sel = i;
                break;
            }
        }
    }
}

static void fm_find_match(size_t start_idx, int dir) {
    if (!E.fm_query[0] || E.fm_count == 0) return;
    bool icase = pat_is_icase(E.fm_query);
    for (size_t step = 0; step < E.fm_count; step++) {
        size_t idx = (dir >= 0)
            ? (start_idx + step) % E.fm_count
            : (start_idx + E.fm_count - (step % E.fm_count)) % E.fm_count;
        size_t ms = 0, me = 0;
        if (find_in_line(E.fm_items[idx].name, 0, E.fm_query, icase, &ms, &me)) {
            E.fm_sel = idx;
            E.fm_msg[0] = '\0';
            return;
        }
    }
    snprintf(E.fm_msg, sizeof(E.fm_msg), "Pattern not found: %.220s", E.fm_query);
    E.fm_msg_err = true;
}

static void fm_exec_cmd(const char *raw_cmd) {
    if (!raw_cmd) return;
    while (*raw_cmd == ' ') raw_cmd++;
    if (!raw_cmd[0]) return;

    if (strcmp(raw_cmd, "q") == 0 || strcmp(raw_cmd, "quit") == 0) {
        fm_close();
        return;
    }
    if (strcmp(raw_cmd, "pwd") == 0) {
        snprintf(E.fm_msg, sizeof(E.fm_msg), "%.250s", E.fm_dir);
        E.fm_msg_err = false;
        return;
    }
    if (strcmp(raw_cmd, "cd") == 0 || strncmp(raw_cmd, "cd ", 3) == 0) {
        const char *arg = (raw_cmd[2] == ' ') ? raw_cmd + 3 : "";
        while (*arg == ' ') arg++;
        char target[PATH_MAX + 512];
        if (!arg[0] || strcmp(arg, "~") == 0) {
            const char *home = getenv("HOME");
            snprintf(target, sizeof(target), "%s", (home && home[0]) ? home : "/");
        } else if (arg[0] == '~' && arg[1] == '/') {
            const char *home = getenv("HOME");
            snprintf(target, sizeof(target), "%s%s", (home && home[0]) ? home : "", arg + 1);
        } else if (arg[0] == '/') {
            snprintf(target, sizeof(target), "%s", arg);
        } else {
            if (strcmp(E.fm_dir, "/") == 0) snprintf(target, sizeof(target), "/%s", arg);
            else snprintf(target, sizeof(target), "%s/%s", E.fm_dir, arg);
        }
        struct stat st;
        if (stat(target, &st) == 0 && S_ISDIR(st.st_mode)) {
            fm_enter_dir(target);
            snprintf(E.fm_msg, sizeof(E.fm_msg), "%.250s", E.fm_dir);
            E.fm_msg_err = false;
        } else {
            snprintf(E.fm_msg, sizeof(E.fm_msg), "No such directory: %.220s", arg);
            E.fm_msg_err = true;
        }
        return;
    }
    if (strncmp(raw_cmd, "open ", 5) == 0 || strncmp(raw_cmd, "e ", 2) == 0) {
        const char *arg = (raw_cmd[0] == 'o') ? raw_cmd + 5 : raw_cmd + 2;
        while (*arg == ' ') arg++;
        if (arg[0]) {
            char full[PATH_MAX + 300];
            if (arg[0] == '/') snprintf(full, sizeof(full), "%s", arg);
            else if (strcmp(E.fm_dir, "/") == 0) snprintf(full, sizeof(full), "/%s", arg);
            else snprintf(full, sizeof(full), "%s/%s", E.fm_dir, arg);
            fm_close();
            open_file_in_current_win(full);
            return;
        }
    }

    char expanded[1024];
    size_t ei = 0;
    const char *sel_name = (E.fm_count > 0 && E.fm_sel < E.fm_count) ? E.fm_items[E.fm_sel].name : "";
    for (size_t i = 0; raw_cmd[i] && ei + 4 < sizeof(expanded); i++) {
        if (raw_cmd[i] == '%' && (i == 0 || raw_cmd[i - 1] == ' ') &&
            (raw_cmd[i + 1] == '\0' || raw_cmd[i + 1] == ' ')) {
            expanded[ei++] = '\'';
            for (size_t k = 0; sel_name[k] && ei + 6 < sizeof(expanded); k++) {
                if (sel_name[k] == '\'') {
                    memcpy(expanded + ei, "'\\''", 4);
                    ei += 4;
                } else {
                    expanded[ei++] = sel_name[k];
                }
            }
            expanded[ei++] = '\'';
        } else {
            expanded[ei++] = raw_cmd[i];
        }
    }
    expanded[ei] = '\0';

    int pfd[2];
    if (pipe(pfd) != 0) {
        snprintf(E.fm_msg, sizeof(E.fm_msg), "pipe failed");
        E.fm_msg_err = true;
        return;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        snprintf(E.fm_msg, sizeof(E.fm_msg), "fork failed");
        E.fm_msg_err = true;
        return;
    }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        if (chdir(E.fm_dir) != 0) _exit(127);
        execl("/bin/sh", "sh", "-c", expanded, NULL);
        _exit(127);
    }
    close(pfd[1]);
    char out[256];
    size_t olen = 0;
    ssize_t n;
    while (olen + 1 < sizeof(out) && (n = read(pfd[0], out + olen, sizeof(out) - 1 - olen)) > 0) {
        olen += (size_t)n;
    }
    out[olen] = '\0';
    close(pfd[0]);
    for (size_t i = 0; i < olen; i++) {
        if (out[i] == '\n' || out[i] == '\r') out[i] = ' ';
    }
    int status = 0;
    waitpid(pid, &status, 0);
    fm_rebuild();
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        snprintf(E.fm_msg, sizeof(E.fm_msg), "OK: %.240s", raw_cmd);
        E.fm_msg_err = false;
    } else {
        snprintf(E.fm_msg, sizeof(E.fm_msg), "%s", out[0] ? out : "Command failed");
        E.fm_msg_err = true;
    }
}

static void fm_format_size(off_t sz, char *out, size_t cap) {
    if (sz < 1024) snprintf(out, cap, "%ldB", (long)sz);
    else if (sz < 1024 * 1024) snprintf(out, cap, "%.1fK", (double)sz / 1024.0);
    else if (sz < 1024L * 1024L * 1024L) snprintf(out, cap, "%.1fM", (double)sz / (1024.0 * 1024.0));
    else snprintf(out, cap, "%.1fG", (double)sz / (1024.0 * 1024.0 * 1024.0));
}

static void render_fm_panel(ABuf *ab) {
    if (!E.fm_open) return;
    int box_w = (E.screen_cols * 4) / 5;
    if (box_w < 56) box_w = 56;
    if (box_w > E.screen_cols - 2) box_w = E.screen_cols - 2;
    if (box_w < 24) return;
    int box_h = (E.screen_rows * 3) / 4;
    if (box_h < 12) box_h = 12;
    if (box_h > E.screen_rows - 2) box_h = E.screen_rows - 2;
    if (box_h < 6) return;

    int top = (E.screen_rows - box_h) / 2;
    int left = (E.screen_cols - box_w) / 2;
    int inner_w = box_w - 2;
    int list_h = box_h - 3;
    if (list_h < 1) list_h = 1;

    if (E.fm_sel < E.fm_off) E.fm_off = E.fm_sel;
    if (E.fm_sel >= E.fm_off + (size_t)list_h) E.fm_off = E.fm_sel - (size_t)list_h + 1;

    char title[PATH_MAX + 16];
    snprintf(title, sizeof(title), " %s ", E.fm_dir);
    int tlen = (int)strlen(title);
    if (tlen > inner_w) tlen = inner_w;
    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;212;1m\xe2\x95\xad", top + 1, left + 1);
    ab_append(ab, title, (size_t)tlen);
    for (int i = tlen; i < inner_w; i++) ab_str(ab, "\xe2\x94\x80");
    ab_str(ab, "\xe2\x95\xae\x1b[0m");

    bool has_q = (E.fm_query[0] != '\0');
    bool q_icase = pat_is_icase(E.fm_query);

    for (int r = 0; r < list_h; r++) {
        ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;212;1m\xe2\x94\x82\x1b[0m", top + 2 + r, left + 1);
        size_t idx = E.fm_off + (size_t)r;
        if (idx < E.fm_count) {
            FMEntry *e = &E.fm_items[idx];
            bool sel = (idx == E.fm_sel);
            const char *bg = sel ? "\x1b[48;5;238m" : "\x1b[48;5;235m";
            const char *fg = e->is_dir ? "\x1b[38;5;212;1m" : (sel ? "\x1b[38;5;255;1m" : "\x1b[38;5;252m");
            char szbuf[24];
            if (e->is_dir) snprintf(szbuf, sizeof(szbuf), "<DIR>");
            else fm_format_size(e->size, szbuf, sizeof(szbuf));
            int szlen = (int)strlen(szbuf);
            char namebuf[300];
            snprintf(namebuf, sizeof(namebuf), " %s%s%s", e->is_dir ? "[D] " : "    ", e->name, (e->is_dir && strcmp(e->name, "..") != 0) ? "/" : "");
            int max_n = inner_w - szlen - 2;
            if (max_n < 4) max_n = 4;
            int nlen = (int)strlen(namebuf);
            if (nlen > max_n) nlen = max_n;

            size_t ms = 0, me = 0;
            bool has_m = (has_q && find_in_line(e->name, 0, E.fm_query, q_icase, &ms, &me));
            size_t name_off = 5;
            ab_str(ab, bg);
            ab_str(ab, fg);
            if (has_m) {
                for (int k = 0; k < nlen; k++) {
                    bool in_m = ((size_t)k >= name_off + ms && (size_t)k < name_off + me);
                    if (in_m) ab_str(ab, "\x1b[48;5;220;38;5;232;1m");
                    ab_append(ab, &namebuf[k], 1);
                    if (in_m) {
                        ab_str(ab, "\x1b[0m");
                        ab_str(ab, bg);
                        ab_str(ab, fg);
                    }
                }
            } else {
                ab_append(ab, namebuf, (size_t)nlen);
            }
            int pad = inner_w - nlen - szlen - 1;
            for (int k = 0; k < pad; k++) ab_append(ab, " ", 1);
            ab_str(ab, "\x1b[38;5;244m");
            ab_append(ab, szbuf, (size_t)szlen);
            ab_append(ab, " ", 1);
            ab_str(ab, "\x1b[0m");
        } else {
            ab_str(ab, "\x1b[48;5;235m");
            for (int k = 0; k < inner_w; k++) ab_append(ab, " ", 1);
            ab_str(ab, "\x1b[0m");
        }
        ab_str(ab, "\x1b[48;5;235;38;5;212;1m\xe2\x94\x82\x1b[0m");
    }

    int foot_y = top + 2 + list_h;
    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;212;1m\xe2\x94\x82\x1b[0m", foot_y, left + 1);
    char foot[540];
    foot[0] = '\0';
    if (E.fm_cmd_active) {
        snprintf(foot, sizeof(foot), ":%s", E.fm_cmd);
        ab_str(ab, "\x1b[48;5;236;38;5;212;1m");
    } else if (E.fm_search_active) {
        snprintf(foot, sizeof(foot), "/%s", E.fm_query);
        ab_str(ab, "\x1b[48;5;236;38;5;220;1m");
    } else if (E.fm_msg[0]) {
        snprintf(foot, sizeof(foot), " %s", E.fm_msg);
        ab_str(ab, E.fm_msg_err ? "\x1b[48;5;236;38;5;203;1m" : "\x1b[48;5;236;38;5;114m");
    } else {
        ab_str(ab, "\x1b[48;5;235m");
    }
    int flen = (int)strlen(foot);
    if (flen > inner_w) flen = inner_w;
    if (flen > 0) ab_append(ab, foot, (size_t)flen);
    for (int k = flen; k < inner_w; k++) ab_append(ab, " ", 1);
    ab_str(ab, "\x1b[0m\x1b[48;5;235;38;5;212;1m\xe2\x94\x82\x1b[0m");

    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;212;1m\xe2\x95\xb0", foot_y + 1, left + 1);
    for (int i = 0; i < inner_w; i++) ab_str(ab, "\xe2\x94\x80");
    ab_str(ab, "\xe2\x95\xaf\x1b[0m");
}

static void fm_prefill_cmd(const char *prefix, bool append_sel) {
    E.fm_cmd_active = true;
    E.fm_msg[0] = '\0';
    if (append_sel && E.fm_count > 0 && E.fm_sel < E.fm_count && strcmp(E.fm_items[E.fm_sel].name, "..") != 0) {
        const char *name = E.fm_items[E.fm_sel].name;
        snprintf(E.fm_cmd, sizeof(E.fm_cmd), "%s'%s'%s", prefix, name,
                 (strcmp(prefix, "rm -rf ") == 0 || strcmp(prefix, "chmod +x ") == 0) ? "" : " ");
    } else {
        snprintf(E.fm_cmd, sizeof(E.fm_cmd), "%s", prefix);
    }
    E.fm_cmd_len = strlen(E.fm_cmd);
}

static void fm_process_key(int key) {
    if (E.fm_cmd_active) {
        if (key == KEY_ESC) {
            E.fm_cmd_active = false;
            E.fm_cmd_len = 0;
            E.fm_cmd[0] = '\0';
        } else if (key == KEY_ENTER) {
            char copy[512];
            snprintf(copy, sizeof(copy), "%s", E.fm_cmd);
            E.fm_cmd_active = false;
            E.fm_cmd_len = 0;
            E.fm_cmd[0] = '\0';
            if (copy[0]) fm_exec_cmd(copy);
        } else if (key == KEY_BACKSPACE || key == KEY_CTRL_H) {
            if (E.fm_cmd_len > 0) {
                E.fm_cmd_len = utf8_prev(E.fm_cmd, E.fm_cmd_len);
                E.fm_cmd[E.fm_cmd_len] = '\0';
            } else {
                E.fm_cmd_active = false;
            }
        } else if (key >= KEY_UNICODE_BASE && key <= KEY_UNICODE_BASE + 0x10FFFF) {
            char u8[5];
            size_t ulen = encode_utf8_cp((uint32_t)(key - KEY_UNICODE_BASE), u8);
            if (ulen > 0 && E.fm_cmd_len + ulen < sizeof(E.fm_cmd)) {
                memcpy(E.fm_cmd + E.fm_cmd_len, u8, ulen);
                E.fm_cmd_len += ulen;
                E.fm_cmd[E.fm_cmd_len] = '\0';
            }
        } else if (key >= 32 && key < 256 && key != 127) {
            if (E.fm_cmd_len + 1 < sizeof(E.fm_cmd)) {
                E.fm_cmd[E.fm_cmd_len++] = (char)key;
                E.fm_cmd[E.fm_cmd_len] = '\0';
            }
        }
        return;
    }

    if (E.fm_search_active) {
        if (key == KEY_ESC) {
            E.fm_search_active = false;
        } else if (key == KEY_ENTER) {
            E.fm_search_active = false;
            fm_find_match(E.fm_sel, 1);
        } else if (key == KEY_BACKSPACE || key == KEY_CTRL_H) {
            if (E.fm_qlen > 0) {
                E.fm_qlen = utf8_prev(E.fm_query, E.fm_qlen);
                E.fm_query[E.fm_qlen] = '\0';
                if (E.fm_qlen > 0) fm_find_match(0, 1);
            } else {
                E.fm_search_active = false;
            }
        } else if (key >= KEY_UNICODE_BASE && key <= KEY_UNICODE_BASE + 0x10FFFF) {
            char u8[5];
            size_t ulen = encode_utf8_cp((uint32_t)(key - KEY_UNICODE_BASE), u8);
            if (ulen > 0 && E.fm_qlen + ulen < sizeof(E.fm_query)) {
                memcpy(E.fm_query + E.fm_qlen, u8, ulen);
                E.fm_qlen += ulen;
                E.fm_query[E.fm_qlen] = '\0';
                fm_find_match(E.fm_sel, 1);
            }
        } else if (key >= 32 && key < 256 && key != 127) {
            if (E.fm_qlen + 1 < sizeof(E.fm_query)) {
                E.fm_query[E.fm_qlen++] = (char)key;
                E.fm_query[E.fm_qlen] = '\0';
                fm_find_match(E.fm_sel, 1);
            }
        }
        return;
    }

    if (key == KEY_ESC || key == 'q' || key == 'm') {
        fm_close();
    } else if (key == 'j' || key == KEY_ARROW_DOWN) {
        if (E.fm_sel + 1 < E.fm_count) E.fm_sel++;
    } else if (key == 'k' || key == KEY_ARROW_UP) {
        if (E.fm_sel > 0) E.fm_sel--;
    } else if (key == 'g' || key == KEY_HOME) {
        E.fm_sel = 0;
    } else if (key == 'G' || key == KEY_END) {
        if (E.fm_count > 0) E.fm_sel = E.fm_count - 1;
    } else if (key == 'h' || key == KEY_ARROW_LEFT || key == KEY_BACKSPACE || key == KEY_CTRL_H) {
        fm_enter_dir("..");
    } else if (key == KEY_ENTER || key == 'l' || key == KEY_ARROW_RIGHT) {
        if (E.fm_count > 0 && E.fm_sel < E.fm_count) {
            FMEntry *e = &E.fm_items[E.fm_sel];
            if (e->is_dir) {
                fm_enter_dir(e->name);
            } else {
                char full[PATH_MAX + 300];
                if (strcmp(E.fm_dir, "/") == 0) snprintf(full, sizeof(full), "/%s", e->name);
                else snprintf(full, sizeof(full), "%s/%s", E.fm_dir, e->name);
                fm_close();
                open_file_in_current_win(full);
            }
        }
    } else if (key == '/') {
        E.fm_search_active = true;
        E.fm_qlen = 0;
        E.fm_query[0] = '\0';
        E.fm_msg[0] = '\0';
    } else if (key == 'n') {
        if (E.fm_count > 0 && E.fm_query[0]) fm_find_match((E.fm_sel + 1) % E.fm_count, 1);
    } else if (key == 'N') {
        if (E.fm_count > 0 && E.fm_query[0]) fm_find_match((E.fm_sel + E.fm_count - 1) % E.fm_count, -1);
    } else if (key == ':' || key == ';') {
        E.fm_cmd_active = true;
        E.fm_cmd_len = 0;
        E.fm_cmd[0] = '\0';
        E.fm_msg[0] = '\0';
    } else if (key == 'd') {
        fm_prefill_cmd("rm -rf ", true);
    } else if (key == 'r') {
        fm_prefill_cmd("mv ", true);
    } else if (key == 'c') {
        fm_prefill_cmd("cp -r ", true);
    } else if (key == 'a') {
        fm_prefill_cmd("touch ", false);
    } else if (key == '+' || key == 'M') {
        fm_prefill_cmd("mkdir -p ", false);
    } else if (key == 'x') {
        fm_prefill_cmd("chmod +x ", true);
    } else if (key == 'L') {
        fm_prefill_cmd("ln -s ", true);
    } else if (key == 'R') {
        fm_rebuild();
    } else if (key == '.') {
        E.fm_show_hidden = !E.fm_show_hidden;
        fm_rebuild();
    }
}

static void render_help_panel(ABuf *ab) {
    if (!E.help_open) return;
    int box_w = (E.screen_cols * 4) / 5;
    if (box_w < 54) box_w = 54;
    if (box_w > E.screen_cols - 2) box_w = E.screen_cols - 2;
    if (box_w < 20) return;
    int box_h = (E.screen_rows * 4) / 5;
    if (box_h < 12) box_h = 12;
    if (box_h > E.screen_rows - 2) box_h = E.screen_rows - 2;
    if (box_h < 5) return;

    int top = (E.screen_rows - box_h) / 2;
    int left = (E.screen_cols - box_w) / 2;
    int inner_w = box_w - 2;
    int inner_h = box_h - 2;
    size_t total = help_line_count();
    if (E.help_off > total) E.help_off = total;

    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;220;1m\xe2\x95\xad", top + 1, left + 1);
    for (int i = 0; i < inner_w; i++) ab_str(ab, "\xe2\x94\x80");
    ab_str(ab, "\xe2\x95\xae\x1b[0m");

    for (int r = 0; r < inner_h; r++) {
        ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;220;1m\xe2\x94\x82\x1b[0m", top + 2 + r, left + 1);
        size_t idx = E.help_off + (size_t)r;
        if (idx < total) {
            const char *line = help_lines[idx];
            bool is_hdr = (strncmp(line, "===", 3) == 0);
            const char *base_col = is_hdr ? "\x1b[48;5;235;38;5;117;1m" : "\x1b[48;5;235;38;5;252m";
            int len = (int)strlen(line);
            if (len > inner_w) len = inner_w;
            if (E.help_query[0]) {
                size_t pos = 0;
                ab_str(ab, base_col);
                while (pos < (size_t)len) {
                    size_t ms = 0, me = 0;
                    if (find_in_line(line, pos, E.help_query, true, &ms, &me) && ms < (size_t)len && me > ms) {
                        if (ms > pos) ab_append(ab, line + pos, ms - pos);
                        size_t end_hl = (me <= (size_t)len) ? me : (size_t)len;
                        ab_str(ab, "\x1b[48;5;220;38;5;232;1m");
                        ab_append(ab, line + ms, end_hl - ms);
                        ab_str(ab, "\x1b[0m");
                        ab_str(ab, base_col);
                        pos = end_hl;
                    } else {
                        ab_append(ab, line + pos, (size_t)len - pos);
                        break;
                    }
                }
            } else {
                ab_str(ab, base_col);
                ab_append(ab, line, (size_t)len);
            }
            ab_str(ab, "\x1b[48;5;235m");
            for (int c = len; c < inner_w; c++) ab_append(ab, " ", 1);
        } else {
            ab_str(ab, "\x1b[48;5;235m");
            for (int c = 0; c < inner_w; c++) ab_append(ab, " ", 1);
        }
        ab_str(ab, "\x1b[48;5;235;38;5;220;1m\xe2\x94\x82\x1b[0m");
    }

    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;220;1m\xe2\x95\xb0", top + box_h, left + 1);
    int drawn = 0;
    if (E.help_search_active || E.help_query[0]) {
        char sbuf[160];
        snprintf(sbuf, sizeof(sbuf), " /%s%s ", E.help_query, E.help_search_active ? "_" : "");
        int slen = (int)strlen(sbuf);
        if (slen > inner_w) slen = inner_w;
        ab_append(ab, sbuf, (size_t)slen);
        drawn = slen;
    }
    for (int i = drawn; i < inner_w; i++) ab_str(ab, "\xe2\x94\x80");
    ab_str(ab, "\xe2\x95\xaf\x1b[0m");
}

static void render_marks_panel(ABuf *ab) {
    if (!E.marks_open || !E.cur_win) return;
    Buffer *b = E.cur_win->buf;
    int box_w = (E.screen_cols * 4) / 5;
    if (box_w < 46) box_w = 46;
    if (box_w > E.screen_cols - 2) box_w = E.screen_cols - 2;
    if (box_w < 20) return;
    int inner_w = box_w - 2;
    int left_col = (E.screen_cols - box_w) / 2 + 1;

    int max_body = (E.screen_rows * 3) / 5;
    if (max_body < 5) max_body = 5;
    if (max_body > E.screen_rows - 4) max_body = E.screen_rows - 4;
    if (max_body < 1) max_body = 1;
    int body_h = (int)(b->num_marks > 0 ? b->num_marks : 1);
    if (body_h < 3) body_h = 3;
    if (body_h > max_body) body_h = max_body;
    int total_h = body_h + 2;
    int top_row = (E.screen_rows - total_h) / 2 + 1;
    if (top_row < 1) top_row = 1;

    if (b->num_marks > 0) {
        if (E.marks_sel >= b->num_marks) E.marks_sel = b->num_marks - 1;
        if (E.marks_sel < E.marks_off) E.marks_off = E.marks_sel;
        if (E.marks_sel >= E.marks_off + (size_t)body_h) E.marks_off = E.marks_sel - (size_t)body_h + 1;
    } else {
        E.marks_sel = 0;
        E.marks_off = 0;
    }

    char title[128];
    snprintf(title, sizeof(title), " Marks (%zu) ", b->num_marks);
    int tlen = (int)strlen(title);
    if (tlen > inner_w) tlen = inner_w;
    int left_dash = (inner_w - tlen) / 2;
    int right_dash = inner_w - tlen - left_dash;

    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;141m\xe2\x95\xad", top_row, left_col);
    for (int i = 0; i < left_dash; i++) ab_str(ab, "\xe2\x94\x80");
    ab_str(ab, "\x1b[38;5;222;1m");
    ab_append(ab, title, (size_t)tlen);
    ab_str(ab, "\x1b[0;48;5;235;38;5;141m");
    for (int i = 0; i < right_dash; i++) ab_str(ab, "\xe2\x94\x80");
    ab_str(ab, "\xe2\x95\xae\x1b[0m");

    int text_w = inner_w - 2;
    for (int y = 0; y < body_h; y++) {
        size_t idx = E.marks_off + (size_t)y;
        bool has_item = (idx < b->num_marks);
        bool sel = (has_item && idx == E.marks_sel);
        ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;141m\xe2\x94\x82", top_row + 1 + y, left_col);
        ab_str(ab, sel ? "\x1b[48;5;63;38;5;231;1m " : "\x1b[48;5;235;38;5;252m ");

        int col = 0;
        if (has_item) {
            Mark *m = &b->marks[idx];
            time_t ts = (time_t)m->created_at;
            struct tm tm_info;
            char tbuf[32] = "0000-00-00 00:00:00";
            if (localtime_r(&ts, &tm_info)) {
                strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S", &tm_info);
            }
            const char *ltext = (m->row < b->num_lines) ? b->lines[m->row].data : "";
            while (*ltext == ' ' || *ltext == '\t') ltext++;

            char prefix[96];
            snprintf(prefix, sizeof(prefix), "L%-5zu %s  ", m->row + 1, tbuf);
            for (const char *q = prefix; *q && col < text_w; q++) {
                ab_append(ab, q, 1);
                col++;
            }
            for (const char *q = ltext; *q && col < text_w; ) {
                unsigned char c = (unsigned char)*q;
                if (c == '\t') {
                    ab_append(ab, " ", 1);
                    col++;
                    q++;
                } else if (c < 0x20 || c == 0x7f) {
                    ab_append(ab, ".", 1);
                    col++;
                    q++;
                } else {
                    size_t clen = utf8_char_len(c);
                    if (strlen(q) < clen) clen = 1;
                    ab_append(ab, q, clen);
                    q += clen;
                    col++;
                }
            }
        } else if (b->num_marks == 0 && y == 0) {
            const char *empty_msg = "(no marks in this file)";
            for (const char *q = empty_msg; *q && col < text_w; q++) {
                ab_append(ab, q, 1);
                col++;
            }
        }
        while (col < text_w) {
            ab_append(ab, " ", 1);
            col++;
        }
        ab_str(ab, " \x1b[0;48;5;235;38;5;141m\xe2\x94\x82\x1b[0m");
    }

    ab_printf(ab, "\x1b[%d;%dH\x1b[48;5;235;38;5;141m\xe2\x95\xb0", top_row + 1 + body_h, left_col);
    for (int ftr_used = 0; ftr_used < inner_w; ftr_used++) {
        ab_str(ab, "\xe2\x94\x80");
    }
    ab_str(ab, "\xe2\x95\xaf\x1b[0m");
}

static void render_comp_popup(ABuf *ab, int cy, int cx) {
    if (!E.comp_open || E.comp_count <= 0 || (E.mode != MODE_INSERT && E.mode != MODE_COMMAND)) return;
    int show = E.comp_count > 8 ? 8 : E.comp_count;
    int inner_w = 28;
    int box_w = inner_w + 2;
    int total_h = show + 2;
    int py = (cy + total_h < E.screen_rows) ? (cy + 1) : (cy - total_h);
    if (py < 1) py = 1;
    int px = cx;
    if (px + box_w > E.screen_cols) px = E.screen_cols - box_w;
    if (px < 1) px = 1;

    const char *bcol = "\x1b[48;5;235;38;5;105m";
    ab_printf(ab, "\x1b[%d;%dH%s╭", py, px, bcol);
    for (int k = 0; k < inner_w; k++) ab_append(ab, "─", 3);
    ab_append(ab, "╮\x1b[0m", 7);

    int scroll = (E.comp_sel >= 8) ? (E.comp_sel - 7) : 0;
    if (scroll + show > E.comp_count) scroll = E.comp_count - show;
    if (scroll < 0) scroll = 0;
    for (int i = 0; i < show; i++) {
        int idx = scroll + i;
        bool sel = (idx == E.comp_sel);
        ab_printf(ab, "\x1b[%d;%dH%s│", py + 1 + i, px, bcol);
        const char *rcol = sel ? "\x1b[48;5;63;38;5;231;1m" : "\x1b[48;5;235;38;5;254m";
        ab_append(ab, rcol, strlen(rcol));
        char row_buf[64];
        snprintf(row_buf, sizeof(row_buf), " %-20.20s [%3.3s] ", E.comp_items[idx], E.comp_kinds[idx]);
        ab_append(ab, row_buf, strlen(row_buf));
        ab_append(ab, bcol, strlen(bcol));
        ab_append(ab, "│\x1b[0m", 7);
    }

    ab_printf(ab, "\x1b[%d;%dH%s╰", py + 1 + show, px, bcol);
    for (int k = 0; k < inner_w; k++) ab_append(ab, "─", 3);
    ab_append(ab, "╯\x1b[0m", 7);
}

static bool tree_is_expanded(const char *path) {
    for (size_t i = 0; i < E.tree_exp_count; i++) {
        if (strcmp(E.tree_expanded[i], path) == 0) return true;
    }
    return false;
}

static void tree_set_expanded(const char *path, bool exp) {
    for (size_t i = 0; i < E.tree_exp_count; i++) {
        if (strcmp(E.tree_expanded[i], path) == 0) {
            if (!exp) {
                free(E.tree_expanded[i]);
                E.tree_expanded[i] = E.tree_expanded[E.tree_exp_count - 1];
                E.tree_exp_count--;
            }
            return;
        }
    }
    if (!exp) return;
    if (E.tree_exp_count == E.tree_exp_cap) {
        size_t ncap = E.tree_exp_cap ? E.tree_exp_cap * 2 : 16;
        char **narr = realloc(E.tree_expanded, ncap * sizeof(char *));
        if (!narr) die("realloc");
        E.tree_expanded = narr;
        E.tree_exp_cap = ncap;
    }
    E.tree_expanded[E.tree_exp_count++] = strdup(path);
}

static int tree_cmp_entry(const void *a, const void *b) {
    const TreeEntry *ea = (const TreeEntry *)a;
    const TreeEntry *eb = (const TreeEntry *)b;
    if (ea->is_dir != eb->is_dir) return ea->is_dir ? -1 : 1;
    return strcasecmp(ea->name, eb->name);
}

static void tree_push_entry(const TreeEntry *e) {
    if (E.tree_count == E.tree_cap) {
        size_t ncap = E.tree_cap ? E.tree_cap * 2 : 64;
        TreeEntry *narr = realloc(E.tree_items, ncap * sizeof(TreeEntry));
        if (!narr) die("realloc");
        E.tree_items = narr;
        E.tree_cap = ncap;
    }
    E.tree_items[E.tree_count++] = *e;
}

static void tree_scan_dir(const char *dir_path, int depth) {
    if (depth > 16) return;
    DIR *d = opendir(dir_path);
    if (!d) return;
    TreeEntry *local = NULL;
    size_t lcount = 0, lcap = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (lcount == lcap) {
            size_t ncap = lcap ? lcap * 2 : 32;
            TreeEntry *narr = realloc(local, ncap * sizeof(TreeEntry));
            if (!narr) die("realloc");
            local = narr;
            lcap = ncap;
        }
        TreeEntry *te = &local[lcount];
        memset(te, 0, sizeof(*te));
        te->name = strdup(de->d_name);
        if (!te->name) die("strdup");
        char full[PATH_MAX];
        if (strcmp(dir_path, "/") == 0) snprintf(full, sizeof(full), "/%s", de->d_name);
        else snprintf(full, sizeof(full), "%s/%s", dir_path, de->d_name);
        te->path = strdup(full);
        if (!te->path) die("strdup");
        te->depth = depth;
        struct stat lst, st;
        if (lstat(te->path, &lst) == 0 && S_ISLNK(lst.st_mode)) {
            te->is_link = true;
            char lt[128];
            ssize_t rlen = readlink(te->path, lt, sizeof(lt) - 1);
            if (rlen > 0) {
                lt[rlen] = '\0';
                te->link_target = strdup(lt);
            }
            if (stat(te->path, &st) == 0 && S_ISDIR(st.st_mode)) te->is_dir = true;
        } else if (stat(te->path, &st) == 0 && S_ISDIR(st.st_mode)) {
            te->is_dir = true;
        }
        te->is_expanded = te->is_dir && tree_is_expanded(te->path);
        lcount++;
    }
    closedir(d);
    if (lcount > 1) qsort(local, lcount, sizeof(TreeEntry), tree_cmp_entry);
    for (size_t i = 0; i < lcount; i++) {
        tree_push_entry(&local[i]);
        if (local[i].is_dir && local[i].is_expanded) {
            tree_scan_dir(local[i].path, depth + 1);
        }
    }
    free(local);
}

static void tree_clear_items(void) {
    for (size_t i = 0; i < E.tree_count; i++) {
        free(E.tree_items[i].name);
        free(E.tree_items[i].path);
        free(E.tree_items[i].link_target);
    }
    E.tree_count = 0;
}

static void tree_rebuild(void) {
    tree_clear_items();
    if (!E.tree_root[0]) {
        char fdir[PATH_MAX] = {0};
        if (E.cur_win && E.cur_win->buf->filename) {
            get_file_dir(E.cur_win->buf->filename, fdir, sizeof(fdir));
        }
        if (fdir[0]) snprintf(E.tree_root, sizeof(E.tree_root), "%s", fdir);
        else if (!getcwd(E.tree_root, sizeof(E.tree_root))) snprintf(E.tree_root, sizeof(E.tree_root), ".");
    }
    tree_scan_dir(E.tree_root, 0);
    if (E.tree_count == 0) E.tree_sel = 0;
    else if (E.tree_sel >= E.tree_count) E.tree_sel = E.tree_count - 1;
}

static void tree_go_up(void) {
    if (!E.tree_root[0]) tree_rebuild();
    char rp[PATH_MAX];
    if (realpath(E.tree_root, rp)) {
        snprintf(E.tree_root, sizeof(E.tree_root), "%s", rp);
    }
    if (strcmp(E.tree_root, "/") == 0) {
        set_status(false, "/");
        return;
    }
    char old_root[PATH_MAX];
    snprintf(old_root, sizeof(old_root), "%s", E.tree_root);
    size_t len = strlen(E.tree_root);
    while (len > 1 && E.tree_root[len - 1] == '/') {
        E.tree_root[--len] = '\0';
    }
    char *slash = strrchr(E.tree_root, '/');
    if (slash) {
        if (slash == E.tree_root) {
            E.tree_root[1] = '\0';
        } else {
            *slash = '\0';
        }
    }
    E.tree_sel = 0;
    E.tree_off = 0;
    tree_set_expanded(old_root, true);
    tree_rebuild();
    for (size_t i = 0; i < E.tree_count; i++) {
        if (strcmp(E.tree_items[i].path, old_root) == 0) {
            E.tree_sel = i;
            break;
        }
    }
    set_status(false, "%s", E.tree_root);
}

static void tree_close_reset(void) {
    E.tree_open = false;
    E.tree_focused = false;
    E.tree_sel = 0;
    E.tree_off = 0;
    tree_clear_items();
    free(E.tree_items);
    E.tree_items = NULL;
    E.tree_cap = 0;
    for (size_t i = 0; i < E.tree_exp_count; i++) free(E.tree_expanded[i]);
    free(E.tree_expanded);
    E.tree_expanded = NULL;
    E.tree_exp_count = 0;
    E.tree_exp_cap = 0;
    E.tree_root[0] = '\0';
}

static void tree_toggle(void) {
    if (!E.tree_open) {
        if (E.mode != MODE_NORMAL) return;
        if (E.term_open) term_close();
        char dir[PATH_MAX];
        resolve_path_from_cur_file("", dir, sizeof(dir));
        char rp[PATH_MAX];
        if (realpath(dir, rp)) snprintf(E.tree_root, sizeof(E.tree_root), "%s", rp);
        else snprintf(E.tree_root, sizeof(E.tree_root), "%s", dir);
        E.tree_sel = 0;
        E.tree_off = 0;
        E.tree_open = true;
        E.tree_focused = true;
        E.term_focused = false;
        tree_rebuild();
    } else {
        tree_close_reset();
    }
}

static void tree_open_file(const char *path) {
    if (is_unsupported_binary_file(path)) {
        const char *slash = strrchr(path, '/');
        const char *bname = slash ? slash + 1 : path;
        tree_close_reset();
        set_status(true, "Unsupported binary file: %s", bname);
        return;
    }
    Buffer *found = NULL;
    for (size_t i = 0; i < E.num_buffers; i++) {
        if (E.buffers[i]->filename && strcmp(E.buffers[i]->filename, path) == 0) {
            found = E.buffers[i];
            break;
        }
    }
    if (!found) {
        found = buffer_create();
        buffer_load_file(found, path);
    }
    E.cur_win->buf = found;
    E.cur_win->row = 0;
    E.cur_win->col = 0;
    E.cur_win->pref_col = 0;
    E.cur_win->row_off = 0;
    E.cur_win->col_off = 0;
    tree_close_reset();
    lsp_ensure_for_buffer(found);
}

static void tree_icon_for(const TreeEntry *e, const char **icon, const char **color) {
    if (e->is_dir) {
        *icon = e->is_expanded ? "\xef\x81\xbc" : "\xef\x81\xbb";
        *color = "\x1b[38;5;212m";
        return;
    }
    if (strncmp(e->name, ".git", 4) == 0) {
        *icon = "\xee\x9c\x82";
        *color = "\x1b[38;5;208m";
        return;
    }
    const char *dot = strrchr(e->name, '.');
    if (dot) {
        if (strcmp(dot, ".c") == 0 || strcmp(dot, ".h") == 0) {
            *icon = "\xee\x98\x9e";
            *color = "\x1b[38;5;75m";
            return;
        }
        if (strcmp(dot, ".py") == 0) {
            *icon = "\xee\x9c\xbc";
            *color = "\x1b[38;5;221m";
            return;
        }
        if (strcmp(dot, ".ini") == 0 || strcmp(dot, ".conf") == 0 || strcmp(dot, ".json") == 0) {
            *icon = "\xef\x80\x93";
            *color = "\x1b[38;5;109m";
            return;
        }
        if (strcmp(dot, ".md") == 0 || strcmp(dot, ".txt") == 0) {
            *icon = "\xef\x85\x9c";
            *color = "\x1b[38;5;252m";
            return;
        }
    }
    if (strcmp(e->name, "Makefile") == 0) {
        *icon = "\xef\x80\x93";
        *color = "\x1b[38;5;214m";
        return;
    }
    *icon = "\xef\x85\x9b";
    *color = "\x1b[38;5;249m";
}

static void tree_render(ABuf *ab) {
    if (!E.tree_open) return;
    int rows = E.screen_rows - 2;
    if (rows < 1) return;
    if (E.tree_sel < E.tree_off) E.tree_off = E.tree_sel;
    if (E.tree_sel >= E.tree_off + (size_t)rows) E.tree_off = E.tree_sel - (size_t)rows + 1;

    for (int y = 0; y < rows; y++) {
        ab_printf(ab, "\x1b[%d;1H", y + 1);
        size_t idx = E.tree_off + (size_t)y;
        int col = 0;
        if (idx < E.tree_count) {
            TreeEntry *e = &E.tree_items[idx];
            bool sel = (idx == E.tree_sel);
            if (sel) ab_str(ab, E.tree_focused ? "\x1b[48;5;237m" : "\x1b[48;5;235m");
            int indent = e->depth * 2 + 1;
            for (int k = 0; k < indent && col < E.tree_width; k++) {
                ab_append(ab, " ", 1);
                col++;
            }
            if (col < E.tree_width) {
                if (e->is_dir) {
                    ab_str(ab, "\x1b[38;5;244m");
                    ab_str(ab, e->is_expanded ? "v " : "> ");
                    col += 2;
                } else {
                    ab_append(ab, "  ", 2);
                    col += 2;
                }
            }
            if (col + 2 <= E.tree_width) {
                const char *icon, *icolor;
                tree_icon_for(e, &icon, &icolor);
                ab_str(ab, icolor);
                ab_str(ab, icon);
                ab_append(ab, " ", 1);
                col += 2;
            }
            const char *base_col = e->is_dir
                ? (sel ? "\x1b[38;5;212;1m" : "\x1b[38;5;212m")
                : (sel ? "\x1b[38;5;255;1m" : "\x1b[38;5;252m");
            const char *tpat = (E.mode == MODE_SEARCH) ? E.cmd_buf
                : ((E.search_hl_active && E.search_query[0]) ? E.search_query : NULL);
            size_t ms = 0, me = 0;
            bool has_m = (tpat && tpat[0] && find_in_line(e->name, 0, tpat, pat_is_icase(tpat), &ms, &me));
            ab_str(ab, base_col);
            size_t nlen = strlen(e->name);
            for (size_t ni = 0; ni < nlen && col < E.tree_width; ) {
                size_t clen = 1;
                unsigned char c = (unsigned char)e->name[ni];
                if ((c & 0xE0) == 0xC0) clen = 2;
                else if ((c & 0xF0) == 0xE0) clen = 3;
                else if ((c & 0xF8) == 0xF0) clen = 4;
                if (ni + clen > nlen) clen = nlen - ni;
                bool in_m = (has_m && ni >= ms && ni < me);
                if (in_m) ab_str(ab, "\x1b[48;5;220;38;5;232;1m");
                ab_append(ab, e->name + ni, clen);
                if (in_m) {
                    ab_str(ab, "\x1b[0m");
                    if (sel) ab_str(ab, E.tree_focused ? "\x1b[48;5;237m" : "\x1b[48;5;235m");
                    ab_str(ab, base_col);
                }
                ni += clen;
                col++;
            }
            if (e->is_link && e->link_target[0] && col + 4 < E.tree_width) {
                ab_str(ab, "\x1b[38;5;242m -> ");
                col += 4;
                for (const char *p = e->link_target; *p && col < E.tree_width; p++) {
                    ab_append(ab, p, 1);
                    col++;
                }
            }
            while (col < E.tree_width) {
                ab_append(ab, " ", 1);
                col++;
            }
            ab_str(ab, "\x1b[0m");
        } else {
            for (int k = 0; k < E.tree_width; k++) ab_append(ab, " ", 1);
        }
        ab_str(ab, "\x1b[38;5;175m\xe2\x94\x82\x1b[0m");
    }
    int srow = rows + 1;
    ab_printf(ab, "\x1b[%d;1H", srow);
    const char *mcol = E.tree_focused ? "\x1b[48;5;175;38;5;232;1m" : "\x1b[48;5;238;38;5;248m";
    const char *lbl = " TREE ";
    int llen = (int)strlen(lbl);
    if (llen > E.tree_width) llen = E.tree_width;
    ab_str(ab, mcol);
    ab_append(ab, lbl, (size_t)llen);
    ab_str(ab, "\x1b[48;5;236;38;5;250m");
    for (int k = llen; k < E.tree_width; k++) ab_append(ab, " ", 1);
    ab_str(ab, "\x1b[0m\x1b[38;5;175m\xe2\x94\x82\x1b[0m");
}

static void tree_perform_search(const char *pat, bool forward) {
    if (!pat || !pat[0] || E.tree_count == 0) return;
    E.search_hl_active = true;
    size_t total = E.tree_count;
    size_t start = E.tree_sel;
    bool icase = pat_is_icase(pat);

    for (size_t step = 1; step <= total; step++) {
        size_t idx = forward
            ? (start + step) % total
            : (start + total - (step % total)) % total;
        size_t ms = 0, me = 0;
        if (find_in_line(E.tree_items[idx].name, 0, pat, icase, &ms, &me)) {
            E.tree_sel = idx;
            if (forward && idx < start) {
                set_status(false, "Search hit BOTTOM, continuing at TOP");
            } else if (!forward && idx > start) {
                set_status(false, "Search hit TOP, continuing at BOTTOM");
            } else {
                set_status(false, "%s%s", forward ? "/" : "?", pat);
            }
            return;
        }
    }
    set_status(true, "E486: Pattern not found: %s", pat);
}

static void tree_process_key(int key) {
    if (key == KEY_MOUSE) {
        handle_mouse_event();
        return;
    }
    if (key == KEY_CTRL_X) {
        sync_yank_from_clipboard();
        if (E.yank_buf && E.yank_buf[0] && E.term_fd >= 0) {
            ssize_t r = write(E.term_fd, E.yank_buf, strlen(E.yank_buf));
            (void)r;
        }
        return;
    }
    if (key == KEY_CTRL_N || key == KEY_ESC || key == 'q') {
        tree_close_reset();
        return;
    }
    if (key == KEY_CTRL_D) {
        term_toggle_right();
        return;
    }
    if (key == KEY_ALT_H) {
        resize_side_panel(-4);
        return;
    }
    if (key == KEY_ALT_L) {
        resize_side_panel(4);
        return;
    }
    if (key == '/') {
        enter_command_mode(MODE_SEARCH);
        return;
    }
    if (key == 'n') {
        tree_perform_search(E.search_query, true);
        return;
    }
    if (key == 'N') {
        tree_perform_search(E.search_query, false);
        return;
    }
    if (key == 'r') {
        tree_rebuild();
        set_status(false, "Tree refreshed");
        return;
    }
    if (key == '-' || key == KEY_BACKSPACE || key == 'u') {
        tree_go_up();
        return;
    }
    if (E.tree_count == 0) {
        if (key == 'h' || key == KEY_ARROW_LEFT) tree_go_up();
        return;
    }
    if (key == 'j' || key == KEY_ARROW_DOWN) {
        if (E.tree_sel + 1 < E.tree_count) E.tree_sel++;
    } else if (key == 'k' || key == KEY_ARROW_UP) {
        if (E.tree_sel > 0) E.tree_sel--;
    } else if (key == 'g') {
        E.tree_sel = 0;
    } else if (key == 'G') {
        E.tree_sel = E.tree_count - 1;
    } else if (key == KEY_ENTER || key == 'l' || key == 'o' || key == KEY_ARROW_RIGHT) {
        TreeEntry *e = &E.tree_items[E.tree_sel];
        if (e->is_dir) {
            tree_set_expanded(e->path, !e->is_expanded);
            tree_rebuild();
        } else {
            tree_open_file(e->path);
        }
    } else if (key == 'h' || key == KEY_ARROW_LEFT) {
        TreeEntry *e = &E.tree_items[E.tree_sel];
        if (e->depth > 0) {
            int target_d = e->depth - 1;
            for (size_t i = E.tree_sel; i > 0; i--) {
                if (E.tree_items[i - 1].depth == target_d && E.tree_items[i - 1].is_dir) {
                    E.tree_sel = i - 1;
                    break;
                }
            }
        } else {
            tree_go_up();
        }
    }
}

static void editor_refresh_screen(void) {
    update_window_size();
    if (E.cur_win && E.cur_win->buf->git_in_repo && E.cur_win->buf->git_seq != E.cur_win->buf->edit_seq) {
        buffer_update_git(E.cur_win->buf);
    }
    int ed_left = 0;
    int ed_cols = E.screen_cols;
    if (E.tree_open) {
        int tw = get_side_panel_width();
        E.tree_width = tw;
        ed_left = tw + 1;
        ed_cols -= ed_left;
    }
    if (E.term_open) {
        int tw = get_side_panel_width();
        E.term_left = E.screen_cols - tw;
        ed_cols -= (tw + 1);
        if (E.term_rows != E.screen_rows - 2 || E.term_cols != tw) {
            term_alloc_grid(E.screen_rows - 2, tw);
            struct winsize ws = { (unsigned short)E.term_rows, (unsigned short)E.term_cols, 0, 0 };
            if (E.term_fd >= 0) ioctl(E.term_fd, TIOCSWINSZ, &ws);
        }
    }
    if (ed_cols < 8) ed_cols = 8;
    int tab_h = (E.num_tabs > 1) ? 1 : 0;
    int ed_h = E.screen_rows - 1 - tab_h;
    if (ed_h < 2) ed_h = 2;
    win_compute_layout(E.root, tab_h, ed_left, ed_h, ed_cols);

    E_render_ab.len = 0;
    ABuf ab = E_render_ab;
    ab_append(&ab, "\x1b[?25l", 6);
    tree_render(&ab);
    render_tabline(&ab, ed_left, ed_cols);
    render_window(&ab, E.root);
    term_render(&ab);
    render_cmd_out_panel(&ab);
    render_marks_panel(&ab);
    render_help_panel(&ab);
    render_fm_panel(&ab);

    ab_printf(&ab, "\x1b[%d;1H\x1b[K", E.screen_rows);
    if (E.mode == MODE_COMMAND) {
        ab_printf(&ab, ":%s", E.cmd_buf);
    } else if (E.mode == MODE_SEARCH) {
        ab_printf(&ab, "/%s", E.cmd_buf);
    } else if (E.status_msg[0]) {
        if (E.status_is_err) ab_append(&ab, "\x1b[41;37m", 8);
        ab_append(&ab, E.status_msg, strlen(E.status_msg));
        if (E.status_is_err) ab_append(&ab, "\x1b[0m", 4);
    } else if (E.space_seq == 1) {
        ab_str(&ab, "-- SPC --");
    } else if (E.space_seq == 2) {
        ab_str(&ab, "-- SPC c --");
    } else if (E.has_count1 || E.op_char || E.has_count2 || E.motion_prefix) {
        char ind[64] = {0};
        size_t pos = 0;
        if (E.has_count1) pos += (size_t)snprintf(ind + pos, sizeof(ind) - pos, "%d", E.count1);
        if (E.op_char) pos += (size_t)snprintf(ind + pos, sizeof(ind) - pos, "%c", (char)E.op_char);
        if (E.has_count2) pos += (size_t)snprintf(ind + pos, sizeof(ind) - pos, "%d", E.count2);
        if (E.motion_prefix) {
            char mp = (E.motion_prefix == KEY_CTRL_W) ? 'W' : (char)E.motion_prefix;
            snprintf(ind + pos, sizeof(ind) - pos, "%c", mp);
        }
        ab_printf(&ab, "-- %s --", ind);
    }

    if (E.fm_open && (E.fm_cmd_active || E.fm_search_active)) {
        int box_w = (E.screen_cols * 4) / 5;
        if (box_w < 56) box_w = 56;
        if (box_w > E.screen_cols - 2) box_w = E.screen_cols - 2;
        int box_h = (E.screen_rows * 3) / 4;
        if (box_h < 12) box_h = 12;
        if (box_h > E.screen_rows - 2) box_h = E.screen_rows - 2;
        int top = (E.screen_rows - box_h) / 2;
        int left = (E.screen_cols - box_w) / 2;
        int inner_w = box_w - 2;
        int list_h = box_h - 3;
        if (list_h < 1) list_h = 1;
        int cx_off = 1 + (int)(E.fm_cmd_active
            ? utf8_char_count(E.fm_cmd, E.fm_cmd_len)
            : utf8_char_count(E.fm_query, E.fm_qlen));
        if (cx_off > inner_w - 1) cx_off = inner_w - 1;
        ab_printf(&ab, "\x1b[6 q\x1b[%d;%dH", top + 2 + list_h, left + 2 + cx_off);
    } else     if (E.mode == MODE_COMMAND || E.mode == MODE_SEARCH) {
        size_t cmd_cols = utf8_char_count(E.cmd_buf, E.cmd_len);
        if (E.mode == MODE_COMMAND) render_comp_popup(&ab, E.screen_rows, (int)cmd_cols + 2);
        ab_printf(&ab, "\x1b[6 q\x1b[%d;%zuH", E.screen_rows, cmd_cols + 2);
    } else if (E.tree_open && E.tree_focused) {
        int ty = (int)(E.tree_sel - E.tree_off) + 1;
        if (ty < 1) ty = 1;
        ab_printf(&ab, "\x1b[2 q\x1b[%d;1H", ty);
    } else if (E.term_open && E.term_focused) {
        ab_printf(&ab, "\x1b[6 q\x1b[%d;%dH", E.term_cy + 1, E.term_left + E.term_cx + 1);
    } else {
        WinNode *w = E.cur_win;
        int gw = gutter_width(w->buf);
        int text_cols = (w->width > gw) ? (w->width - gw) : 1;
        size_t cwrow = 0;
        int cwcol = 0;
        line_pos_to_wrap_coords(&w->buf->lines[w->row], w->col, text_cols, &cwrow, &cwcol);
        size_t y_pos = cwrow - w->sub_row_off;
        if (w->row > w->row_off) {
            size_t first_rows = line_wrap_rows(&w->buf->lines[w->row_off], text_cols);
            y_pos = (first_rows > w->sub_row_off ? first_rows - w->sub_row_off : 0) + cwrow;
            for (size_t r = w->row_off + 1; r < w->row; r++) {
                y_pos += line_wrap_rows(&w->buf->lines[r], text_cols);
            }
        }
        int cy = w->top + (int)y_pos + 1;
        int cx = w->left + gw + cwcol + 1;
        const char *cshape = (E.mode == MODE_INSERT) ? "\x1b[6 q" : "\x1b[2 q";
        render_comp_popup(&ab, cy, cx);
        ab_printf(&ab, "%s\x1b[%d;%dH", cshape, cy, cx);
    }

    ab_append(&ab, "\x1b[?25h", 6);
    ssize_t wr = write(STDOUT_FILENO, ab.buf, ab.len);
    (void)wr;
    if (ab.cap > 1024 * 1024) {
        free(ab.buf);
        ab.buf = NULL;
        ab.cap = 0;
    }
    ab.len = 0;
    E_render_ab = ab;
}

static void enter_command_mode(EditorMode mode) {
    E.prev_mode = E.mode;
    E.mode = mode;
    E.cmd_len = 0;
    E.cmd_buf[0] = '\0';
    E.status_msg[0] = '\0';
    if (E.cur_win) {
        E.search_orig_row = E.cur_win->row;
        E.search_orig_col = E.cur_win->col;
        E.search_orig_row_off = E.cur_win->row_off;
        E.search_orig_col_off = E.cur_win->col_off;
    }
    E.search_orig_tree_sel = E.tree_sel;
    E.search_orig_tree_off = E.tree_off;
}

static void restore_search_orig_pos(void) {
    if (E.tree_open && E.tree_focused) {
        E.tree_sel = E.search_orig_tree_sel;
        E.tree_off = E.search_orig_tree_off;
    } else if (E.cur_win) {
        E.cur_win->row = E.search_orig_row;
        E.cur_win->col = E.search_orig_col;
        E.cur_win->pref_col = E.search_orig_col;
        E.cur_win->row_off = E.search_orig_row_off;
        E.cur_win->col_off = E.search_orig_col_off;
    }
}

static void process_command_or_search_key(int key) {
    if (key == KEY_ESC || key == KEY_CTRL_C) {
        E.comp_open = false;
        restore_search_orig_pos();
        E.mode = (E.prev_mode == MODE_VISUAL || E.prev_mode == MODE_VISUAL_LINE)
                     ? E.prev_mode
                     : MODE_NORMAL;
        E.cmd_len = 0;
        E.cmd_buf[0] = '\0';
        return;
    }
    if (E.mode == MODE_COMMAND && key == KEY_TAB) {
        if (!E.comp_open) comp_update_path_cmd();
        if (E.comp_open && E.comp_count > 0) {
            int arg_off = cmd_get_path_arg_offset(E.cmd_buf);
            if (arg_off >= 0) {
                const char *arg = E.cmd_buf + arg_off;
                const char *sl = strrchr(arg, '/');
                size_t rep_at = sl ? (size_t)(arg_off + (sl - arg) + 1) : (size_t)arg_off;
                const char *cand = E.comp_items[E.comp_sel];
                size_t clen = strlen(cand);
                if (rep_at + clen < sizeof(E.cmd_buf)) {
                    memcpy(E.cmd_buf + rep_at, cand, clen + 1);
                    E.cmd_len = rep_at + clen;
                    E.comp_open = false;
                    E.comp_count = 0;
                    if (clen > 0 && cand[clen - 1] == '/') {
                        comp_update_path_cmd();
                    }
                }
            }
        }
        return;
    }
    if (E.mode == MODE_COMMAND && E.comp_open && E.comp_count > 0 && (key == KEY_ARROW_DOWN || key == KEY_ARROW_UP || key == KEY_CTRL_J || key == KEY_CTRL_K)) {
        if (key == KEY_ARROW_DOWN || key == KEY_CTRL_J) E.comp_sel = (E.comp_sel + 1) % E.comp_count;
        else E.comp_sel = (E.comp_sel + E.comp_count - 1) % E.comp_count;
        return;
    }
    if (E.mode == MODE_COMMAND && key == KEY_CTRL_L) {
        if (E.comp_open && E.comp_count > 0) {
            int arg_off = cmd_get_path_arg_offset(E.cmd_buf);
            if (arg_off >= 0) {
                const char *arg = E.cmd_buf + arg_off;
                const char *sl = strrchr(arg, '/');
                size_t rep_at = sl ? (size_t)(arg_off + (sl - arg) + 1) : (size_t)arg_off;
                const char *cand = E.comp_items[E.comp_sel];
                size_t clen = strlen(cand);
                if (rep_at + clen < sizeof(E.cmd_buf)) {
                    memcpy(E.cmd_buf + rep_at, cand, clen + 1);
                    E.cmd_len = rep_at + clen;
                    E.comp_open = false;
                    E.comp_count = 0;
                    if (clen > 0 && cand[clen - 1] == '/') {
                        comp_update_path_cmd();
                    }
                }
            }
        }
        return;
    }
    if (key == KEY_ENTER) {
        if (E.mode == MODE_COMMAND && E.comp_open && E.comp_count > 0) {
            int arg_off = cmd_get_path_arg_offset(E.cmd_buf);
            if (arg_off >= 0) {
                const char *arg = E.cmd_buf + arg_off;
                const char *sl = strrchr(arg, '/');
                size_t rep_at = sl ? (size_t)(arg_off + (sl - arg) + 1) : (size_t)arg_off;
                const char *cand = E.comp_items[E.comp_sel];
                size_t clen = strlen(cand);
                if (rep_at + clen < sizeof(E.cmd_buf)) {
                    memcpy(E.cmd_buf + rep_at, cand, clen + 1);
                    E.cmd_len = rep_at + clen;
                    E.comp_open = false;
                    E.comp_count = 0;
                    if (clen > 0 && cand[clen - 1] == '/') {
                        comp_update_path_cmd();
                    }
                    return;
                }
            }
        }
        E.comp_open = false;
        EditorMode m = E.mode;
        char copy[512];
        memcpy(copy, E.cmd_buf, sizeof(copy));
        E.mode = MODE_NORMAL;
        E.cmd_len = 0;
        E.cmd_buf[0] = '\0';

        if (m == MODE_COMMAND) {
            restore_search_orig_pos();
            execute_command(copy);
        } else {
            if (copy[0]) {
                snprintf(E.search_query, sizeof(E.search_query), "%s", copy);
            }
            restore_search_orig_pos();
            if (E.tree_open && E.tree_focused) {
                tree_perform_search(E.search_query, true);
            } else {
                perform_search(E.search_query, true);
            }
        }
        return;
    }
    if (key == KEY_BACKSPACE || key == KEY_CTRL_H) {
        if (E.cmd_len > 0) {
            E.cmd_len = utf8_prev(E.cmd_buf, E.cmd_len);
            E.cmd_buf[E.cmd_len] = '\0';
            if (E.mode == MODE_COMMAND) comp_update_path_cmd();
            preview_jump_to_match_if_hidden();
        } else {
            E.comp_open = false;
            restore_search_orig_pos();
            E.mode = MODE_NORMAL;
        }
        return;
    }
    if (key == KEY_CTRL_W) {
        while (E.cmd_len > 0 && E.cmd_buf[E.cmd_len - 1] == ' ') E.cmd_len--;
        while (E.cmd_len > 0 && E.cmd_buf[E.cmd_len - 1] != ' ') E.cmd_len--;
        E.cmd_buf[E.cmd_len] = '\0';
        if (E.mode == MODE_COMMAND) comp_update_path_cmd();
        preview_jump_to_match_if_hidden();
        return;
    }
    if (key >= KEY_UNICODE_BASE && key <= KEY_UNICODE_BASE + 0x10FFFF) {
        char u8[5];
        size_t ulen = encode_utf8_cp((uint32_t)(key - KEY_UNICODE_BASE), u8);
        if (ulen > 0 && E.cmd_len + ulen < sizeof(E.cmd_buf)) {
            memcpy(E.cmd_buf + E.cmd_len, u8, ulen);
            E.cmd_len += ulen;
            E.cmd_buf[E.cmd_len] = '\0';
            if (E.mode == MODE_COMMAND) comp_update_path_cmd();
            preview_jump_to_match_if_hidden();
        }
    } else if (key >= 32 && key < 256 && key != 127) {
        if (E.cmd_len + 1 < sizeof(E.cmd_buf)) {
            E.cmd_buf[E.cmd_len++] = (char)key;
            E.cmd_buf[E.cmd_len] = '\0';
            if (E.mode == MODE_COMMAND) comp_update_path_cmd();
            preview_jump_to_match_if_hidden();
        }
    }
}

static void mouse_coords_to_pos(WinNode *w, int mx, int my, size_t *out_row, size_t *out_col) {
    int rel_y = my - w->top;
    if (rel_y < 0) rel_y = 0;
    if (rel_y >= w->height - 1) rel_y = w->height - 2;

    int gw = gutter_width(w->buf);
    int text_cols = (w->width > gw) ? (w->width - gw) : 1;
    int click_vcol = mx - w->left - gw;
    if (click_vcol < 0) click_vcol = 0;

    size_t target_row = w->row_off;
    size_t target_sub = w->sub_row_off;
    int cur_y = 0;
    while (target_row < w->buf->num_lines) {
        size_t nrows = line_wrap_rows(&w->buf->lines[target_row], text_cols);
        size_t avail = (nrows > target_sub) ? (nrows - target_sub) : 1;
        if (cur_y + (int)avail > rel_y) {
            target_sub += (size_t)(rel_y - cur_y);
            break;
        }
        cur_y += (int)avail;
        if (target_row + 1 >= w->buf->num_lines) {
            target_sub = nrows - 1;
            break;
        }
        target_row++;
        target_sub = 0;
    }
    if (target_row >= w->buf->num_lines) target_row = w->buf->num_lines - 1;

    Line *l = &w->buf->lines[target_row];
    size_t wrow = 0;
    int wcol = 0;
    size_t vcol = 0, byte_col = 0;
    while (byte_col < l->len) {
        if (wrow == target_sub && wcol >= click_vcol) break;
        if (wrow > target_sub) break;
        if (l->data[byte_col] == '\t') {
            size_t adv = TAB_WIDTH - (vcol % TAB_WIDTH);
            for (size_t s = 0; s < adv; s++) {
                if (wcol >= text_cols) {
                    wrow++;
                    wcol = 0;
                }
                if (wrow > target_sub) break;
                wcol++;
                vcol++;
            }
            if (wrow > target_sub) break;
            byte_col++;
        } else {
            if (wcol >= text_cols) {
                wrow++;
                wcol = 0;
            }
            if (wrow > target_sub) break;
            wcol++;
            vcol++;
            byte_col = utf8_next(l->data, l->len, byte_col);
        }
    }
    *out_row = target_row;
    *out_col = byte_col;
}

static void handle_mouse_event(void) {
    int btn = E.mouse_btn;
    int mx = E.mouse_x - 1;
    int my = E.mouse_y - 1;

    if (btn == 64 || btn == 65) {
        if (E.tree_open && mx < E.tree_width) {
            if (btn == 64) {
                for (int i = 0; i < 3 && E.tree_off > 0; i++) E.tree_off--;
            } else {
                for (int i = 0; i < 3 && E.tree_off + 1 < E.tree_count; i++) E.tree_off++;
            }
            return;
        }
        WinNode *w = E.cur_win;
        int text_rows = w->height - 1;
        if (text_rows < 1) text_rows = 1;
        if (btn == 64) {
            for (int i = 0; i < 3 && w->row_off > 0; i++) {
                w->row_off--;
                if (w->row >= w->row_off + (size_t)text_rows) {
                    w->row = w->row_off + (size_t)text_rows - 1;
                    clamp_cursor(w, E.mode);
                }
            }
        } else {
            for (int i = 0; i < 3 && w->row_off + 1 < w->buf->num_lines; i++) {
                w->row_off++;
                if (w->row < w->row_off) {
                    w->row = w->row_off;
                    clamp_cursor(w, E.mode);
                }
            }
        }
        return;
    }

    if (!E.mouse_press) {
        E.mouse_dragging = false;
        return;
    }

    bool is_motion = (btn & 32) != 0;
    if ((btn & 3) == 0 && !is_motion) {
        if (E.tree_open && mx < E.tree_width) {
            E.tree_focused = true;
            E.term_focused = false;
            E.mouse_dragging = false;
            if (my < E.screen_rows - 2) {
                size_t idx = E.tree_off + (size_t)my;
                if (idx < E.tree_count) {
                E.tree_sel = idx;
                TreeEntry *e = &E.tree_items[idx];
                if (e->is_dir) {
                    tree_set_expanded(e->path, !e->is_expanded);
                    tree_rebuild();
                } else {
                    tree_open_file(e->path);
                }
                }
            }
            return;
        }
        if (E.term_open && mx >= E.term_left) {
            E.term_focused = true;
            E.tree_focused = false;
            E.mouse_dragging = false;
            return;
        }
        E.term_focused = false;
        E.tree_focused = false;
        if (E.num_tabs > 1 && my == 0) {
            int ed_left = E.tree_open ? (E.tree_width + 1) : 0;
            int ed_cols = E.screen_cols - ed_left - (E.term_open ? (E.screen_cols - E.term_left + 1) : 0);
            if (ed_cols < 8) ed_cols = 8;
            if (mx >= ed_left && mx < ed_left + ed_cols) {
                int rel_x = mx - ed_left;
                int used = 0;
                for (int i = 0; i < E.num_tabs && used < ed_cols; i++) {
                    WinNode *tw = (i == E.cur_tab) ? E.cur_win : E.tabs[i].cur_win;
                    const char *fname = (tw && tw->buf && tw->buf->filename && tw->buf->filename[0]) ? tw->buf->filename : "[No Name]";
                    const char *sl = strrchr(fname, '/');
                    const char *base = sl ? sl + 1 : fname;
                    bool dirty = (tw && tw->buf && tw->buf->dirty);
                    char lbl[96];
                    snprintf(lbl, sizeof(lbl), " %d:%s%s ", i + 1, base, dirty ? "+" : "");
                    int llen = (int)strlen(lbl);
                    if (used + llen > ed_cols) llen = ed_cols - used;
                    if (llen <= 0) break;
                    if (rel_x >= used && rel_x < used + llen) {
                        E.mouse_dragging = false;
                        tab_switch(i);
                        return;
                    }
                    used += llen;
                }
                E.mouse_dragging = false;
                return;
            }
        }
        WinNode *leaves[64];
        size_t count = 0;
        win_collect_leaves(E.root, leaves, &count, 64);
        for (size_t i = 0; i < count; i++) {
            WinNode *w = leaves[i];
            if (mx >= w->left && mx < w->left + w->width &&
                my >= w->top && my < w->top + w->height - 1) {
                E.cur_win = w;
                size_t tr = 0, tc = 0;
                mouse_coords_to_pos(w, mx, my, &tr, &tc);
                if (E.mode == MODE_VISUAL || E.mode == MODE_VISUAL_LINE) {
                    E.mode = MODE_NORMAL;
                }
                w->row = tr;
                w->col = tc;
                w->pref_col = tc;
                clamp_cursor(w, E.mode);
                E.mouse_dragging = true;
                E.mouse_drag_row = w->row;
                E.mouse_drag_col = w->col;
                return;
            }
        }
    } else if ((btn & 3) == 0 && is_motion && E.mouse_dragging && !E.term_focused) {
        WinNode *w = E.cur_win;
        size_t tr = 0, tc = 0;
        mouse_coords_to_pos(w, mx, my, &tr, &tc);
        if (tr != E.mouse_drag_row || tc != E.mouse_drag_col) {
            if (E.mode == MODE_NORMAL) {
                E.vis_row = E.mouse_drag_row;
                E.vis_col = E.mouse_drag_col;
                E.mode = MODE_VISUAL;
            }
            w->row = tr;
            w->col = tc;
            w->pref_col = tc;
            clamp_cursor(w, E.mode);
        }
    }
}

static bool line_is_include_directive(const Line *l, size_t col) {
    size_t i = 0;
    while (i < col && (l->data[i] == ' ' || l->data[i] == '\t')) i++;
    if (col - i < 8 || strncmp(l->data + i, "#include", 8) != 0) return false;
    i += 8;
    if (i == col) return true;
    if (l->data[i] != ' ' && l->data[i] != '\t') return false;
    while (i < col && (l->data[i] == ' ' || l->data[i] == '\t')) i++;
    return i == col;
}

static char autopair_close_for(const Line *l, size_t col, char open_ch) {
    switch (open_ch) {
        case '(': return ')';
        case '[': return ']';
        case '{': return '}';
        case '<': return line_is_include_directive(l, col) ? '>' : 0;
        case '"': return '"';
        case '\'': return '\'';
        default: return 0;
    }
}


static void process_insert_key(int key) {
    WinNode *w = E.cur_win;
    switch (key) {
        case KEY_CTRL_N:
            if (E.comp_open && E.comp_count > 0) {
                E.comp_sel = (E.comp_sel + 1) % E.comp_count;
            } else {
                comp_update_ex(1);
            }
            break;
        case KEY_CTRL_P:
            if (E.comp_open && E.comp_count > 0) {
                E.comp_sel = (E.comp_sel + E.comp_count - 1) % E.comp_count;
            } else {
                comp_update_ex(1);
            }
            break;
        case KEY_CTRL_C:
            yank_entire_file(w->buf);
            break;
        case KEY_ESC:
            E.comp_open = false;
            E.mode = MODE_NORMAL;
            if (w->col > 0) {
                w->col = utf8_prev(w->buf->lines[w->row].data, w->col);
            }
            w->pref_col = w->col;
            clamp_cursor(w, MODE_NORMAL);
            lsp_did_change(w->buf);
            break;
        case KEY_CTRL_T:
            E.comp_open = false;
            E.marks_open = true;
            E.marks_sel = 0;
            E.marks_off = 0;
            break;
        case KEY_CTRL_Q:
            win_close_current(true);
            break;
        case KEY_MOUSE:
            handle_mouse_event();
            break;
        case KEY_CTRL_ARROW_LEFT:
            E.comp_open = false;
            move_word_back(w, false);
            break;
        case KEY_CTRL_ARROW_RIGHT:
            E.comp_open = false;
            move_word_forward(w, false, false);
            break;
        case KEY_CTRL_H:
        case KEY_ARROW_LEFT:
            move_left(w, MODE_INSERT);
            comp_update_path_insert();
            break;
        case KEY_CTRL_J:
            if (E.comp_open && E.comp_count > 0) E.comp_sel = (E.comp_sel + 1) % E.comp_count;
            else move_down(w, MODE_INSERT);
            break;
        case KEY_ARROW_DOWN:
            if (E.comp_open && E.comp_count > 0) E.comp_sel = (E.comp_sel + 1) % E.comp_count;
            else move_down(w, MODE_INSERT);
            break;
        case KEY_CTRL_K:
            if (E.comp_open && E.comp_count > 0) E.comp_sel = (E.comp_sel + E.comp_count - 1) % E.comp_count;
            else move_up(w, MODE_INSERT);
            break;
        case KEY_ARROW_UP:
            if (E.comp_open && E.comp_count > 0) E.comp_sel = (E.comp_sel + E.comp_count - 1) % E.comp_count;
            else move_up(w, MODE_INSERT);
            break;
        case KEY_CTRL_L:
            if (E.comp_open && E.comp_count > 0) {
                comp_accept();
            } else {
                move_right(w, MODE_INSERT);
                comp_update_path_insert();
            }
            break;
        case KEY_ARROW_RIGHT:
            move_right(w, MODE_INSERT);
            comp_update_path_insert();
            break;
        case KEY_HOME:
            w->col = 0;
            w->pref_col = 0;
            comp_update_path_insert();
            break;
        case KEY_END:
            w->col = w->buf->lines[w->row].len;
            w->pref_col = w->col;
            comp_update_path_insert();
            break;
        case KEY_ENTER:
            if (E.comp_open && E.comp_count > 0) comp_accept();
            else insert_newline_at_cursor();
            break;
        case KEY_BACKSPACE:
            insert_backspace();
            comp_update_path_insert();
            break;
        case KEY_DEL: {
            Line *l = &w->buf->lines[w->row];
            if (w->col < l->len) {
                size_t nc = utf8_next(l->data, l->len, w->col);
                line_delete_range(l, w->col, nc - w->col);
                w->buf->dirty = true; w->buf->edit_seq++;
            } else if (w->row + 1 < w->buf->num_lines) {
                Line *nl = &w->buf->lines[w->row + 1];
                if (nl->len > 0) line_insert_bytes(l, l->len, nl->data, nl->len);
                buffer_delete_line(w->buf, w->row + 1);
                w->buf->dirty = true; w->buf->edit_seq++;
            }
            comp_update_path_insert();
            break;
        }
        case KEY_CTRL_W:
            insert_delete_word_back();
            comp_update_path_insert();
            break;
        case KEY_CTRL_E:
            delete_word_forward();
            comp_update_path_insert();
            break;
        case KEY_CTRL_Z:
            buffer_undo(w);
            clamp_cursor(w, MODE_INSERT);
            E.comp_open = false;
            break;
        case KEY_CTRL_R:
            buffer_redo(w);
            clamp_cursor(w, MODE_INSERT);
            E.comp_open = false;
            break;
        case KEY_TAB:
            if (E.comp_open && E.comp_count > 0) comp_accept();
            else insert_char_at_cursor('\t');
            break;
        default:
            if (key >= KEY_UNICODE_BASE && key <= KEY_UNICODE_BASE + 0x10FFFF) {
                char u8[5];
                size_t ulen = encode_utf8_cp((uint32_t)(key - KEY_UNICODE_BASE), u8);
                if (ulen > 0) {
                    line_insert_bytes(&w->buf->lines[w->row], w->col, u8, ulen);
                    w->col += ulen;
                    w->pref_col = w->col;
                    w->buf->dirty = true;
                    w->buf->edit_seq++;
                    comp_update_path_insert();
                }
            } else if (key >= 32 && key < 256 && key != 127) {
                Line *l = &w->buf->lines[w->row];
                char ch = (char)key;
                if (ch == '}' && w->col > 0) {
                    bool only_ws = true;
                    for (size_t k = 0; k < w->col; k++) {
                        if (l->data[k] != ' ' && l->data[k] != '\t') { only_ws = false; break; }
                    }
                    if (only_ws) {
                        if (l->data[w->col - 1] == '\t') {
                            line_delete_range(l, w->col - 1, 1);
                            w->col--;
                        } else if (w->col >= TAB_WIDTH) {
                            bool four_sp = true;
                            for (size_t k = w->col - TAB_WIDTH; k < w->col; k++) {
                                if (l->data[k] != ' ') { four_sp = false; break; }
                            }
                            if (four_sp) {
                                line_delete_range(l, w->col - TAB_WIDTH, TAB_WIDTH);
                                w->col -= TAB_WIDTH;
                            }
                        }
                        w->pref_col = w->col;
                    }
                }
                char close_ch = autopair_close_for(l, w->col, ch);
                if (close_ch && w->col < l->len && !isspace((unsigned char)l->data[w->col])) {
                    close_ch = 0;
                }
                if (close_ch) {
                    char pair[2] = {ch, close_ch};
                    line_insert_bytes(l, w->col, pair, 2);
                    w->col++;
                    w->pref_col = w->col;
                    w->buf->dirty = true;
                    w->buf->edit_seq++;
                    E.comp_open = false;
                } else {
                    insert_char_at_cursor(key);
                    comp_update_path_insert();
                }
            }
            break;
    }
}

static void clear_pending(void) {
    E.op_char = 0;
    E.motion_prefix = 0;
    E.space_seq = 0;
    E.count1 = 0;
    E.has_count1 = false;
    E.count2 = 0;
    E.has_count2 = false;
}

static void apply_op_motion(WinNode *w, int op, size_t sr, size_t sc,
                            bool linewise, bool inclusive, bool moved) {
    size_t er = w->row;
    size_t ec = w->col;

    if (op == 0) return;

    if (linewise) {
        size_t r1 = (sr <= er) ? sr : er;
        size_t r2 = (sr <= er) ? er : sr;
        if (op == 'y') {
            yank_lines_range(w->buf, r1, r2);
            w->row = sr;
            w->col = sc;
            w->pref_col = sc;
            set_status(false, "%zu line%s yanked", r2 - r1 + 1, (r2 == r1) ? "" : "s");
        } else if (op == 'd' || op == 'c') {
            buffer_push_undo(w->buf, sr, sc);
            delete_lines_range(w, r1, r2);
            if (op == 'c') E.mode = MODE_INSERT;
        }
        return;
    }

    if (!moved && sr == er && sc == ec && !inclusive) return;

    size_t r1, c1, r2, c2;
    if (sr < er || (sr == er && sc <= ec)) {
        r1 = sr; c1 = sc; r2 = er; c2 = ec;
    } else {
        r1 = er; c1 = ec; r2 = sr; c2 = sc;
        inclusive = false;
    }

    if (op == 'y') {
        yank_char_range(w->buf, r1, c1, r2, c2, inclusive);
        w->row = sr;
        w->col = sc;
        w->pref_col = sc;
    } else if (op == 'd' || op == 'c') {
        buffer_push_undo(w->buf, sr, sc);
        delete_char_range(w, r1, c1, r2, c2, inclusive);
        if (op == 'c') E.mode = MODE_INSERT;
    }
}


static void get_comment_syntax(const Buffer *b, const char **prefix, const char **suffix) {
    *prefix = "// ";
    *suffix = "";
    FileLang lang = detect_buf_lang(b);
    if (lang == LANG_C || lang == LANG_JS || lang == LANG_RS || lang == LANG_GO) {
        *prefix = "// ";
        *suffix = "";
        return;
    }
    if (lang == LANG_PY || lang == LANG_SH || lang == LANG_FISH || lang == LANG_MAKE) {
        *prefix = "# ";
        *suffix = "";
        return;
    }
    if (lang == LANG_LUA) {
        *prefix = "-- ";
        *suffix = "";
        return;
    }
    if (lang == LANG_MD) {
        *prefix = "<!-- ";
        *suffix = " -->";
        return;
    }
    if (b && b->filename && b->filename[0]) {
        const char *dot = strrchr(b->filename, '.');
        if (dot) {
            if (strcasecmp(dot, ".json") == 0) {
                *prefix = "// ";
                *suffix = "";
                return;
            }
            if (strcasecmp(dot, ".css") == 0) {
                *prefix = "/* ";
                *suffix = " */";
                return;
            }
            if (strcasecmp(dot, ".html") == 0 || strcasecmp(dot, ".htm") == 0 ||
                strcasecmp(dot, ".xml") == 0 || strcasecmp(dot, ".svg") == 0) {
                *prefix = "<!-- ";
                *suffix = " -->";
                return;
            }
            if (strcasecmp(dot, ".sql") == 0 || strcasecmp(dot, ".hs") == 0 ||
                strcasecmp(dot, ".elm") == 0 || strcasecmp(dot, ".ada") == 0) {
                *prefix = "-- ";
                *suffix = "";
                return;
            }
            if (strcasecmp(dot, ".vim") == 0 || strcasecmp(dot, ".lisp") == 0 ||
                strcasecmp(dot, ".el") == 0 || strcasecmp(dot, ".clj") == 0 ||
                strcasecmp(dot, ".scm") == 0 || strcasecmp(dot, ".asm") == 0) {
                *prefix = "; ";
                *suffix = "";
                return;
            }
            if (strcasecmp(dot, ".tex") == 0 || strcasecmp(dot, ".erl") == 0) {
                *prefix = "% ";
                *suffix = "";
                return;
            }
            if (strcasecmp(dot, ".java") == 0 || strcasecmp(dot, ".cs") == 0 ||
                strcasecmp(dot, ".kt") == 0 || strcasecmp(dot, ".swift") == 0 ||
                strcasecmp(dot, ".php") == 0 || strcasecmp(dot, ".zig") == 0 ||
                strcasecmp(dot, ".dart") == 0 || strcasecmp(dot, ".scala") == 0 ||
                strcasecmp(dot, ".scss") == 0 || strcasecmp(dot, ".less") == 0) {
                *prefix = "// ";
                *suffix = "";
                return;
            }
            if (strcasecmp(dot, ".rb") == 0 || strcasecmp(dot, ".pl") == 0 ||
                strcasecmp(dot, ".r") == 0 || strcasecmp(dot, ".jl") == 0 ||
                strcasecmp(dot, ".nim") == 0) {
                *prefix = "# ";
                *suffix = "";
                return;
            }
        }
    }
    if (lang == LANG_DATA) {
        *prefix = "# ";
        *suffix = "";
        return;
    }
    if (E.lsp_active && E.lsp_cmd[0]) {
        if (strstr(E.lsp_cmd, "pyright") || strstr(E.lsp_cmd, "pylsp") ||
            strstr(E.lsp_cmd, "ruff") || strstr(E.lsp_cmd, "jedi") ||
            strstr(E.lsp_cmd, "bash") || strstr(E.lsp_cmd, "fish")) {
            *prefix = "# ";
            *suffix = "";
            return;
        }
        if (strstr(E.lsp_cmd, "lua")) {
            *prefix = "-- ";
            *suffix = "";
            return;
        }
        if (strstr(E.lsp_cmd, "clangd") || strstr(E.lsp_cmd, "rust") ||
            strstr(E.lsp_cmd, "gopls") || strstr(E.lsp_cmd, "typescript") ||
            strstr(E.lsp_cmd, "vtsls") || strstr(E.lsp_cmd, "zls")) {
            *prefix = "// ";
            *suffix = "";
            return;
        }
    }
    *prefix = "# ";
    *suffix = "";
}

static size_t trim_len_ws(const char *s, size_t len) {
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t')) len--;
    return len;
}


static void indent_lines_range(WinNode *w, size_t sr, size_t er, bool indent, int count) {
    Buffer *b = w->buf;
    if (b->num_lines == 0) return;
    if (sr >= b->num_lines) sr = b->num_lines - 1;
    if (er >= b->num_lines) er = b->num_lines - 1;
    if (sr > er) { size_t t = sr; sr = er; er = t; }
    if (count < 1) count = 1;

    buffer_push_undo(b, w->row, w->col);
    bool changed = false;
    for (int rep = 0; rep < count; rep++) {
        for (size_t r = sr; r <= er; r++) {
            Line *l = &b->lines[r];
            if (indent) {
                if (l->len == 0 && sr != er) continue;
                line_insert_bytes(l, 0, "    ", TAB_WIDTH);
                if (r == w->row) {
                    w->col += TAB_WIDTH;
                    w->pref_col = w->col;
                }
                if (E.mode == MODE_VISUAL && r == E.vis_row) {
                    E.vis_col += TAB_WIDTH;
                }
                changed = true;
            } else {
                size_t rem = 0;
                if (l->len > 0 && l->data[0] == '\t') {
                    rem = 1;
                } else {
                    while (rem < TAB_WIDTH && rem < l->len && l->data[rem] == ' ') rem++;
                }
                if (rem > 0) {
                    line_delete_range(l, 0, rem);
                    if (r == w->row) {
                        w->col = (w->col >= rem) ? (w->col - rem) : 0;
                        w->pref_col = w->col;
                    }
                    if (E.mode == MODE_VISUAL && r == E.vis_row) {
                        E.vis_col = (E.vis_col >= rem) ? (E.vis_col - rem) : 0;
                    }
                    changed = true;
                }
            }
        }
    }
    if (changed) {
        b->dirty = true;
        b->edit_seq++;
        lsp_did_change(b);
    }
    clamp_cursor(w, E.mode);
}

static void toggle_comment_lines(WinNode *w, size_t sr, size_t er) {
    Buffer *b = w->buf;
    if (b->num_lines == 0) return;
    if (sr >= b->num_lines) sr = b->num_lines - 1;
    if (er >= b->num_lines) er = b->num_lines - 1;
    if (sr > er) { size_t t = sr; sr = er; er = t; }

    const char *pref = "// ";
    const char *suff = "";
    get_comment_syntax(b, &pref, &suff);

    size_t pref_len = strlen(pref);
    size_t suff_len = strlen(suff);
    size_t pref_trim = trim_len_ws(pref, pref_len);
    const char *suff_trim = suff;
    while (*suff_trim == ' ' || *suff_trim == '\t') suff_trim++;
    size_t suff_trim_len = strlen(suff_trim);

    bool any_nonblank = false;
    bool all_commented = true;
    size_t min_indent = (size_t)-1;

    for (size_t r = sr; r <= er; r++) {
        Line *l = &b->lines[r];
        size_t ind = 0;
        while (ind < l->len && (l->data[ind] == ' ' || l->data[ind] == '\t')) ind++;
        if (ind == l->len) continue;
        any_nonblank = true;
        if (ind < min_indent) min_indent = ind;
        if (l->len - ind < pref_trim || memcmp(l->data + ind, pref_trim ? pref : "", pref_trim) != 0) {
            all_commented = false;
        } else if (suff_trim_len > 0) {
            size_t tlen = trim_len_ws(l->data, l->len);
            if (tlen < ind + pref_trim + suff_trim_len ||
                memcmp(l->data + tlen - suff_trim_len, suff_trim, suff_trim_len) != 0) {
                all_commented = false;
            }
        }
    }

    if (!any_nonblank) {
        all_commented = false;
        min_indent = 0;
    }

    buffer_push_undo(b, w->row, w->col);
    for (size_t r = sr; r <= er; r++) {
        Line *l = &b->lines[r];
        if (all_commented) {
            size_t ind = 0;
            while (ind < l->len && (l->data[ind] == ' ' || l->data[ind] == '\t')) ind++;
            if (ind == l->len) continue;
            if (l->len - ind >= pref_len && memcmp(l->data + ind, pref, pref_len) == 0) {
                line_delete_range(l, ind, pref_len);
            } else if (l->len - ind >= pref_trim && memcmp(l->data + ind, pref_trim ? pref : "", pref_trim) == 0) {
                line_delete_range(l, ind, pref_trim);
            }
            if (suff_trim_len > 0) {
                size_t tlen = trim_len_ws(l->data, l->len);
                if (tlen >= suff_len && memcmp(l->data + tlen - suff_len, suff, suff_len) == 0) {
                    line_delete_range(l, tlen - suff_len, suff_len);
                } else if (tlen >= suff_trim_len && memcmp(l->data + tlen - suff_trim_len, suff_trim, suff_trim_len) == 0) {
                    line_delete_range(l, tlen - suff_trim_len, suff_trim_len);
                }
            }
        } else {
            if (any_nonblank) {
                size_t ind = 0;
                while (ind < l->len && (l->data[ind] == ' ' || l->data[ind] == '\t')) ind++;
                if (ind == l->len) continue;
            }
            size_t ins_at = (min_indent <= l->len) ? min_indent : l->len;
            line_insert_bytes(l, ins_at, pref, pref_len);
            if (suff_len > 0) {
                line_insert_bytes(l, l->len, suff, suff_len);
            }
        }
    }
    b->dirty = true;
    b->edit_seq++;
    lsp_did_change(b);
    clamp_cursor(w, E.mode);
}

static bool is_man_word_char(unsigned char c) {
    return is_word_char(c) || c == '-' || c == '.';
}

static void open_man_in_term(void) {
    if (!E.cur_win || !E.cur_win->buf) return;
    WinNode *w = E.cur_win;
    Line *l = &w->buf->lines[w->row];
    if (l->len == 0) {
        set_status(true, "No word under cursor");
        return;
    }
    size_t col = (w->col < l->len) ? w->col : l->len - 1;
    if (!is_man_word_char((unsigned char)l->data[col])) {
        set_status(true, "No word under cursor");
        return;
    }
    size_t s = col;
    while (s > 0 && is_man_word_char((unsigned char)l->data[s - 1])) s--;
    size_t e = col + 1;
    while (e < l->len && is_man_word_char((unsigned char)l->data[e])) e++;
    size_t wlen = e - s;
    if (wlen == 0 || wlen >= 128) {
        set_status(true, "No word under cursor");
        return;
    }
    char word[128];
    memcpy(word, l->data + s, wlen);
    word[wlen] = '\0';

    if (!E.term_open) term_toggle_right();
    if (!E.term_open || E.term_fd < 0) return;
    E.term_focused = true;
    E.tree_focused = false;
    char cmd[160];
    int n = snprintf(cmd, sizeof(cmd), "man %s\n", word);
    if (n > 0) {
        ssize_t r = write(E.term_fd, cmd, (size_t)n);
        (void)r;
    }
}

static void process_normal_or_visual_key(int key) {
    WinNode *w = E.cur_win;
    Buffer *b = w->buf;

    if (E.mode == MODE_VISUAL || E.mode == MODE_VISUAL_LINE) {
        b->has_last_vis = true;
        b->last_vis_mode = E.mode;
        b->last_vis_anchor_row = E.vis_row;
        b->last_vis_anchor_col = E.vis_col;
        b->last_vis_cur_row = w->row;
        b->last_vis_cur_col = w->col;
    }

    if (E.space_seq != 0) {
        int sp = E.space_seq;
        if (E.mode != MODE_NORMAL) {
            E.space_seq = 0;
        } else if (key == KEY_ESC || key == KEY_CTRL_C) {
            clear_pending();
            return;
        } else if (sp == 1) {
            if (key == 'c') {
                int nb = read_byte_timeout(220);
                if (nb == 'h') {
                    clear_pending();
                    E.help_open = true;
                    E.help_off = 0;
                    E.help_search_active = false;
                    E.help_query[0] = '\0';
                    E.help_qlen = 0;
                    E.help_has_match = false;
                    return;
                }
                clear_pending();
                tab_create();
                return;
            }
            if (key == 'n') {
                clear_pending();
                tab_next();
                return;
            }
            if (key == 'p') {
                clear_pending();
                tab_prev();
                return;
            }
            if (key >= '1' && key <= '9') {
                clear_pending();
                int idx = key - '1';
                if (idx < E.num_tabs) tab_switch(idx);
                return;
            }
            if (key == 'h' || key == 'j' || key == 'k' || key == 'l') {
                clear_pending();
                win_move_dir((char)key);
                return;
            }
            if (key == 'x') {
                clear_pending();
                win_close_current(false);
                return;
            }
            if (key == 'i') {
                clear_pending();
                win_split(SPLIT_V, NULL);
                return;
            }
            if (key == 'u') {
                clear_pending();
                win_split(SPLIT_H, NULL);
                return;
            }
            E.space_seq = 0;
        } else if (sp == 2) {
            E.space_seq = 0;
            if (key == 'h') {
                clear_pending();
                E.help_open = true;
                E.help_off = 0;
                E.help_search_active = false;
                E.help_query[0] = '\0';
                E.help_qlen = 0;
                E.help_has_match = false;
                return;
            }
        }
    }

    if (E.motion_prefix != 0) {
        int mp = E.motion_prefix;
        E.motion_prefix = 0;

        if (key == KEY_ESC || key == KEY_CTRL_C) {
            clear_pending();
            return;
        }

        if (mp == 'f' || mp == 'F') {
            if (key >= 32 && key < 256) {
                int eff = (E.has_count1 ? E.count1 : 1) * (E.has_count2 ? E.count2 : 1);
                size_t sr = w->row, sc = w->col;
                for (int i = 0; i < eff; i++) {
                    move_find_char(w, key, mp == 'f');
                }
                bool moved = (w->col != sc);
                if (E.op_char && moved) {
                    apply_op_motion(w, E.op_char, sr, sc, false, (mp == 'f'), moved);
                }
            }
            clear_pending();
            return;
        }

        if (mp == '[' || mp == ']') {
            if (key == mp) {
                size_t sr = w->row, sc = w->col;
                w->row = (mp == '[') ? 0 : (b->num_lines - 1);
                w->col = 0;
                w->pref_col = 0;
                clamp_cursor(w, E.mode);
                if (E.op_char) {
                    apply_op_motion(w, E.op_char, sr, sc, true, true, true);
                }
            }
            clear_pending();
            return;
        }

        if (mp == 'g') {
            if (key == 'g') {
                bool has_cnt = E.has_count1 || E.has_count2;
                int cnt = E.has_count2 ? E.count2 : (E.has_count1 ? E.count1 : 1);
                size_t target = (has_cnt && cnt >= 1) ? (size_t)(cnt - 1) : 0;
                if (target >= b->num_lines) target = b->num_lines - 1;
                size_t sr = w->row, sc = w->col;
                w->row = target;
                w->col = 0;
                w->pref_col = 0;
                clamp_cursor(w, E.mode);
                if (E.op_char) {
                    apply_op_motion(w, E.op_char, sr, sc, true, true, true);
                }
            } else if (key == 'v') {
                if (b->has_last_vis && b->num_lines > 0) {
                    size_t ar = b->last_vis_anchor_row;
                    size_t ac = b->last_vis_anchor_col;
                    size_t cr = b->last_vis_cur_row;
                    size_t cc = b->last_vis_cur_col;
                    if (ar >= b->num_lines) ar = b->num_lines - 1;
                    if (cr >= b->num_lines) cr = b->num_lines - 1;
                    if (ac > b->lines[ar].len) ac = b->lines[ar].len;
                    if (cc > b->lines[cr].len) cc = b->lines[cr].len;
                    E.vis_row = ar;
                    E.vis_col = ac;
                    w->row = cr;
                    w->col = cc;
                    w->pref_col = cc;
                    E.mode = b->last_vis_mode;
                    clamp_cursor(w, E.mode);
                }
            } else if (key == 'c') {
                if (E.mode == MODE_VISUAL_LINE) {
                    size_t sr, er;
                    visual_line_bounds(&sr, &er);
                    E.mode = MODE_NORMAL;
                    toggle_comment_lines(w, sr, er);
                } else if (E.mode == MODE_VISUAL) {
                    size_t sr, sc, er, ec;
                    visual_char_bounds(&sr, &sc, &er, &ec);
                    E.mode = MODE_NORMAL;
                    toggle_comment_lines(w, sr, er);
                } else {
                    int eff = (E.has_count1 ? E.count1 : 1) * (E.has_count2 ? E.count2 : 1);
                    size_t sr = w->row;
                    size_t er = sr + (size_t)(eff > 0 ? eff - 1 : 0);
                    if (er >= b->num_lines) er = b->num_lines - 1;
                    toggle_comment_lines(w, sr, er);
                }
            }
            clear_pending();
            return;
        }

        if (mp == KEY_CTRL_W) {
            clear_pending();
            switch (key) {
                case 's':
                case CTRL_KEY('s'):
                    win_split(SPLIT_H, NULL);
                    break;
                case 'v':
                case CTRL_KEY('v'):
                    win_split(SPLIT_V, NULL);
                    break;
                case 'w':
                case KEY_CTRL_W:
                    win_cycle_next();
                    break;
                case KEY_ARROW_LEFT:
                    win_move_dir('h');
                    break;
                case 'j':
                case KEY_CTRL_J:
                case KEY_ARROW_DOWN:
                    win_move_dir('j');
                    break;
                case 'k':
                case KEY_CTRL_K:
                case KEY_ARROW_UP:
                    win_move_dir('k');
                    break;
                case 'l':
                case KEY_CTRL_L:
                case KEY_ARROW_RIGHT:
                    win_move_dir('l');
                    break;
                case 'q':
                case 'c':
                    win_close_current(false);
                    break;
            }
            return;
        }
    }

    E.status_msg[0] = '\0';

    if (key >= '1' && key <= '9') {
        if (E.op_char == 0) {
            E.has_count1 = true;
            if (E.count1 < 100000) E.count1 = E.count1 * 10 + (key - '0');
        } else {
            E.has_count2 = true;
            if (E.count2 < 100000) E.count2 = E.count2 * 10 + (key - '0');
        }
        return;
    }
    if (key == '0' && ((E.op_char == 0 && E.has_count1) || (E.op_char != 0 && E.has_count2))) {
        if (E.op_char == 0) {
            if (E.count1 < 100000) E.count1 = E.count1 * 10;
        } else {
            if (E.count2 < 100000) E.count2 = E.count2 * 10;
        }
        return;
    }

    int eff_count = (E.has_count1 ? E.count1 : 1) * (E.has_count2 ? E.count2 : 1);

    if (E.mode == MODE_VISUAL || E.mode == MODE_VISUAL_LINE) {
        if (key == KEY_CTRL_J) {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            visual_move_lines(1);
            return;
        }
        if (key == KEY_CTRL_K) {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            visual_move_lines(-1);
            return;
        }
        if (key == 'd' || key == 'x') {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            visual_delete_selection();
            return;
        }
        if (key == 'c' || key == 's') {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            visual_delete_selection();
            E.mode = MODE_INSERT;
            return;
        }
        if (key == 'y') {
            clear_pending();
            visual_yank_selection();
            return;
        }
        if (key == 'z') {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            visual_toggle_case();
            return;
        }
        if (key == 'p' || key == 'P') {
            clear_pending();
            visual_paste_replace(eff_count);
            return;
        }
    }

    if (E.op_char != 0 && key == E.op_char) {
        int op = E.op_char;
        size_t sr = w->row;
        size_t er = sr + (size_t)eff_count - 1;
        if (er >= b->num_lines) er = b->num_lines - 1;
        clear_pending();
        if (op == 'y') {
            yank_lines_range(b, sr, er);
            set_status(false, "%zu line%s yanked", er - sr + 1, (er == sr) ? "" : "s");
        } else if (op == 'd') {
            buffer_push_undo(b, w->row, w->col);
            delete_lines_range(w, sr, er);
        } else if (op == 'c') {
            buffer_push_undo(b, w->row, w->col);
            delete_lines_range(w, sr, er);
            E.mode = MODE_INSERT;
        }
        return;
    }

    size_t sr = w->row, sc = w->col;

    switch (key) {
        case KEY_CTRL_C:
            clear_pending();
            yank_entire_file(b);
            break;
        case ' ':
            if (E.mode == MODE_NORMAL) {
                clear_pending();
                E.space_seq = 1;
            }
            break;
        case KEY_ESC:
            clear_pending();
            E.search_hl_active = false;
            E.mode = MODE_NORMAL;
            clamp_cursor(w, MODE_NORMAL);
            break;

        case KEY_CTRL_ARROW_LEFT:
            for (int i = 0; i < eff_count; i++) move_word_back(w, false);
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->row != sr || w->col != sc));
            clear_pending();
            break;
        case KEY_CTRL_ARROW_RIGHT:
            for (int i = 0; i < eff_count; i++) {
                bool op_last = (E.op_char != 0 && i == eff_count - 1);
                move_word_forward(w, false, op_last);
            }
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->row != sr || w->col != sc));
            clear_pending();
            break;
        case 'h':
        case KEY_ARROW_LEFT:
            for (int i = 0; i < eff_count; i++) move_left(w, E.mode);
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->row != sr || w->col != sc));
            clear_pending();
            break;
        case 'j':
        case KEY_ARROW_DOWN:
            for (int i = 0; i < eff_count; i++) move_down(w, E.mode);
            apply_op_motion(w, E.op_char, sr, sc, true, true, true);
            clear_pending();
            break;
        case 'k':
        case KEY_ARROW_UP:
            for (int i = 0; i < eff_count; i++) move_up(w, E.mode);
            apply_op_motion(w, E.op_char, sr, sc, true, true, true);
            clear_pending();
            break;
        case 'l':
        case KEY_ARROW_RIGHT:
            for (int i = 0; i < eff_count; i++) move_right(w, E.mode);
            if (E.op_char && w->row == sr && w->col == sc && b->lines[w->row].len > 0) {
                apply_op_motion(w, E.op_char, sr, sc, false, true, true);
            } else {
                apply_op_motion(w, E.op_char, sr, sc, false, false, (w->row != sr || w->col != sc));
            }
            clear_pending();
            break;
        case '0':
        case KEY_TAB:
        case KEY_HOME:
            w->col = 0;
            w->pref_col = 0;
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->col != sc));
            clear_pending();
            break;
        case 'q':
        case '^': {
            Line *l = &b->lines[w->row];
            size_t c = 0;
            while (c < l->len && isspace((unsigned char)l->data[c])) c++;
            if (c >= l->len && l->len > 0) c = utf8_prev(l->data, l->len);
            w->col = c;
            w->pref_col = c;
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->col != sc));
            clear_pending();
            break;
        }
        case '$':
        case KEY_CTRL_A:
        case KEY_END:
            if (eff_count > 1) {
                for (int i = 1; i < eff_count; i++) move_down(w, E.mode);
            }
            w->col = max_col_for_mode(&b->lines[w->row], E.mode);
            w->pref_col = w->col;
            apply_op_motion(w, E.op_char, sr, sc, false, true, true);
            clear_pending();
            break;
        case 'G': {
            bool has_cnt = E.has_count1 || E.has_count2;
            int cnt = E.has_count2 ? E.count2 : (E.has_count1 ? E.count1 : 0);
            size_t target = (has_cnt && cnt >= 1) ? (size_t)(cnt - 1) : (b->num_lines - 1);
            if (target >= b->num_lines) target = b->num_lines - 1;
            w->row = target;
            w->col = 0;
            w->pref_col = 0;
            clamp_cursor(w, E.mode);
            apply_op_motion(w, E.op_char, sr, sc, true, true, true);
            clear_pending();
            break;
        }
        case 'g':
            E.motion_prefix = 'g';
            break;
        case 'H':
            w->row = w->row_off;
            clamp_cursor(w, E.mode);
            apply_op_motion(w, E.op_char, sr, sc, true, true, true);
            clear_pending();
            break;
        case 'M': {
            int text_rows = w->height - 1;
            size_t mid = w->row_off + (size_t)(text_rows / 2);
            if (mid >= b->num_lines) mid = b->num_lines - 1;
            w->row = mid;
            clamp_cursor(w, E.mode);
            apply_op_motion(w, E.op_char, sr, sc, true, true, true);
            clear_pending();
            break;
        }
        case 'L': {
            int text_rows = w->height - 1;
            size_t bot = w->row_off + (size_t)(text_rows > 0 ? text_rows - 1 : 0);
            if (bot >= b->num_lines) bot = b->num_lines - 1;
            w->row = bot;
            clamp_cursor(w, E.mode);
            apply_op_motion(w, E.op_char, sr, sc, true, true, true);
            clear_pending();
            break;
        }
        case KEY_PAGE_UP:
        case KEY_CTRL_B:
            for (int i = 0; i < (w->height - 2) * eff_count; i++) move_up(w, E.mode);
            clear_pending();
            break;
        case KEY_PAGE_DOWN:
        case KEY_CTRL_F:
            for (int i = 0; i < (w->height - 2) * eff_count; i++) move_down(w, E.mode);
            clear_pending();
            break;
        case KEY_CTRL_J: {
            int step = eff_count;
            while (step-- > 0 && w->row_off + 1 < b->num_lines) {
                w->row_off++;
                if (w->row < w->row_off) {
                    w->row = w->row_off;
                    clamp_cursor(w, E.mode);
                }
            }
            clear_pending();
            break;
        }
        case KEY_CTRL_K: {
            int step = eff_count;
            int text_rows = w->height - 1;
            if (text_rows < 1) text_rows = 1;
            while (step-- > 0 && w->row_off > 0) {
                w->row_off--;
                if (w->row >= w->row_off + (size_t)text_rows) {
                    w->row = w->row_off + (size_t)text_rows - 1;
                    clamp_cursor(w, E.mode);
                }
            }
            clear_pending();
            break;
        }

        case 'w':
            for (int i = 0; i < eff_count; i++) {
                bool op_last = (E.op_char != 0 && i == eff_count - 1);
                move_word_forward(w, false, op_last);
            }
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->row != sr || w->col != sc));
            clear_pending();
            break;
        case 'W':
            for (int i = 0; i < eff_count; i++) {
                bool op_last = (E.op_char != 0 && i == eff_count - 1);
                move_word_forward(w, true, op_last);
            }
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->row != sr || w->col != sc));
            clear_pending();
            break;
        case 'e':
            for (int i = 0; i < eff_count; i++) move_word_end(w, false);
            apply_op_motion(w, E.op_char, sr, sc, false, true, true);
            clear_pending();
            break;
        case 'E':
        case KEY_CTRL_L:
            for (int i = 0; i < eff_count; i++) move_word_end(w, true);
            apply_op_motion(w, E.op_char, sr, sc, false, true, true);
            clear_pending();
            break;
        case 'b':
            for (int i = 0; i < eff_count; i++) move_word_back(w, false);
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->row != sr || w->col != sc));
            clear_pending();
            break;
        case 'B':
        case KEY_CTRL_H:
            for (int i = 0; i < eff_count; i++) move_word_back(w, true);
            apply_op_motion(w, E.op_char, sr, sc, false, false, (w->row != sr || w->col != sc));
            clear_pending();
            break;

        case 'f':
        case 'F':
            E.motion_prefix = key;
            break;

        case 'v':
            clear_pending();
            if (E.mode == MODE_VISUAL) {
                E.mode = MODE_NORMAL;
            } else {
                if (E.mode == MODE_NORMAL) {
                    E.vis_row = w->row;
                    E.vis_col = w->col;
                }
                E.mode = MODE_VISUAL;
            }
            break;
        case 'V':
            clear_pending();
            if (E.mode == MODE_VISUAL_LINE) {
                E.mode = MODE_NORMAL;
            } else {
                if (E.mode == MODE_NORMAL) {
                    E.vis_row = w->row;
                    E.vis_col = w->col;
                }
                E.mode = MODE_VISUAL_LINE;
            }
            break;

        case 'i':
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            E.mode = MODE_INSERT;
            break;
        case 'I': {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            Line *l = &b->lines[w->row];
            size_t c = 0;
            while (c < l->len && isspace((unsigned char)l->data[c])) c++;
            w->col = c;
            w->pref_col = c;
            E.mode = MODE_INSERT;
            break;
        }
        case 'a': {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            Line *l = &b->lines[w->row];
            if (l->len > 0 && w->col < l->len) {
                w->col = utf8_next(l->data, l->len, w->col);
            }
            w->pref_col = w->col;
            E.mode = MODE_INSERT;
            break;
        }
        case 'A':
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            w->col = b->lines[w->row].len;
            w->pref_col = w->col;
            E.mode = MODE_INSERT;
            break;
        case 'o': {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            char ind[256];
            size_t ilen = compute_auto_indent(b, &b->lines[w->row], b->lines[w->row].len, ind, sizeof(ind));
            buffer_insert_line(b, w->row + 1, ind, ilen);
            w->row++;
            w->col = ilen;
            w->pref_col = ilen;
            b->dirty = true; b->edit_seq++;
            E.mode = MODE_INSERT;
            break;
        }
        case KEY_CTRL_O:
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            buffer_insert_line(b, w->row + 1, "", 0);
            w->row++;
            w->col = 0;
            w->pref_col = 0;
            b->dirty = true; b->edit_seq++;
            break;
        case KEY_ENTER:
        case KEY_CTRL_SHIFT_O:
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            buffer_insert_line(b, w->row, "", 0);
            w->col = 0;
            w->pref_col = 0;
            b->dirty = true; b->edit_seq++;
            break;
        case 'O': {
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            char ind[256];
            size_t ilen = compute_base_indent(&b->lines[w->row], b->lines[w->row].len, ind, sizeof(ind));
            buffer_insert_line(b, w->row, ind, ilen);
            w->col = ilen;
            w->pref_col = ilen;
            b->dirty = true; b->edit_seq++;
            E.mode = MODE_INSERT;
            break;
        }

        case 's': {
            buffer_push_undo(b, w->row, w->col);
            Line *l = &b->lines[w->row];
            if (l->len > 0 && w->col < l->len) {
                size_t end_c = w->col;
                for (int i = 0; i < eff_count && end_c < l->len; i++) {
                    end_c = utf8_next(l->data, l->len, end_c);
                }
                line_delete_range(l, w->col, end_c - w->col);
                b->dirty = true; b->edit_seq++;
            }
            E.mode = MODE_INSERT;
            clear_pending();
            break;
        }
        case 'S': {
            buffer_push_undo(b, w->row, w->col);
            size_t end_r = w->row + (size_t)eff_count - 1;
            if (end_r >= b->num_lines) end_r = b->num_lines - 1;
            for (size_t r = end_r; r > w->row; r--) {
                free(b->lines[r].data);
                memmove(&b->lines[r], &b->lines[r + 1], (b->num_lines - r - 1) * sizeof(Line));
                b->num_lines--;
            }
            b->lines[w->row].len = 0;
            b->lines[w->row].data[0] = '\0';
            w->col = 0;
            w->pref_col = 0;
            b->dirty = true; b->edit_seq++;
            E.mode = MODE_INSERT;
            clear_pending();
            break;
        }
        case 'z': {
            Line *l = &b->lines[w->row];
            if (l->len > 0 && w->col < l->len) {
                buffer_push_undo(b, w->row, w->col);
                size_t pos = w->col;
                bool any = false;
                for (int i = 0; i < eff_count && pos < l->len; i++) {
                    if (toggle_case_at(l, &pos)) any = true;
                }
                if (any) {
                    b->dirty = true;
                    b->edit_seq++;
                    lsp_did_change(b);
                }
                w->col = pos;
                w->pref_col = w->col;
                clamp_cursor(w, MODE_NORMAL);
            }
            clear_pending();
            break;
        }
        case 'x': {
            Line *l = &b->lines[w->row];
            if (l->len > 0 && w->col < l->len) {
                buffer_push_undo(b, w->row, w->col);
                size_t end_c = w->col;
                for (int i = 0; i < eff_count && end_c < l->len; i++) {
                    end_c = utf8_next(l->data, l->len, end_c);
                }
                line_delete_range(l, w->col, end_c - w->col);
                b->dirty = true; b->edit_seq++;
                lsp_did_change(b);
                clamp_cursor(w, MODE_NORMAL);
            } else if (l->len == 0 && b->num_lines > 1) {
                buffer_push_undo(b, w->row, w->col);
                for (int i = 0; i < eff_count && b->num_lines > 1 && w->row < b->num_lines && b->lines[w->row].len == 0; i++) {
                    buffer_delete_line(b, w->row);
                }
                if (w->row >= b->num_lines) w->row = b->num_lines - 1;
                w->col = 0;
                w->pref_col = 0;
                b->dirty = true; b->edit_seq++;
                lsp_did_change(b);
                clamp_cursor(w, MODE_NORMAL);
            }
            clear_pending();
            break;
        }
        case 'D': {
            Line *l = &b->lines[w->row];
            if (l->len > 0) {
                buffer_push_undo(b, w->row, w->col);
                l->len = 0;
                l->data[0] = '\0';
                w->col = 0;
                w->pref_col = 0;
                b->dirty = true; b->edit_seq++;
                lsp_did_change(b);
                clamp_cursor(w, MODE_NORMAL);
            }
            clear_pending();
            break;
        }
        case 'd':
        case 'y':
        case 'c':
            E.op_char = key;
            break;
        case 'Y': {
            size_t end_r = w->row + (size_t)eff_count - 1;
            if (end_r >= b->num_lines) end_r = b->num_lines - 1;
            yank_lines_range(b, w->row, end_r);
            set_status(false, "%zu line%s yanked", end_r - w->row + 1, (end_r == w->row) ? "" : "s");
            clear_pending();
            break;
        }
        case 'p':
            sync_yank_from_clipboard();
            if (E.yank_buf) buffer_push_undo(b, w->row, w->col);
            paste_yank(w, false, eff_count);
            clear_pending();
            break;
        case 'P':
            sync_yank_from_clipboard();
            if (E.yank_buf) buffer_push_undo(b, w->row, w->col);
            paste_yank(w, true, eff_count);
            clear_pending();
            break;

        case KEY_CTRL_W:
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            insert_delete_word_back();
            clamp_cursor(w, E.mode);
            break;
        case KEY_CTRL_E:
            clear_pending();
            buffer_push_undo(b, w->row, w->col);
            delete_word_forward();
            clamp_cursor(w, E.mode);
            break;

        case ':':
        case ';':
            clear_pending();
            enter_command_mode(MODE_COMMAND);
            break;
        case '/':
            clear_pending();
            enter_command_mode(MODE_SEARCH);
            break;
        case 'n':
            for (int i = 0; i < eff_count; i++) perform_search(E.search_query, true);
            clear_pending();
            break;
        case 'N':
            for (int i = 0; i < eff_count; i++) perform_search(E.search_query, false);
            clear_pending();
            break;

        case '}':
            for (int i = 0; i < eff_count; i++) move_paragraph(w, true);
            apply_op_motion(w, E.op_char, sr, sc, true, true, true);
            clear_pending();
            break;
        case '{':
            for (int i = 0; i < eff_count; i++) move_paragraph(w, false);
            apply_op_motion(w, E.op_char, sr, sc, true, true, true);
            clear_pending();
            break;
        case '[':
        case ']':
            E.motion_prefix = key;
            break;

        case '>':
        case '<': {
            bool is_indent = (key == '>');
            if (E.mode == MODE_VISUAL_LINE) {
                size_t sr, er;
                visual_line_bounds(&sr, &er);
                indent_lines_range(w, sr, er, is_indent, eff_count);
            } else if (E.mode == MODE_VISUAL) {
                size_t sr, sc, er, ec;
                visual_char_bounds(&sr, &sc, &er, &ec);
                indent_lines_range(w, sr, er, is_indent, eff_count);
            } else {
                size_t sr = w->row;
                size_t er = sr + (size_t)(eff_count > 0 ? eff_count - 1 : 0);
                if (er >= b->num_lines) er = b->num_lines - 1;
                indent_lines_range(w, sr, er, is_indent, 1);
            }
            clear_pending();
            break;
        }

        case 'u':
        case KEY_CTRL_Z:
            clear_pending();
            for (int i = 0; i < eff_count; i++) buffer_undo(w);
            clamp_cursor(w, MODE_NORMAL);
            break;
        case KEY_CTRL_R:
            clear_pending();
            for (int i = 0; i < eff_count; i++) buffer_redo(w);
            clamp_cursor(w, MODE_NORMAL);
            break;

        case KEY_CTRL_D:
            clear_pending();
            if (E.mode == MODE_NORMAL) term_toggle_right();
            break;
        case KEY_CTRL_N:
            clear_pending();
            if (E.mode == MODE_NORMAL) tree_toggle();
            break;
        case KEY_ALT_H:
            clear_pending();
            resize_side_panel(-4);
            break;
        case KEY_ALT_L:
            clear_pending();
            resize_side_panel(4);
            break;
        case KEY_CTRL_Q:
            clear_pending();
            win_close_current(true);
            break;

        case '.':
            clear_pending();
            buffer_add_mark(b, w->row, w->col);
            break;

        case KEY_CTRL_T:
            clear_pending();
            E.marks_open = true;
            E.marks_sel = 0;
            E.marks_off = 0;
            break;

        case 'K':
            clear_pending();
            open_man_in_term();
            break;

        case 'm':
            if (E.mode == MODE_NORMAL) {
                clear_pending();
                fm_open_panel();
            }
            break;

        case KEY_MOUSE:
            handle_mouse_event();
            break;

        default:
            clear_pending();
            break;
    }
}

static void term_send_key(int key) {
    if (key == KEY_CTRL_D) {
        term_close();
        return;
    }
    if (key == KEY_CTRL_N) {
        term_close();
        tree_toggle();
        return;
    }
    if (key == KEY_ALT_H) {
        resize_side_panel(-4);
        return;
    }
    if (key == KEY_ALT_L) {
        resize_side_panel(4);
        return;
    }
    if (key == KEY_MOUSE) {
        handle_mouse_event();
        return;
    }
    if (E.term_fd < 0) return;
    char seq[8];
    size_t slen = 0;
    if (key == KEY_ARROW_UP) { memcpy(seq, "\x1b[A", 3); slen = 3; }
    else if (key == KEY_ARROW_DOWN) { memcpy(seq, "\x1b[B", 3); slen = 3; }
    else if (key == KEY_ARROW_RIGHT) { memcpy(seq, "\x1b[C", 3); slen = 3; }
    else if (key == KEY_ARROW_LEFT) { memcpy(seq, "\x1b[D", 3); slen = 3; }
    else if (key == KEY_CTRL_ARROW_LEFT) { memcpy(seq, "\x1b[1;5D", 6); slen = 6; }
    else if (key == KEY_CTRL_ARROW_RIGHT) { memcpy(seq, "\x1b[1;5C", 6); slen = 6; }
    else if (key >= KEY_UNICODE_BASE && key <= KEY_UNICODE_BASE + 0x10FFFF) {
        char u8[5];
        size_t ulen = encode_utf8_cp((uint32_t)(key - KEY_UNICODE_BASE), u8);
        if (ulen > 0 && ulen <= sizeof(seq)) { memcpy(seq, u8, ulen); slen = ulen; }
    }
    else if (key >= 0 && key < 256) { seq[0] = (char)key; slen = 1; }
    if (slen > 0) {
        ssize_t r = write(E.term_fd, seq, slen);
        (void)r;
    }
}

static void editor_process_keypress(void) {
    int key = read_key();
    if (key == KEY_NULL) return;

    if (E.cmd_out_open) {
        if (key == KEY_ENTER || key == KEY_ESC || key == 'q') {
            cmd_out_close();
        } else if (key == 'j' || key == KEY_ARROW_DOWN) {
            if (E.cmd_out_off + 1 < E.cmd_out_count) E.cmd_out_off++;
        } else if (key == 'k' || key == KEY_ARROW_UP) {
            if (E.cmd_out_off > 0) E.cmd_out_off--;
        }
        return;
    }

    if (E.fm_open) {
        fm_process_key(key);
        return;
    }

    if (E.help_open) {
        size_t total = help_line_count();
        int box_h = (E.screen_rows * 4) / 5;
        if (box_h < 12) box_h = 12;
        if (box_h > E.screen_rows - 2) box_h = E.screen_rows - 2;
        int inner_h = box_h - 2;
        if (inner_h < 1) inner_h = 1;
        size_t max_off = (total > (size_t)inner_h) ? (total - (size_t)inner_h) : 0;
        if (E.help_search_active) {
            if (key == KEY_ESC) {
                E.help_search_active = false;
            } else if (key == KEY_ENTER) {
                E.help_search_active = false;
                help_find_match(0, 1);
            } else if (key == KEY_BACKSPACE || key == KEY_CTRL_H) {
                if (E.help_qlen > 0) {
                    E.help_qlen = utf8_prev(E.help_query, E.help_qlen);
                    E.help_query[E.help_qlen] = '\0';
                    help_find_match(0, 1);
                } else {
                    E.help_search_active = false;
                }
            } else if (key >= KEY_UNICODE_BASE && key <= KEY_UNICODE_BASE + 0x10FFFF) {
                char u8[5];
                size_t ulen = encode_utf8_cp((uint32_t)(key - KEY_UNICODE_BASE), u8);
                if (ulen > 0 && E.help_qlen + ulen < sizeof(E.help_query)) {
                    memcpy(E.help_query + E.help_qlen, u8, ulen);
                    E.help_qlen += ulen;
                    E.help_query[E.help_qlen] = '\0';
                    help_find_match(0, 1);
                }
            } else if (key >= 32 && key < 256 && key != 127) {
                if (E.help_qlen + 1 < sizeof(E.help_query)) {
                    E.help_query[E.help_qlen++] = (char)key;
                    E.help_query[E.help_qlen] = '\0';
                    help_find_match(0, 1);
                }
            }
            return;
        }
        if (key == KEY_ESC || key == 'q' || key == KEY_CTRL_C) {
            E.help_open = false;
        } else if (key == '/') {
            E.help_search_active = true;
            E.help_query[0] = '\0';
            E.help_qlen = 0;
            E.help_has_match = false;
        } else if (key == 'n') {
            if (E.help_query[0] && total > 0) help_find_match((E.help_match_line + 1) % total, 1);
        } else if (key == 'N') {
            if (E.help_query[0] && total > 0) help_find_match((E.help_match_line + total - 1) % total, -1);
        } else if (key == 'j' || key == KEY_ARROW_DOWN) {
            if (E.help_off < max_off) E.help_off++;
        } else if (key == 'k' || key == KEY_ARROW_UP) {
            if (E.help_off > 0) E.help_off--;
        } else if (key == KEY_CTRL_D || key == KEY_PAGE_DOWN) {
            E.help_off += (size_t)(inner_h / 2 + 1);
            if (E.help_off > max_off) E.help_off = max_off;
        } else if (key == CTRL_KEY('u') || key == KEY_PAGE_UP) {
            size_t step = (size_t)(inner_h / 2 + 1);
            E.help_off = (E.help_off > step) ? (E.help_off - step) : 0;
        } else if (key == 'g') {
            E.help_off = 0;
        } else if (key == 'G') {
            E.help_off = max_off;
        }
        return;
    }

        if (E.marks_open) {
        WinNode *w = E.cur_win;
        Buffer *b = w->buf;
        if (key == KEY_ESC || key == 'q' || key == KEY_CTRL_T || key == KEY_CTRL_C) {
            E.marks_open = false;
        } else if (key == KEY_CTRL_X) {
            buffer_clear_marks(b);
            E.marks_sel = 0;
            E.marks_off = 0;
            set_status(false, "Cleared all marks");
        } else if (b->num_marks > 0) {
            if (key == 'j' || key == KEY_ARROW_DOWN) {
                if (E.marks_sel + 1 < b->num_marks) E.marks_sel++;
            } else if (key == 'k' || key == KEY_ARROW_UP) {
                if (E.marks_sel > 0) E.marks_sel--;
            } else if (key == 'g') {
                E.marks_sel = 0;
            } else if (key == 'G') {
                E.marks_sel = b->num_marks - 1;
            } else if (key == 'l' || key == KEY_ARROW_RIGHT || key == KEY_ENTER) {
                Mark m = b->marks[E.marks_sel];
                w->row = (m.row < b->num_lines) ? m.row : (b->num_lines - 1);
                w->col = m.col;
                w->pref_col = m.col;
                E.mode = MODE_NORMAL;
                clamp_cursor(w, MODE_NORMAL);
                E.marks_open = false;
            } else if (key == 'h' || key == KEY_ARROW_LEFT) {
                buffer_delete_mark(b, E.marks_sel);
                if (E.marks_sel >= b->num_marks && b->num_marks > 0) {
                    E.marks_sel = b->num_marks - 1;
                }
            }
        }
        return;
    }

    if (E.term_open && E.term_focused) {
        term_send_key(key);
        return;
    }

    if (key == KEY_CTRL_X) {
        paste_clipboard_any_mode();
        return;
    }

    if (E.mode == MODE_COMMAND || E.mode == MODE_SEARCH) {
        process_command_or_search_key(key);
        return;
    }

    if (E.tree_open && E.tree_focused) {
        tree_process_key(key);
    } else if (E.mode == MODE_INSERT) {
        process_insert_key(key);
    } else {
        process_normal_or_visual_key(key);
    }
}

static void decode_file_arg(const char *arg, char *out, size_t cap) {
    if (!arg || !arg[0]) {
        out[0] = '\0';
        return;
    }
    const char *p = arg;
    if (strncmp(p, "file://", 7) == 0) {
        p += 7;
        if (strncmp(p, "localhost/", 10) == 0) p += 9;
    }
    size_t j = 0;
    while (*p && j + 1 < cap) {
        if (strncmp(arg, "file://", 7) == 0 && p[0] == '%' &&
            isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) {
            char hx[3] = {p[1], p[2], '\0'};
            out[j++] = (char)strtol(hx, NULL, 16);
            p += 3;
        } else {
            out[j++] = *p++;
        }
    }
    out[j] = '\0';
}

int main(int argc, char **argv) {
    memset(&E, 0, sizeof(E));
    E.mode = MODE_NORMAL;
    E.fm_show_hidden = true;
    layout_load_cache();

    Buffer *b = buffer_create();
    if (argc >= 2 && argv[1][0]) {
        char fpath[PATH_MAX];
        decode_file_arg(argv[1], fpath, sizeof(fpath));
        if (fpath[0]) buffer_load_file(b, fpath);
    }
    E.root = win_create_leaf(b);
    E.cur_win = E.root;
    E.tabs[0].root = E.root;
    E.tabs[0].cur_win = E.cur_win;
    E.num_tabs = 1;
    E.cur_tab = 0;
    E.lsp_to_fd = -1;
    E.lsp_from_fd = -1;
    E.lsp_pid = -1;
    E.term_fd = -1;
    E.term_pid = -1;
    lsp_ensure_for_buffer(b);

    signal(SIGPIPE, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);
    update_window_size();
    enable_raw_mode();

    while (!E.should_quit) {
        lsp_poll();
        term_poll();
        editor_refresh_screen();
        editor_process_keypress();
    }
    for (size_t i = 0; i < E.num_buffers; i++) {
        buffer_save_undo(E.buffers[i]);
    }
    lsp_stop();
    term_close();
    tree_close_reset();
    free(E.fm_items);
    E.fm_items = NULL;
    for (size_t i = 0; i < E.cmd_out_count; i++) free(E.cmd_out_lines[i]);
    free(E.cmd_out_lines);
    E.cmd_out_lines = NULL;
    free(E.yank_buf);
    free(E.lsp_rx);
    free(E_render_ab.buf);
    E_render_ab.buf = NULL;
    E_render_ab.cap = 0;
    for (int t = 0; t < E.num_tabs; t++) {
        WinNode *r = (t == E.cur_tab) ? E.root : E.tabs[t].root;
        win_tree_free(r);
        E.tabs[t].root = NULL;
        E.tabs[t].cur_win = NULL;
    }
    E.root = NULL;
    E.cur_win = NULL;
    for (size_t i = 0; i < E.num_buffers; i++) buffer_free(E.buffers[i]);
    free(E.buffers);
    E.buffers = NULL;
    E.num_buffers = 0;

    disable_raw_mode();
    return 0;
}