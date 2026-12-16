#include "ramfs.h"
#include "shell.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

static void dt_put_int(int v) {
    char b[16]; int p = 0;
    if (v == 0) { kputc('0'); return; }
    if (v < 0) { kputc('-'); v = -v; }
    while (v > 0) { b[p++] = '0' + (v % 10); v /= 10; }
    while (p > 0) kputc(b[--p]);
}

static void dt_put_hex32(uint32_t v) {
    const char *h = "0123456789ABCDEF";
    for (int i = 28; i >= 0; i -= 4) kputc(h[(v >> i) & 0xF]);
}

void dev_cmd_asm(const char *in_file, const char *out_file) {
    char src[1024];
    int n = ramfs_read(in_file, src, sizeof(src) - 1);
    if (n <= 0) { kputs("[ASM] Source file not found.\n"); return; }
    src[n] = 0;

    uint8_t code[256];
    int cp = 0, lines = 0;
    char *p = src;
    while (*p && cp < 248) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        char line[64]; int lp = 0;
        while (*p && *p != '\n' && *p != '\r' && lp < 63) line[lp++] = *p++;
        line[lp] = 0;
        if (line[0] == ';' || line[0] == '#' || !line[0]) continue;
        lines++;
#if defined(__aarch64__)
        if (strncmp(line, "nop", 3) == 0) { uint32_t i = 0xD503201F; memcpy(code + cp, &i, 4); cp += 4; }
        else if (strncmp(line, "ret", 3) == 0) { uint32_t i = 0xD65F03C0; memcpy(code + cp, &i, 4); cp += 4; }
        else if (strncmp(line, "mov ", 4) == 0) {
            int v = 0; char *c = strchr(line, ',');
            if (c) { c++; while (*c == ' ' || *c == '#') c++; while (*c >= '0' && *c <= '9') v = v * 10 + (*c++ - '0'); }
            uint32_t i = 0xD2800000u | (((uint32_t)v & 0xFFFFu) << 5);
            memcpy(code + cp, &i, 4); cp += 4;
        } else if (strncmp(line, "add ", 4) == 0) {
            int v = 1; char *c = strchr(line, ',');
            if (c) { c++; while (*c == ' ' || *c == '#') c++; v = 0; while (*c >= '0' && *c <= '9') v = v * 10 + (*c++ - '0'); }
            uint32_t i = 0x91000000u | (((uint32_t)v & 0xFFFu) << 10);
            memcpy(code + cp, &i, 4); cp += 4;
        }
#else
        if (strncmp(line, "nop", 3) == 0) code[cp++] = 0x90;
        else if (strncmp(line, "ret", 3) == 0) code[cp++] = 0xC3;
        else if (strncmp(line, "mov ", 4) == 0) {
            int v = 0; char *c = strchr(line, ',');
            if (c) { c++; while (*c == ' ') c++; while (*c >= '0' && *c <= '9') v = v * 10 + (*c++ - '0'); }
            code[cp++] = 0xB8; memcpy(code + cp, &v, 4); cp += 4;
        } else if (strncmp(line, "add ", 4) == 0) {
            int v = 1; char *c = strchr(line, ',');
            if (c) { c++; while (*c == ' ') c++; v = 0; while (*c >= '0' && *c <= '9') v = v * 10 + (*c++ - '0'); }
            code[cp++] = 0x05; memcpy(code + cp, &v, 4); cp += 4;
        }
#endif
    }
    ramfs_write(out_file, code, (size_t)cp);
    kputs("[ASM] Assembled "); dt_put_int(lines); kputs(" ops -> "); dt_put_int(cp); kputs(" bytes in "); kputs(out_file); kputs("\n");
}

void dev_cmd_exec_bin(const char *bin_file) {
    static uint8_t exec_buf[256] __attribute__((aligned(16)));
    int n = ramfs_read(bin_file, exec_buf, sizeof(exec_buf));
    if (n <= 0) { kputs("[EXEC] Binary not found.\n"); return; }
#if defined(__aarch64__)
    __asm__ volatile("ic ivau, %0\n\tdsb ish\n\tisb" :: "r"(exec_buf) : "memory");
#endif
    typedef uint64_t (*fn_t)(void);
    uint64_t res = ((fn_t)(void *)exec_buf)();
    kputs("[EXEC] Return value = "); dt_put_int((int)res); kputs("\n");
}

static int eval_expr(const char *s, int vars[26]) {
    while (*s == ' ') s++;
    int val = 0;
    if (*s >= 'a' && *s <= 'z') { val = vars[*s - 'a']; s++; }
    else { while (*s >= '0' && *s <= '9') val = val * 10 + (*s++ - '0'); }
    while (*s == ' ') s++;
    if (*s == '+' || *s == '-' || *s == '*' || *s == '/') {
        char op = *s++;
        int rhs = eval_expr(s, vars);
        if (op == '+') val += rhs;
        if (op == '-') val -= rhs;
        if (op == '*') val *= rhs;
        if (op == '/' && rhs != 0) val /= rhs;
    }
    return val;
}

void dev_cmd_crun(const char *c_file) {
    char src[1024];
    int n = ramfs_read(c_file, src, sizeof(src) - 1);
    if (n <= 0) { kputs("[CRUN] C file not found.\n"); return; }
    src[n] = 0;
    int vars[26] = {0};
    char *p = src;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ';') p++;
        if (!*p) break;
        char st[96]; int sp = 0;
        while (*p && *p != ';' && *p != '\n' && sp < 95) st[sp++] = *p++;
        st[sp] = 0;
        char *s = st; while (*s == ' ') s++;
        if (strncmp(s, "int ", 4) == 0) s += 4;
        while (*s == ' ') s++;
        if (strncmp(s, "print(", 6) == 0) {
            char *a = s + 6, *e = strchr(a, ')'); if (e) *e = 0;
            if (*a == '"') { a++; char *q = strchr(a, '"'); if (q) *q = 0; kputs(a); kputs("\n"); }
            else { dt_put_int(eval_expr(a, vars)); kputs("\n"); }
        } else if (*s >= 'a' && *s <= 'z') {
            char *eq = strchr(s, '=');
            if (eq) vars[*s - 'a'] = eval_expr(eq + 1, vars);
        }
    }
}

void dev_cmd_crypt(const char *filename, const char *key, bool encrypt_mode) {
    static uint8_t buf[2048];
    int n = ramfs_read(filename, buf, sizeof(buf));
    if (n <= 0) { kputs("[CRYPT] File not found.\n"); return; }
    uint32_t st = 2166136261u;
    for (int i = 0; key[i]; i++) { st ^= (uint8_t)key[i]; st *= 16777619u; }
    for (int i = 0; i < n; i++) {
        st ^= st << 13; st ^= st >> 17; st ^= st << 5;
        buf[i] ^= (uint8_t)((st ^ (st >> 16) ^ (uint32_t)(i * 31)) & 0xFF);
    }
    ramfs_write(filename, buf, (size_t)n);
    kputs(encrypt_mode ? "[ENCRYPT] Locked '" : "[DECRYPT] Unlocked '");
    kputs(filename); kputs("' ("); dt_put_int(n); kputs(" bytes).\n");
}

void dev_cmd_hash(const char *filename) {
    static uint8_t buf[2048];
    int n = ramfs_read(filename, buf, sizeof(buf));
    if (n <= 0) { kputs("[HASH] File not found.\n"); return; }
    uint32_t h1 = 0x811C9DC5u, h2 = 0x1B873593u;
    for (int i = 0; i < n; i++) {
        h1 = (h1 ^ buf[i]) * 0x01000193u;
        h2 = ((h2 << 5) | (h2 >> 27)) ^ (uint32_t)(buf[i] * 73 + i);
    }
    kputs("[HASH] "); dt_put_hex32(h1); dt_put_hex32(h2); kputs("  "); kputs(filename); kputs("\n");
}
