#ifndef RETRO_ZIP_H
#define RETRO_ZIP_H
#include "ramfs.h"
#include "disk.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

static uint32_t rzip_crc32(const uint8_t *buf, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int k = 0; k < 8; k++)
            crc = (crc & 1) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
    }
    return ~crc;
}

static void rzip_w16(uint8_t *p, uint16_t v) { p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; }
static void rzip_w32(uint8_t *p, uint32_t v) {
    p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF; p[3] = (v >> 24) & 0xFF;
}
static uint16_t rzip_r16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rzip_r32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Encodes a file or entire folder from RamFS into a valid standard PKZIP (.zip) archive!
static int retro_zip_encode(const char *target_name, const char *out_zip_path) {
    static uint8_t zbuf[16384];
    static uint8_t cdir[2048];
    int zp = 0, cp = 0, count = 0;
    size_t tlen = strlen(target_name);

    for (int i = 0; i < RAMFS_MAX_FILES; i++) {
        const char *fn = ramfs_get_name(i);
        if (!fn || !fn[0]) continue;
        if (strcmp(fn, out_zip_path) == 0) continue;
        // Match exact file OR any file inside target folder ("folder/...")
        bool match = (strcmp(fn, target_name) == 0) ||
                     (strncmp(fn, target_name, tlen) == 0 && fn[tlen] == '/');
        if (!match) continue;
        if (strstr(fn, "/.dir")) continue;

        static uint8_t fdata[4096];
        int flen = ramfs_read(fn, fdata, sizeof(fdata));
        if (flen < 0) continue;

        uint16_t nlen = (uint16_t)strlen(fn);
        if (zp + 30 + nlen + flen + cp + 46 + nlen + 22 >= (int)sizeof(zbuf)) break;

        uint32_t crc = rzip_crc32(fdata, (size_t)flen);
        uint32_t lhdr_off = (uint32_t)zp;

        // 1. Local File Header (30 bytes + filename + data)
        rzip_w32(zbuf + zp, 0x04034B50u);
        rzip_w16(zbuf + zp + 4, 20);
        rzip_w16(zbuf + zp + 6, 0);
        rzip_w16(zbuf + zp + 8, 0); // Store (uncompressed PKZIP method 0)
        rzip_w16(zbuf + zp + 10, 0); rzip_w16(zbuf + zp + 12, 0x0021);
        rzip_w32(zbuf + zp + 14, crc);
        rzip_w32(zbuf + zp + 18, (uint32_t)flen);
        rzip_w32(zbuf + zp + 22, (uint32_t)flen);
        rzip_w16(zbuf + zp + 26, nlen);
        rzip_w16(zbuf + zp + 28, 0);
        memcpy(zbuf + zp + 30, fn, nlen);
        memcpy(zbuf + zp + 30 + nlen, fdata, (size_t)flen);
        zp += 30 + nlen + flen;

        // 2. Central Directory Entry (46 bytes + filename)
        rzip_w32(cdir + cp, 0x02014B50u);
        rzip_w16(cdir + cp + 4, 20); rzip_w16(cdir + cp + 6, 20);
        rzip_w16(cdir + cp + 8, 0);  rzip_w16(cdir + cp + 10, 0);
        rzip_w16(cdir + cp + 12, 0); rzip_w16(cdir + cp + 14, 0x0021);
        rzip_w32(cdir + cp + 16, crc);
        rzip_w32(cdir + cp + 20, (uint32_t)flen);
        rzip_w32(cdir + cp + 24, (uint32_t)flen);
        rzip_w16(cdir + cp + 28, nlen);
        rzip_w16(cdir + cp + 30, 0); rzip_w16(cdir + cp + 32, 0);
        rzip_w16(cdir + cp + 34, 0); rzip_w16(cdir + cp + 36, 0);
        rzip_w32(cdir + cp + 38, 0x20);
        rzip_w32(cdir + cp + 42, lhdr_off);
        memcpy(cdir + cp + 46, fn, nlen);
        cp += 46 + nlen;
        count++;
    }

    if (count == 0) return 0;
    uint32_t cdir_off = (uint32_t)zp;
    memcpy(zbuf + zp, cdir, (size_t)cp);
    zp += cp;

    // 3. End of Central Directory Record (22 bytes)
    rzip_w32(zbuf + zp, 0x06054B50u);
    rzip_w16(zbuf + zp + 4, 0); rzip_w16(zbuf + zp + 6, 0);
    rzip_w16(zbuf + zp + 8, (uint16_t)count);
    rzip_w16(zbuf + zp + 10, (uint16_t)count);
    rzip_w32(zbuf + zp + 12, (uint32_t)cp);
    rzip_w32(zbuf + zp + 16, cdir_off);
    rzip_w16(zbuf + zp + 20, 0);
    zp += 22;

    ramfs_write(out_zip_path, zbuf, (size_t)zp);
    if (disk_is_present()) disk_save_ramfs();
    return count;
}

// Decodes and extracts all files from a standard PKZIP (.zip) archive into RamFS!
static int retro_zip_decode(const char *zip_path) {
    static uint8_t zbuf[16384];
    int zlen = ramfs_read(zip_path, zbuf, sizeof(zbuf));
    if (zlen < 30) return -1;

    int pos = 0, extracted = 0;
    while (pos + 30 <= zlen && rzip_r32(zbuf + pos) == 0x04034B50u) {
        uint16_t method = rzip_r16(zbuf + pos + 8);
        uint32_t csize  = rzip_r32(zbuf + pos + 18);
        uint16_t nlen   = rzip_r16(zbuf + pos + 26);
        uint16_t elen   = rzip_r16(zbuf + pos + 28);
        int hdr_end = pos + 30 + nlen + elen;
        if (hdr_end + (int)csize > zlen) break;

        char fname[64];
        int cp_n = nlen < 63 ? nlen : 63;
        memcpy(fname, zbuf + pos + 30, (size_t)cp_n);
        fname[cp_n] = 0;

        if (method == 0 && cp_n > 0 && fname[cp_n - 1] != '/') {
            // Ensure parent directory marker exists if inside a folder
            char *sl = strchr(fname, '/');
            if (sl) {
                char dmarker[64];
                int dl = (int)(sl - fname);
                memcpy(dmarker, fname, (size_t)dl);
                dmarker[dl] = 0;
                strcat(dmarker, "/.dir");
                ramfs_write(dmarker, "DIR", 3);
            }
            char out_name[64];
            static uint8_t chk[4];
            if (ramfs_read(fname, chk, 1) >= 0 && !strchr(fname, '/')) {
                strcpy(out_name, "unzip_");
                strncat(out_name, fname, 56);
            } else {
                strncpy(out_name, fname, 63);
                out_name[63] = 0;
            }
            ramfs_write(out_name, zbuf + hdr_end, csize);
            extracted++;
        }
        pos = hdr_end + (int)csize;
    }
    if (extracted > 0 && disk_is_present()) disk_save_ramfs();
    return extracted;
}
#endif
