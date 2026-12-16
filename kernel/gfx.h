#ifndef KERNEL_GFX_H
#define KERNEL_GFX_H

#include <stdint.h>
#include <stddef.h>

#define GFX_WIDTH  640
#define GFX_HEIGHT 480

int       gfx_init(void);
int       gfx_is_present(void);
uint32_t *gfx_framebuffer(void);

void gfx_put_pixel(int x, int y, uint32_t color);
void gfx_fill_rect(int x, int y, int w, int h, uint32_t color);
void gfx_draw_char(int x, int y, char c, uint32_t fg, uint32_t bg);
void gfx_draw_string(int x, int y, const char *s, uint32_t fg, uint32_t bg);

void gfx_term_init(void);
void gfx_term_putc(char c);
void gfx_term_clear(void);
void gfx_term_blink_tick(void);

#endif
