#include "retro_zip.h"
#include "gfx.h"
#include "ramfs.h"
#include "disk.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_play_sfx(int id);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);
extern const uint8_t icon_folder[256], icon_file[256], icon_terminal[256];

#define FONT_NORMAL 0
#define FONT_BOLD   1
#define MAX_DESK_ITEMS 6

typedef struct { bool active; bool is_folder; char name[20]; int x, y; } desk_pin_t;
desk_pin_t g_desk_pins[MAX_DESK_ITEMS];
static int  g_folder_seq = 1;
static char g_cur_folder[24] = "";
static int  g_fm_sel = 0;
static char g_fm_status[48] = "Saved to system/pos.txt";
static char g_clip_path[44] = "", g_clip_name[24] = "";
static char g_last_sel_path[44] = "", g_last_sel_name[24] = "";

static bool fm_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

static void fm_int_s(int v, char *out) {
    if (v <= 0) { out[0] = '0'; out[1] = 0; return; }
    char t[12]; int tp = 0, p = 0;
    while (v > 0) { t[tp++] = '0' + (v % 10); v /= 10; }
    while (tp > 0) out[p++] = t[--tp];
    out[p] = 0;
}

static int fm_parse_int(const char **p) {
    int v = 0;
    while (**p == ' ' || **p == ',') (*p)++;
    while (**p >= '0' && **p <= '9') { v = v * 10 + (**p - '0'); (*p)++; }
    return v;
}

void fm_save_pos_file(void) {
    char buf[384] = "";
    for (int i = 0; i < MAX_DESK_ITEMS; i++) {
        if (!g_desk_pins[i].active) continue;
        strcat(buf, g_desk_pins[i].is_folder ? "D," : "F,");
        strcat(buf, g_desk_pins[i].name); strcat(buf, ",");
        char xs[12], ys[12];
        fm_int_s(g_desk_pins[i].x, xs); fm_int_s(g_desk_pins[i].y, ys);
        strcat(buf, xs); strcat(buf, ","); strcat(buf, ys); strcat(buf, "\n");
    }
    ramfs_write("system/pos.txt", buf, strlen(buf));
    if (disk_is_present()) disk_save_ramfs();
}

void fm_load_pos_file(void) {
    memset(g_desk_pins, 0, sizeof(g_desk_pins));
    char buf[384];
    int n = ramfs_read("system/pos.txt", buf, sizeof(buf) - 1);
    if (n <= 0) return;
    buf[n] = 0;
    const char *p = buf;
    int idx = 0;
    while (*p && idx < MAX_DESK_ITEMS) {
        if (*p == '\r' || *p == '\n') { p++; continue; }
        bool is_d = (*p == 'D');
        while (*p && *p != ',') p++;
        if (*p == ',') p++;
        int nl = 0;
        while (*p && *p != ',' && *p != '\n' && nl < 19) g_desk_pins[idx].name[nl++] = *p++;
        g_desk_pins[idx].name[nl] = 0;
        if (*p == ',') p++;
        int x = fm_parse_int(&p);
        if (*p == ',') p++;
        int y = fm_parse_int(&p);
        while (*p && *p != '\n') p++;
        if (g_desk_pins[idx].name[0]) {
            g_desk_pins[idx].active = true;
            g_desk_pins[idx].is_folder = is_d;
            g_desk_pins[idx].x = (x > 0) ? x : 118;
            g_desk_pins[idx].y = (y > 0) ? y : (18 + idx * 82);
            idx++;
        }
    }
}

void fm_pin_item(const char *name, bool is_folder) {
    for (int i = 0; i < MAX_DESK_ITEMS; i++)
        if (g_desk_pins[i].active && strcmp(g_desk_pins[i].name, name) == 0) return;
    for (int i = 0; i < MAX_DESK_ITEMS; i++) {
        if (!g_desk_pins[i].active) {
            g_desk_pins[i].active = true;
            g_desk_pins[i].is_folder = is_folder;
            strncpy(g_desk_pins[i].name, name, 19); g_desk_pins[i].name[19] = 0;
            g_desk_pins[i].x = 118 + (i / 5) * 86;
            g_desk_pins[i].y = 18 + (i % 5) * 82;
            fm_save_pos_file();
            return;
        }
    }
}

void fm_create_folder(bool pin_to_desktop) {
    char fname[20] = "Folder_";
    fname[7] = '0' + (g_folder_seq % 10); fname[8] = 0; g_folder_seq++;
    char marker[32]; strcpy(marker, fname); strcat(marker, "/.dir");
    ramfs_write(marker, "DIR", 3);
    if (pin_to_desktop) fm_pin_item(fname, true);
    else if (disk_is_present()) disk_save_ramfs();
    strcpy(g_fm_status, "Created "); strcat(g_fm_status, fname);
}

void fm_create_desktop_file(void) {
    char fname[20] = "note_";
    fname[5] = '0' + (g_folder_seq % 10); strcat(fname, ".txt"); g_folder_seq++;
    ramfs_write(fname, "Desktop file note\n", 18);
    fm_pin_item(fname, false);
}

void fm_rename_desk_item(int idx, const char *new_name) {
    if (idx < 0 || idx >= MAX_DESK_ITEMS || !g_desk_pins[idx].active || !new_name[0]) return;
    char old_n[20]; strcpy(old_n, g_desk_pins[idx].name);
    if (strcmp(old_n, new_name) == 0) return;
    if (g_desk_pins[idx].is_folder) {
        char om[32], nm[32];
        strcpy(om, old_n); strcat(om, "/.dir");
        strcpy(nm, new_name); strcat(nm, "/.dir");
        ramfs_write(nm, "DIR", 3); ramfs_delete(om);
        // Move any files inside old_n/ to new_name/
        char opfx[24]; strcpy(opfx, old_n); strcat(opfx, "/"); size_t opl = strlen(opfx);
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            const char *fn = ramfs_get_name(i);
            if (!fn || strncmp(fn, opfx, opl) != 0) continue;
            static uint8_t fb[1024]; int n = ramfs_read(fn, fb, sizeof(fb));
            if (n >= 0) {
                char nf[44]; strcpy(nf, new_name); strcat(nf, "/"); strcat(nf, fn + opl);
                ramfs_write(nf, fb, (size_t)n); ramfs_delete(fn);
            }
        }
    } else {
        static uint8_t b[1024]; int n = ramfs_read(old_n, b, sizeof(b));
        if (n >= 0) { ramfs_write(new_name, b, (size_t)n); ramfs_delete(old_n); }
    }
    strncpy(g_desk_pins[idx].name, new_name, 19); g_desk_pins[idx].name[19] = 0;
    fm_save_pos_file();
}

void fm_open_folder_on_desktop(const char *name, bool is_folder) {
    if (is_folder) { strncpy(g_cur_folder, name, 20); g_cur_folder[20] = 0; g_fm_sel = 0; }
    else { g_cur_folder[0] = 0; g_fm_sel = 0; }
}

void app_filemgr_key(char ch) {
    if (ch == 3 && g_last_sel_path[0]) {
        strcpy(g_clip_path, g_last_sel_path); strcpy(g_clip_name, g_last_sel_name);
        strcpy(g_fm_status, "Copied: "); strcat(g_fm_status, g_clip_name); os_play_sfx(6);
    } else if (ch == 22 && g_clip_path[0]) {
        static uint8_t cbuf[1024]; int n = ramfs_read(g_clip_path, cbuf, sizeof(cbuf));
        if (n >= 0 && strcmp(g_cur_folder, "terminal") != 0 && strcmp(g_cur_folder, "system") != 0) {
            char dst[44] = ""; if (g_cur_folder[0]) { strcpy(dst, g_cur_folder); strcat(dst, "/"); }
            strcat(dst, g_clip_name); ramfs_write(dst, cbuf, (size_t)n);
            if (disk_is_present()) disk_save_ramfs();
            strcpy(g_fm_status, "Pasted: "); strcat(g_fm_status, dst); os_play_sfx(4);
        }
    }
}

void app_filemgr_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked, bool *out_open_term) {
    bool h_up=fm_in(mx,my,cx+4,cy+3,42,20), h_mkd=fm_in(mx,my,cx+50,cy+3,76,20), h_new=fm_in(mx,my,cx+130,cy+3,66,20);
    bool h_mov=fm_in(mx,my,cx+200,cy+3,62,20), h_pin=fm_in(mx,my,cx+266,cy+3,72,20), h_del=fm_in(mx,my,cx+342,cy+3,52,20);
    auth_button(cx+4,cy+3,42,20,"C:/",h_up); auth_button(cx+50,cy+3,76,20,"+Folder",h_mkd); auth_button(cx+130,cy+3,66,20,"+File",h_new);
    auth_button(cx+200,cy+3,62,20,"Move",h_mov); auth_button(cx+266,cy+3,72,20,"Desktop",h_pin); auth_button(cx+342,cy+3,52,20,"Del",h_del);

    if (clicked && h_up) { g_cur_folder[0]=0; g_fm_sel=0; os_play_sfx(6); }
    if (clicked && h_mkd) { fm_create_folder(false); os_play_sfx(4); }
    if (clicked && h_new) {
        char p[44]=""; if (g_cur_folder[0]) { strcpy(p,g_cur_folder); strcat(p,"/"); }
        strcat(p,"note.txt"); ramfs_write(p,"RetroOS Note\n",13);
        if (disk_is_present()) disk_save_ramfs();
        strcpy(g_fm_status,"Created note.txt"); os_play_sfx(4);
    }

    char addr[40]="C:/"; strcat(addr,g_cur_folder);
    auth_bevel_sunken(cx+4,cy+26,cw-8,18,0xFFFFFFFF);
    os_draw_string_styled(cx+10,cy+31,addr,0xFF000080,1,FONT_BOLD);

    int list_w=(cw/2)+12, prev_x=cx+list_w+8, prev_w=cw-list_w-12, pane_y=cy+48, pane_h=ch-68;
    auth_bevel_sunken(cx+4,pane_y,list_w,pane_h,0xFFFFFFFF);
    auth_bevel_sunken(prev_x,pane_y,prev_w,pane_h,0xFFFFFFF0);

    char item_names[16][32]; bool item_is_dir[16]; int item_cnt=0;
    char user_dirs[8][20]; int udir_cnt=0;
    for (int i=0;i<RAMFS_MAX_FILES;i++) {
        const char *fn=ramfs_get_name(i); if (!fn||!fn[0]) continue;
        const char *sl=strchr(fn,'/');
        if (sl && strcmp(sl,"/.dir")==0 && udir_cnt<8) {
            int nl=(int)(sl-fn); if (nl>19) nl=19;
            memcpy(user_dirs[udir_cnt],fn,(size_t)nl); user_dirs[udir_cnt][nl]=0; udir_cnt++;
        }
    }

    if (g_cur_folder[0]==0) {
        strcpy(item_names[item_cnt],"system"); item_is_dir[item_cnt++]=true;
        strcpy(item_names[item_cnt],"terminal"); item_is_dir[item_cnt++]=true;
        for (int u=0;u<udir_cnt && item_cnt<16;u++) { strcpy(item_names[item_cnt],user_dirs[u]); item_is_dir[item_cnt++]=true; }
        for (int i=0;i<RAMFS_MAX_FILES && item_cnt<16;i++) {
            const char *fn=ramfs_get_name(i); if (!fn||!fn[0]||strchr(fn,'/')) continue;
            strncpy(item_names[item_cnt],fn,31); item_names[item_cnt][31]=0; item_is_dir[item_cnt++]=false;
        }
    } else if (strcmp(g_cur_folder,"terminal")==0) {
        strcpy(item_names[0],"term_app.exe"); item_is_dir[0]=false; item_cnt=1;
    } else {
        char pfx[24]; strcpy(pfx,g_cur_folder); strcat(pfx,"/"); size_t pl=strlen(pfx);
        for (int i=0;i<RAMFS_MAX_FILES && item_cnt<16;i++) {
            const char *fn=ramfs_get_name(i); if (!fn||strncmp(fn,pfx,pl)!=0) continue;
            if (strcmp(fn+pl,".dir")==0) continue;
            strncpy(item_names[item_cnt],fn+pl,31); item_names[item_cnt][31]=0; item_is_dir[item_cnt++]=false;
        }
    }

    if (g_fm_sel>=item_cnt) g_fm_sel=item_cnt>0?item_cnt-1:0;
    for (int i=0;i<item_cnt;i++) {
        int ry=pane_y+4+i*19; if (ry+18>pane_y+pane_h) break;
        bool sel=(g_fm_sel==i);
        if (sel) gfx_fill_rect(cx+6,ry-1,list_w-4,18,0xFF000080);
        os_draw_icon(cx+10,ry,item_is_dir[i]?icon_folder:(strcmp(item_names[i],"term_app.exe")==0?icon_terminal:icon_file),1);
        os_draw_string_styled(cx+30,ry+4,item_names[i],sel?0xFFFFFFFF:0xFF000000,1,item_is_dir[i]?FONT_BOLD:FONT_NORMAL);
        if (clicked && fm_in(mx,my,cx+6,ry-1,list_w-4,18)) {
            if (g_fm_sel==i && item_is_dir[i]) { strcpy(g_cur_folder,item_names[i]); g_fm_sel=0; }
            else g_fm_sel=i;
            os_play_sfx(6);
        }
    }

    g_last_sel_path[0]=0; g_last_sel_name[0]=0;
    if (item_cnt>0) {
        const char *cn=item_names[g_fm_sel]; bool cd=item_is_dir[g_fm_sel];
        if (!cd && strcmp(cn,"term_app.exe")!=0) {
            if (g_cur_folder[0]) { strcpy(g_last_sel_path,g_cur_folder); strcat(g_last_sel_path,"/"); }
            strcat(g_last_sel_path,cn); strcpy(g_last_sel_name,cn);
        }
        if (clicked && h_mov && g_last_sel_path[0] && strcmp(g_cur_folder,"system")!=0) {
            static uint8_t mb[1024]; int mn=ramfs_read(g_last_sel_path,mb,sizeof(mb));
            if (mn>=0 && g_cur_folder[0]==0 && udir_cnt>0) {
                char dst[44]; strcpy(dst,user_dirs[0]); strcat(dst,"/"); strcat(dst,cn);
                ramfs_write(dst,mb,(size_t)mn); ramfs_delete(g_last_sel_path);
                if (disk_is_present()) disk_save_ramfs();
                strcpy(g_fm_status,"Moved to "); strcat(g_fm_status,dst); os_play_sfx(4);
            } else if (mn>=0 && g_cur_folder[0]!=0) {
                ramfs_write(cn,mb,(size_t)mn); ramfs_delete(g_last_sel_path);
                if (disk_is_present()) disk_save_ramfs();
                strcpy(g_fm_status,"Moved to C:/"); os_play_sfx(4);
            }
        }
        if (clicked && h_pin) { fm_pin_item(cn,cd); strcpy(g_fm_status,"Saved to system/pos.txt!"); os_play_sfx(4); }
        if (clicked && h_del && strcmp(g_cur_folder,"system")!=0 && strcmp(cn,"system")!=0 && strcmp(cn,"terminal")!=0 && strcmp(cn,"term_app.exe")!=0) {
            if (cd) { char mk[32]; strcpy(mk,cn); strcat(mk,"/.dir"); ramfs_delete(mk); }
            else ramfs_delete(g_last_sel_path);
            for (int p=0;p<MAX_DESK_ITEMS;p++) if (g_desk_pins[p].active && strcmp(g_desk_pins[p].name,cn)==0) g_desk_pins[p].active=false;
            fm_save_pos_file(); strcpy(g_fm_status,"Deleted"); os_play_sfx(9);
        }
        os_draw_string_styled(prev_x+6,pane_y+6,cn,0xFF000080,1,FONT_BOLD);
        int clen = (int)strlen(cn);
        bool is_zip = (clen > 4 && strcmp(cn + clen - 4, ".zip") == 0);
        if (strcmp(cn, "term_app.exe") != 0 && strcmp(cn, "system") != 0) {
            bool h_zp = fm_in(mx, my, prev_x + 6, pane_y + pane_h - 24, 54, 20);
            auth_button(prev_x + 6, pane_y + pane_h - 24, 54, 20, "Zip", h_zp);
            if (clicked && h_zp) {
                char src_p[44] = "";
                if (g_cur_folder[0]) { strcpy(src_p, g_cur_folder); strcat(src_p, "/"); }
                strcat(src_p, cn);
                char dst_z[44] = "";
                strncpy(dst_z, cn, 20); dst_z[20] = 0;
                strcat(dst_z, ".zip");
                int zc = retro_zip_encode(src_p, dst_z);
                strcpy(g_fm_status, zc > 0 ? "Created .zip archive!" : "Zip failed");
                os_play_sfx(zc > 0 ? 4 : 2);
            }
            if (is_zip) {
                bool h_uz = fm_in(mx, my, prev_x + 64, pane_y + pane_h - 24, 64, 20);
                auth_button(prev_x + 64, pane_y + pane_h - 24, 64, 20, "Unzip", h_uz);
                if (clicked && h_uz) {
                    int uc = retro_zip_decode(g_last_sel_path);
                    strcpy(g_fm_status, uc > 0 ? "Extracted .zip files!" : "Unzip failed");
                    os_play_sfx(uc > 0 ? 4 : 2);
                }
            }
        }
        if (strcmp(cn,"term_app.exe")==0) {
            bool hr=fm_in(mx,my,prev_x+8,pane_y+28,120,24);
            auth_button(prev_x+8,pane_y+28,120,24,"Run Terminal",hr);
            if (clicked && hr && out_open_term) { *out_open_term=true; os_play_sfx(7); }
        } else if (!cd) {
            char pb[180]; int pn=ramfs_read(g_last_sel_path,pb,sizeof(pb)-1);
            if (pn>0) {
                pb[pn]=0; int mc=(prev_w-12)/8; if (mc>26) mc=26;
                char ln[30]; int lp=0, py=pane_y+26;
                for (int k=0;k<=pn;k++) {
                    if (pb[k]=='\n'||pb[k]==0||lp>=mc) {
                        ln[lp]=0; os_draw_string_styled(prev_x+6,py,ln,0xFF000000,1,FONT_NORMAL);
                        py+=14; lp=0; if (pb[k]==0||py>pane_y+pane_h-14) break;
                    } else if (pb[k]!='\r') ln[lp++]=pb[k];
                }
            }
        }
    }
    auth_bevel_sunken(cx+4,cy+ch-17,cw-8,15,0xFFC0C0C0);
    os_draw_string_styled(cx+8,cy+ch-13,g_fm_status,0xFF000080,1,FONT_NORMAL);
}
