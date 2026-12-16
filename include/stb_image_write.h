#ifndef INCLUDE_STB_IMAGE_WRITE_H
#define INCLUDE_STB_IMAGE_WRITE_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef void stbi_write_func(void *context, void *data, int size);

#ifdef STB_IMAGE_WRITE_IMPLEMENTATION
static uint32_t stbiw_crc32(const uint8_t *buf, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1u));
    }
    return ~crc;
}

static void stbiw_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)(v);
}

static void stbiw_chunk(stbi_write_func *func, void *ctx, const char tag[4], const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    stbiw_be32(hdr, len);
    memcpy(hdr + 4, tag, 4);
    func(ctx, hdr, 8);
    if (len > 0) func(ctx, (void *)data, (int)len);

    uint32_t crc = 0xFFFFFFFFu;
    for (int i = 0; i < 4; i++) {
        crc ^= (uint8_t)tag[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1u));
    }
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1u));
    }
    uint8_t cbuf[4];
    stbiw_be32(cbuf, ~crc);
    func(ctx, cbuf, 4);
}

static int stbi_write_png_to_func(stbi_write_func *func, void *context, int w, int h, int comp, const void *data, int stride_bytes) {
    if (!func || w <= 0 || h <= 0 || comp != 4) return 0;
    const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    func(context, (void *)sig, 8);

    uint8_t ihdr[13] = {0};
    stbiw_be32(ihdr, (uint32_t)w);
    stbiw_be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 6; // 8-bit RGBA
    stbiw_chunk(func, context, "IHDR", ihdr, 13);

    uint32_t raw_len = (uint32_t)(h * (1 + w * 4));
    static uint8_t zbuf[8192];
    if (raw_len + 16 > sizeof(zbuf)) return 0;

    uint32_t zp = 0;
    zbuf[zp++] = 0x78; zbuf[zp++] = 0x01; // Zlib header
    zbuf[zp++] = 0x01;                    // Final uncompressed DEFLATE block
    zbuf[zp++] = (uint8_t)(raw_len & 0xFF);
    zbuf[zp++] = (uint8_t)(raw_len >> 8);
    uint16_t nlen = (uint16_t)(~raw_len);
    zbuf[zp++] = (uint8_t)(nlen & 0xFF);
    zbuf[zp++] = (uint8_t)(nlen >> 8);

    uint32_t s1 = 1, s2 = 0;
    const uint8_t *src = (const uint8_t *)data;
    for (int y = 0; y < h; y++) {
        zbuf[zp++] = 0; // Filter type 0 (None)
        s1 = (s1 + 0) % 65521u; s2 = (s2 + s1) % 65521u;
        const uint8_t *row = src + y * stride_bytes;
        for (int x = 0; x < w * 4; x++) {
            uint8_t v = row[x];
            zbuf[zp++] = v;
            s1 = (s1 + v) % 65521u;
            s2 = (s2 + s1) % 65521u;
        }
    }
    stbiw_be32(zbuf + zp, (s2 << 16) | s1); // Adler-32
    zp += 4;

    stbiw_chunk(func, context, "IDAT", zbuf, zp);
    stbiw_chunk(func, context, "IEND", 0, 0);
    return 1;
}
#endif
#endif
