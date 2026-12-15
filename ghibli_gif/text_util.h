#ifndef HAVE_TEXT_UTIL_H
#define HAVE_TEXT_UTIL_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <stdint.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include "time.h"

#define FONT_FIRST  0x20
#define FONT_LAST   0x5F
#define FONT_W      8
#define FONT_H      16

#define FB_W        240               
#define FB_H        320

#define LOGICAL_W  FB_H   /* 320 */
#define LOGICAL_H  FB_W   /* 240 */

/* ── calendar frame renderer ───────────────────────────────────────────────
 *
 * Layout (on a 240×240 display):
 *
 *   y= 70   HH:MM:SS         (scale-2: 16×32, 8 chars → 128 px wide, centred)
 *   y=120   YYYY/MM/DD       (scale-2: 8 chars → 144 px wide, centred)
 *   y=152   DAY OF WEEK      (scale-1, centred)
 *
 * Scale-2 uses a simple 2×2 pixel expansion so the clock is large and
 * readable on a small 240×240 panel without a vector font library.
 */

#define SCALE_TIME  2     /* pixel multiplier for HH:MM:SS */
#define SCALE_DATE  2     /* pixel multiplier for date line */
#define SCALE_DOW   1     /* day-of-week smaller            */

#define GHIBLI_BG_DIR       "/opt/ghibli_bg"

extern const uint8_t g_font[(FONT_LAST - FONT_FIRST + 1)][FONT_H];

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t v = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    return ~v & 0xFFFF;
}

/* Draw text with black outline for readability on any background */
void draw_string_scaled_centered_outlined(uint16_t *buf, int cy,
                                          const char *s, uint16_t fg,
                                          int sx, int sy);

void render_calendar_frame(uint16_t *fbmem_hw);

/* calendar framebuffer */
extern uint16_t calendar_buf[FB_W * FB_H];

extern uint16_t g_bg_buf[FB_W * FB_H];    /* cached background */

extern int background_day_idx;   

#endif /* HAVE_TEXT_UTIL_H */