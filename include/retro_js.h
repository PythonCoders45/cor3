#ifndef RETRO_JS_H
#define RETRO_JS_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern uint64_t rtc_get_unix_epoch(void);
extern void os_js_alert_popup(const char *msg);
extern void os_js_prompt_popup(const char *question, char *out_text, int max_out);

typedef struct { char name[20]; int val; char str[48]; bool is_str; } rjs_var_t;

static void rjs_format_rtc(char *out) {
    int64_t sec = (int64_t)rtc_get_unix_epoch() - 5 * 3600;
    if (sec < 0) sec = 0;
    int s = (int)(sec % 60), m = (int)((sec / 60) % 60), h = (int)((sec / 3600) % 24);
    out[0] = '0'+(h/10); out[1] = '0'+(h%10); out[2] = ':';
    out[3] = '0'+(m/10); out[4] = '0'+(m%10); out[5] = ':';
    out[6] = '0'+(s/10); out[7] = '0'+(s%10); out[8] = 0;
}

static int rjs_eval_expr(const char *s, rjs_var_t *vars, int vcnt) {
    while (*s == ' ') s++;
    int res = 0, op = '+';
    while (*s && *s != ';' && *s != ')') {
        while (*s == ' ') s++;
        int term = 0;
        if (strncmp(s, "Date.now()", 10) == 0) { term = (int)rtc_get_unix_epoch(); s += 10; }
        else if (*s >= '0' && *s <= '9') { while (*s >= '0' && *s <= '9') { term = term * 10 + (*s - '0'); s++; } }
        else if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')) {
            char vn[20]; int vp = 0;
            while (((*s>='a'&&*s<='z')||(*s>='A'&&*s<='Z')||(*s>='0'&&*s<='9')||*s=='_') && vp<19) vn[vp++] = *s++;
            vn[vp] = 0;
            for (int i = 0; i < vcnt; i++) if (strcmp(vars[i].name, vn) == 0) term = vars[i].val;
        }
        if (op == '+') res += term; else if (op == '-') res -= term; else if (op == '*') res *= term;
        while (*s == ' ') s++;
        if (*s == '+' || *s == '-' || *s == '*') op = *s++; else break;
    }
    return res;
}

static void rjs_int_str(int v, char *out) {
    if (v == 0) { out[0] = '0'; out[1] = 0; return; }
    int p = 0; if (v < 0) { out[p++] = '-'; v = -v; }
    char t[12]; int tp = 0;
    while (v > 0) { t[tp++] = '0' + (v % 10); v /= 10; }
    while (tp > 0) out[p++] = t[--tp];
    out[p] = 0;
}

static void retro_js_run_scripts(const char *html, char *out_html, int max_out, char *out_alert, int max_alert) {
    strncpy(out_html, html, (size_t)max_out - 1); out_html[max_out - 1] = 0;
    if (out_alert && max_alert > 0) out_alert[0] = 0;
    rjs_var_t vars[12]; int vcnt = 0;
    const char *p = html;
    while ((p = strstr(p, "<script")) != 0) {
        const char *gt = strchr(p, '>'); if (!gt) break;
        const char *end = strstr(gt + 1, "</script>"); if (!end) break;
        const char *s = gt + 1;
        while (s < end) {
            while (s < end && (*s == ' ' || *s == '\n' || *s == '\r' || *s == ';')) s++;
            if (s >= end) break;
            if (strncmp(s, "var ", 4) == 0 || strncmp(s, "let ", 4) == 0 || strncmp(s, "const ", 6) == 0) {
                s += (*s == 'c') ? 6 : 4;
                while (s < end && *s == ' ') s++;
                if (vcnt < 12) {
                    int np = 0;
                    while (s < end && *s != '=' && *s != ' ' && np < 19) vars[vcnt].name[np++] = *s++;
                    vars[vcnt].name[np] = 0;
                    while (s < end && *s != '=') s++;
                    if (*s == '=') s++;
                    while (s < end && *s == ' ') s++;
                    if (strncmp(s, "prompt(", 7) == 0) {
                        s += 7; while (s < end && (*s == ' ' || *s == '"' || *s == '\'')) s++;
                        char q[48]; int qp = 0;
                        while (s < end && *s != '"' && *s != '\'' && *s != ')' && qp < 47) q[qp++] = *s++;
                        q[qp] = 0;
                        vars[vcnt].is_str = true;
                        os_js_prompt_popup(q, vars[vcnt].str, sizeof(vars[vcnt].str));
                    } else {
                        vars[vcnt].is_str = false;
                        vars[vcnt].val = rjs_eval_expr(s, vars, vcnt);
                    }
                    vcnt++;
                }
            } else if (strncmp(s, "document.write(", 15) == 0) {
                s += 15; while (s < end && *s == ' ') s++;
                if (*s == '"' || *s == '\'') {
                    char q = *s++; char lit[160]; int lp = 0;
                    while (s < end && *s != q && lp < 159) lit[lp++] = *s++;
                    lit[lp] = 0;
                    strncat(out_html, lit, (size_t)max_out - strlen(out_html) - 1);
                } else if (strncmp(s, "new Date()", 10) == 0) {
                    char tb[20]; rjs_format_rtc(tb);
                    strncat(out_html, tb, (size_t)max_out - strlen(out_html) - 1);
                } else {
                    char vn[20]; int vp = 0;
                    const char *vs = s;
                    while (((*vs>='a'&&*vs<='z')||(*vs>='A'&&*vs<='Z')||*vs=='_') && vp<19) vn[vp++] = *vs++;
                    vn[vp] = 0;
                    bool found_str = false;
                    for (int i = 0; i < vcnt; i++) {
                        if (strcmp(vars[i].name, vn) == 0 && vars[i].is_str) {
                            strncat(out_html, vars[i].str, (size_t)max_out - strlen(out_html) - 1);
                            found_str = true; break;
                        }
                    }
                    if (!found_str) {
                        char nb[16]; rjs_int_str(rjs_eval_expr(s, vars, vcnt), nb);
                        strncat(out_html, nb, (size_t)max_out - strlen(out_html) - 1);
                    }
                }
            } else if (strncmp(s, "alert(", 6) == 0) {
                s += 6; while (s < end && (*s == ' ' || *s == '"' || *s == '\'')) s++;
                char am[64]; int ap = 0;
                while (s < end && *s != '"' && *s != '\'' && *s != ')' && ap < 63) am[ap++] = *s++;
                am[ap] = 0;
                os_js_alert_popup(am);
            }
            while (s < end && *s != ';' && *s != '\n') s++;
        }
        p = end + 9;
    }
}
#endif

// Global active script key-listener buffer for WebViewer
static char g_rjs_key_handler[256] = "";
static char g_rjs_last_key[16] = "None";
static int  g_rjs_last_keycode = 0;

static void retro_js_register_key_listener(const char *html) {
    g_rjs_key_handler[0] = 0;
    const char *p = strstr(html, "onkeydown");
    if (!p) return;
    const char *brace = strchr(p, '{');
    if (!brace) return;
    const char *end = strchr(brace + 1, '}');
    if (!end) return;
    int len = (int)(end - (brace + 1));
    if (len > 255) len = 255;
    memcpy(g_rjs_key_handler, brace + 1, (size_t)len);
    g_rjs_key_handler[len] = 0;
}

static bool retro_js_dispatch_key(char ch, char *page_html, int max_html) {
    if (!g_rjs_key_handler[0]) return false;
    g_rjs_last_keycode = (int)(unsigned char)ch;
    if (ch == 13 || ch == 10) strcpy(g_rjs_last_key, "Enter");
    else if (ch == 27) strcpy(g_rjs_last_key, "Escape");
    else if (ch == ' ') strcpy(g_rjs_last_key, "Space");
    else { g_rjs_last_key[0] = ch; g_rjs_last_key[1] = 0; }

    if (strstr(g_rjs_key_handler, "alert(")) {
        char msg[48] = "Key Pressed: ";
        strcat(msg, g_rjs_last_key);
        os_js_alert_popup(msg);
    }
    if (strstr(g_rjs_key_handler, "document.write(")) {
        char line[64] = "<p style=\"color:navy\"><b>Key Detected:</b> ";
        strcat(line, g_rjs_last_key);
        strcat(line, "</p>");
        if ((int)strlen(page_html) + (int)strlen(line) < max_html - 1)
            strcat(page_html, line);
    }
    if (strstr(g_rjs_key_handler, "backgroundColor")) {
        const char *bg = (ch == 'r' || ch == 'R') ? "background-color:#FFE0E0;" :
                         (ch == 'g' || ch == 'G') ? "background-color:#E0FFE0;" :
                         (ch == 'b' || ch == 'B') ? "background-color:#E0E8FF;" : "background-color:#FFFFD8;";
        if ((int)strlen(page_html) + 32 < max_html - 1) strcat(page_html, bg);
    }
    return true;
}
