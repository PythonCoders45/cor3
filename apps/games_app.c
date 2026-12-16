#include "gfx.h"
#include "game_icons.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_play_sfx(int id);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);

#define FONT_NORMAL 0
#define FONT_BOLD   1

static int g_game_mode = -1; // -1 = Main Menu, 0 = Snake, 1 = Mines, 2 = Solitaire
static uint32_t g_rng = 0x13579BDFu;
static uint32_t g_rand(void) { g_rng = g_rng * 1664525u + 1013904223u; return g_rng >> 16; }
static bool g_in(int px, int py, int x, int y, int w, int h) { return (px>=x && px<x+w && py>=y && py<y+h); }

// --- 1. SNAKE ---
static int sn_x[64], sn_y[64], sn_len = 4, sn_dx = 1, sn_dy = 0, sn_fx = 12, sn_fy = 7, sn_tick = 0, sn_score = 0;
static bool sn_init = false, sn_over = false;
static void sn_reset(void) {
    sn_len = 4; sn_dx = 1; sn_dy = 0; sn_score = 0; sn_over = false; sn_init = true;
    for (int i = 0; i < 4; i++) { sn_x[i] = 8 - i; sn_y[i] = 7; }
    sn_fx = (int)(g_rand() % 22) + 1; sn_fy = (int)(g_rand() % 11) + 1;
}

// --- 2. MINESWEEPER ---
static uint8_t ms_mine[10][16], ms_rev[10][16], ms_flg[10][16];
static bool ms_init = false, ms_over = false;

static int ms_count_neighbors(int r, int c) {
    int cnt = 0;
    for (int dr = -1; dr <= 1; dr++) {
        for (int dc = -1; dc <= 1; dc++) {
            int nr = r + dr, nc = c + dc;
            if (nr >= 0 && nr < 10 && nc >= 0 && nc < 16 && ms_mine[nr][nc]) cnt++;
        }
    }
    return cnt;
}

static void ms_reveal_cell(int r, int c) {
    if (r < 0 || r >= 10 || c < 0 || c >= 16 || ms_rev[r][c] || ms_flg[r][c]) return;
    ms_rev[r][c] = 1;
    if (ms_mine[r][c]) {
        ms_over = true;
        os_play_sfx(2);
        return;
    }
    if (ms_count_neighbors(r, c) == 0) {
        for (int dr = -1; dr <= 1; dr++) {
            for (int dc = -1; dc <= 1; dc++) {
                if (dr != 0 || dc != 0) ms_reveal_cell(r + dr, c + dc);
            }
        }
    }
}

static void ms_reset(void) {
    ms_init = true; ms_over = false;
    memset(ms_mine, 0, sizeof(ms_mine)); memset(ms_rev, 0, sizeof(ms_rev)); memset(ms_flg, 0, sizeof(ms_flg));
    for (int m = 0; m < 22; ) {
        int r = (int)(g_rand() % 10), c = (int)(g_rand() % 16);
        if (!ms_mine[r][c]) { ms_mine[r][c] = 1; m++; }
    }
}

// --- 3. KLONDIKE SOLITAIRE (52 CARDS) ---
typedef struct { uint8_t suit; uint8_t rank; bool face_up; } card_t; // suit: 0=S,1=H,2=D,3=C; rank: 1..13
static card_t sol_stock[24]; static int sol_stock_n = 0;
static card_t sol_waste[24]; static int sol_waste_n = 0;
static card_t sol_found[4][13]; static int sol_found_n[4];
static card_t sol_tab[7][52]; static int sol_tab_n[7];
static int sol_sel_src = -1, sol_sel_idx = -1; // src: 0..6=tableau, 7=waste
static bool sol_init = false;

static void sol_reset(void) {
    sol_init = true; sol_sel_src = -1; sol_sel_idx = -1;
    card_t deck[52];
    for (int i = 0; i < 52; i++) { deck[i].suit = (uint8_t)(i / 13); deck[i].rank = (uint8_t)((i % 13) + 1); deck[i].face_up = false; }
    for (int i = 51; i > 0; i--) { int j = (int)(g_rand() % (uint32_t)(i + 1)); card_t t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
    int dp = 0;
    for (int f = 0; f < 4; f++) sol_found_n[f] = 0;
    for (int c = 0; c < 7; c++) {
        sol_tab_n[c] = c + 1;
        for (int r = 0; r <= c; r++) {
            sol_tab[c][r] = deck[dp++];
            sol_tab[c][r].face_up = (r == c);
        }
    }
    sol_stock_n = 0; sol_waste_n = 0;
    while (dp < 52) sol_stock[sol_stock_n++] = deck[dp++];
}

static bool sol_is_red(uint8_t suit) { return (suit == 1 || suit == 2); }

static void sol_draw_card(int x, int y, card_t c, bool sel) {
    gfx_fill_rect(x, y, 36, 46, sel ? 0xFFFFD700u : 0xFF000000u);
    if (!c.face_up) {
        gfx_fill_rect(x + 1, y + 1, 34, 44, 0xFF000080u);
        gfx_fill_rect(x + 4, y + 4, 28, 38, 0xFF2050B0u);
        return;
    }
    gfx_fill_rect(x + 1, y + 1, 34, 44, 0xFFFFFFFFu);
    const char *rnk[14] = { "","A","2","3","4","5","6","7","8","9","10","J","Q","K" };
    const char *sut[4]  = { "S","H","D","C" };
    uint32_t col = sol_is_red(c.suit) ? 0xFFCC0000u : 0xFF000000u;
    os_draw_string_styled(x + 3, y + 3, rnk[c.rank], col, 1, FONT_BOLD);
    os_draw_string_styled(x + 24, y + 3, sut[c.suit], col, 1, FONT_BOLD);
    for (int sr = 0; sr < 9; sr++)
        for (int sc = 0; sc < 9; sc++)
            if (card_suit_9x9[c.suit][sr * 9 + sc])
                gfx_put_pixel(x + 13 + sc, y + 20 + sr, col);
}

static void sol_try_move_to_found(int src, int idx) {
    card_t c = (src == 7) ? sol_waste[sol_waste_n - 1] : sol_tab[src][idx];
    if (src < 7 && idx != sol_tab_n[src] - 1) return;
    int f = c.suit;
    if (sol_found_n[f] + 1 == c.rank) {
        sol_found[f][sol_found_n[f]++] = c;
        if (src == 7) sol_waste_n--;
        else {
            sol_tab_n[src]--;
            if (sol_tab_n[src] > 0) sol_tab[src][sol_tab_n[src] - 1].face_up = true;
        }
        sol_sel_src = -1; os_play_sfx(4);
    }
}

void app_games_key(char ch) {
    if (g_game_mode == 0) {
        if ((ch=='w'||ch=='W') && sn_dy!=1) { sn_dx=0; sn_dy=-1; }
        else if ((ch=='s'||ch=='S') && sn_dy!=-1) { sn_dx=0; sn_dy=1; }
        else if ((ch=='a'||ch=='A') && sn_dx!=1) { sn_dx=-1; sn_dy=0; }
        else if ((ch=='d'||ch=='D') && sn_dx!=-1) { sn_dx=1; sn_dy=0; }
        else if (ch=='r'||ch=='R') sn_reset();
    } else if (g_game_mode == 2 && (ch=='n'||ch=='N')) sol_reset();
}

void app_games_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked) {
    if (!sn_init) sn_reset();
    if (!ms_init) ms_reset();
    if (!sol_init) sol_reset();

    int vx = cx + 6, vy = cy + 28, vw = cw - 12, vh = ch - 34;
    if (vh < 80) vh = 80;

    if (g_game_mode == -1) {
        // ARCADE GAMES MAIN MENU
        auth_bevel_sunken(cx + 6, cy + 6, cw - 12, ch - 12, 0xFF102840u);
        os_draw_string_styled(cx + (cw - 168) / 2, cy + 18, "RETRO ARCADE COLLECTION", 0xFFFFD700u, 1, FONT_BOLD);
        os_draw_string_styled(cx + (cw - 176) / 2, cy + 34, "Select a game below to play:", 0xFFE0E0E0u, 1, FONT_NORMAL);

        const char *gnames[3] = { "Snake", "Minesweeper", "Solitaire" };
        const char *gdesc[3]  = { "Classic W/A/S/D", "Clear the Grid", "52-Card Klondike" };
        const uint8_t *gicons[3] = { icon_snake, icon_mines, icon_solitaire };
        int card_w = (cw - 36) / 3;
        if (card_w < 92) card_w = 92;
        for (int g = 0; g < 3; g++) {
            int gx = cx + 12 + g * (card_w + 6), gy = cy + 56, gh = ch - 72;
            bool hov = g_in(mx, my, gx, gy, card_w, gh);
            auth_button(gx, gy, card_w, gh, "", hov);
            os_draw_icon(gx + (card_w - 32) / 2, gy + 16, gicons[g], 2);
            os_draw_string_styled(gx + (card_w - (int)strlen(gnames[g]) * 8) / 2, gy + 58, gnames[g], 0xFF000080u, 1, FONT_BOLD);
            int dlen = (int)strlen(gdesc[g]) * 8;
            if (dlen < card_w - 4)
                os_draw_string_styled(gx + (card_w - dlen) / 2, gy + 76, gdesc[g], 0xFF404040u, 1, FONT_NORMAL);
            if (clicked && hov) { g_game_mode = g; os_play_sfx(7); }
        }
        return;
    }

    // Top Game Bar with "< Menu" Back Button + Active Game Title + "Deal / Reset"
    bool h_bk = g_in(mx, my, cx + 6, cy + 3, 74, 22);
    auth_button(cx + 6, cy + 3, 74, 22, "< Menu", h_bk);
    if (clicked && h_bk) { g_game_mode = -1; os_play_sfx(6); return; }

    const char *gtitles[3] = { "Snake", "Minesweeper", "Klondike Solitaire" };
    const uint8_t *gicons[3] = { icon_snake, icon_mines, icon_solitaire };
    os_draw_icon(cx + 88, cy + 6, gicons[g_game_mode], 1);
    os_draw_string_styled(cx + 108, cy + 10, gtitles[g_game_mode], 0xFF000080u, 1, FONT_BOLD);

    bool h_new = g_in(mx, my, cx + cw - 66, cy + 3, 60, 22);
    auth_button(cx + cw - 66, cy + 3, 60, 22, "Deal", h_new);
    if (clicked && h_new) {
        if (g_game_mode == 0) sn_reset();
        else if (g_game_mode == 1) ms_reset();
        else sol_reset();
        os_play_sfx(6);
    }

    if (g_game_mode == 0) {
        // SNAKE
        gfx_fill_rect(vx, vy, vw, vh, 0xFF102010u);
        if (!sn_over && ++sn_tick >= 8) {
            sn_tick = 0;
            int nx = sn_x[0] + sn_dx, ny = sn_y[0] + sn_dy;
            if (nx < 0 || nx >= 24 || ny < 0 || ny >= 13) sn_over = true;
            for (int i = 0; i < sn_len; i++) if (sn_x[i] == nx && sn_y[i] == ny) sn_over = true;
            if (!sn_over) {
                for (int i = sn_len; i > 0; i--) { sn_x[i] = sn_x[i-1]; sn_y[i] = sn_y[i-1]; }
                sn_x[0] = nx; sn_y[0] = ny;
                if (nx == sn_fx && ny == sn_fy) {
                    if (sn_len < 60) sn_len++;
                    sn_score += 10; sn_fx = (int)(g_rand() % 22) + 1; sn_fy = (int)(g_rand() % 11) + 1;
                    os_play_sfx(4);
                }
            } else os_play_sfx(2);
        }
        gfx_fill_rect(vx + 8 + sn_fx * 14, vy + 18 + sn_fy * 12, 12, 10, 0xFFFF3030u);
        for (int i = 0; i < sn_len; i++)
            gfx_fill_rect(vx + 8 + sn_x[i] * 14, vy + 18 + sn_y[i] * 12, 12, 10, i == 0 ? 0xFF80FF80u : 0xFF00CC44u);
        os_draw_string_styled(vx + 8, vy + 4, sn_over ? "GAME OVER! Click Deal or press R" : "WASD to move Snake", 0xFFFFFFFFu, 1, FONT_BOLD);
    } else if (g_game_mode == 1) {
        // MINESWEEPER
        auth_bevel_sunken(vx, vy, vw, vh, 0xFFC0C0C0u);
        for (int r = 0; r < 10; r++) {
            for (int c = 0; c < 16; c++) {
                int bx = vx + 16 + c * 20, by = vy + 8 + r * 16;
                if (ms_rev[r][c]) {
                    gfx_fill_rect(bx, by, 19, 15, 0xFFE0E0E0u);
                    if (ms_mine[r][c]) os_draw_string_styled(bx + 5, by + 4, "*", 0xFFCC0000u, 1, FONT_BOLD);
                    else {
                        int cnt = ms_count_neighbors(r, c);
                        if (cnt > 0) { char s[2] = { (char)('0'+cnt), 0 }; os_draw_string_styled(bx+5, by+4, s, 0xFF000080u, 1, FONT_BOLD); }
                    }
                } else {
                    auth_button(bx, by, 19, 15, "", g_in(mx, my, bx, by, 19, 15));
                    if (!ms_over && clicked && g_in(mx, my, bx, by, 19, 15)) {
                        ms_reveal_cell(r, c);
                        if (!ms_over) os_play_sfx(6);
                    }
                }
            }
        }
    } else {
        // KLONDIKE SOLITAIRE (GREEN FELT TABLE)
        gfx_fill_rect(vx, vy, vw, vh, 0xFF007838u);

        // Stock Pile (Top-Left)
        int sx = vx + 10, sy = vy + 6;
        if (sol_stock_n > 0) {
            card_t bk = { 0, 1, false };
            sol_draw_card(sx, sy, bk, false);
        } else {
            auth_bevel_sunken(sx, sy, 36, 46, 0xFF005828u);
            os_draw_string_styled(sx + 10, sy + 19, "O", 0xFF80FF80u, 1, FONT_BOLD);
        }
        if (clicked && g_in(mx, my, sx, sy, 36, 46)) {
            sol_sel_src = -1;
            if (sol_stock_n > 0) {
                card_t c = sol_stock[--sol_stock_n]; c.face_up = true;
                sol_waste[sol_waste_n++] = c; os_play_sfx(6);
            } else {
                while (sol_waste_n > 0) { card_t c = sol_waste[--sol_waste_n]; c.face_up = false; sol_stock[sol_stock_n++] = c; }
                os_play_sfx(6);
            }
        }

        // Waste Pile
        int wx = vx + 54;
        if (sol_waste_n > 0) {
            sol_draw_card(wx, sy, sol_waste[sol_waste_n - 1], sol_sel_src == 7);
            if (clicked && g_in(mx, my, wx, sy, 36, 46)) {
                if (sol_sel_src == 7) sol_try_move_to_found(7, sol_waste_n - 1);
                else { sol_sel_src = 7; sol_sel_idx = sol_waste_n - 1; os_play_sfx(6); }
            }
        } else auth_bevel_sunken(wx, sy, 36, 46, 0xFF005828u);

        // 4 Foundation Piles (Top-Right)
        const char *flbl[4] = { "S", "H", "D", "C" };
        int col_step = (vw - 16) / 7; if (col_step < 38) col_step = 38;
        for (int f = 0; f < 4; f++) {
            int col_step = (vw - 16) / 7; if (col_step < 38) col_step = 38;
        int fx = vx + 8 + (3 + f) * col_step;
            if (sol_found_n[f] > 0) sol_draw_card(fx, sy, sol_found[f][sol_found_n[f] - 1], false);
            else {
                auth_bevel_sunken(fx, sy, 36, 46, 0xFF005828u);
                os_draw_string_styled(fx + 14, sy + 19, flbl[f], 0xFF90EE90u, 1, FONT_BOLD);
            }
            if (clicked && g_in(mx, my, fx, sy, 36, 46) && sol_sel_src >= 0) {
                sol_try_move_to_found(sol_sel_src, sol_sel_idx);
            }
        }
        
        // 7 Tableau Columns
        for (int c = 0; c < 7; c++) {
            int tx = vx + 8 + c * col_step, ty = vy + 56;
            if (sol_tab_n[c] == 0) {
                auth_bevel_sunken(tx, ty, 36, 46, 0xFF005828u);
                if (clicked && g_in(mx, my, tx, ty, 36, 46) && sol_sel_src >= 0) {
                    card_t mv = (sol_sel_src == 7) ? sol_waste[sol_waste_n - 1] : sol_tab[sol_sel_src][sol_sel_idx];
                    if (mv.rank == 13) { // King onto empty column
                        if (sol_sel_src == 7) { sol_tab[c][sol_tab_n[c]++] = mv; sol_waste_n--; }
                        else {
                            for (int k = sol_sel_idx; k < sol_tab_n[sol_sel_src]; k++) sol_tab[c][sol_tab_n[c]++] = sol_tab[sol_sel_src][k];
                            sol_tab_n[sol_sel_src] = sol_sel_idx;
                            if (sol_tab_n[sol_sel_src] > 0) sol_tab[sol_sel_src][sol_tab_n[sol_sel_src]-1].face_up = true;
                        }
                        sol_sel_src = -1; os_play_sfx(4);
                    }
                }
                continue;
            }
            for (int r = 0; r < sol_tab_n[c]; r++) {
                int c_step = (vh - 108) / (sol_tab_n[c] > 1 ? sol_tab_n[c] - 1 : 1);
            if (c_step > 12) c_step = 12;
            if (c_step < 5) c_step = 5;
            int cy_card = ty + r * c_step;
                bool is_sel = (sol_sel_src == c && r >= sol_sel_idx);
                sol_draw_card(tx, cy_card, sol_tab[c][r], is_sel);
                int hit_h = (r == sol_tab_n[c] - 1) ? 46 : 11;
                if (clicked && g_in(mx, my, tx, cy_card, 36, hit_h) && sol_tab[c][r].face_up) {
                    if (sol_sel_src == c && sol_sel_idx == r) {
                        sol_try_move_to_found(c, r); // Double-click sends top card to Foundation!
                    } else if (sol_sel_src >= 0 && sol_sel_src != c && r == sol_tab_n[c] - 1) {
                        card_t mv = (sol_sel_src == 7) ? sol_waste[sol_waste_n - 1] : sol_tab[sol_sel_src][sol_sel_idx];
                        card_t dst = sol_tab[c][r];
                        if (sol_is_red(mv.suit) != sol_is_red(dst.suit) && mv.rank + 1 == dst.rank) {
                            if (sol_sel_src == 7) { sol_tab[c][sol_tab_n[c]++] = mv; sol_waste_n--; }
                            else {
                                for (int k = sol_sel_idx; k < sol_tab_n[sol_sel_src]; k++) sol_tab[c][sol_tab_n[c]++] = sol_tab[sol_sel_src][k];
                                sol_tab_n[sol_sel_src] = sol_sel_idx;
                                if (sol_tab_n[sol_sel_src] > 0) sol_tab[sol_sel_src][sol_tab_n[sol_sel_src]-1].face_up = true;
                            }
                            sol_sel_src = -1; os_play_sfx(4);
                        } else { sol_sel_src = c; sol_sel_idx = r; os_play_sfx(6); }
                    } else { sol_sel_src = c; sol_sel_idx = r; os_play_sfx(6); }
                }
            }
        }
    }
}
