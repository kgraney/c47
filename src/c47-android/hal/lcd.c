// SPDX-License-Identifier: GPL-3.0-only
// SPDX-FileCopyrightText: Copyright The C47 Authors

// Android HAL: LCD
//
// The engine expects a 400x240 monochrome framebuffer. Internally that's
// stored in `lcd_buffer` as 240 rows of 52 bytes:
//   byte 0 : dirty flag (1 = line changed)
//   byte 1 : row number  (bottom line is 0)
//   bytes 2..51 : 50 bytes of packed pixel data (1 bit = 1 pixel, LSB-first)
//
// The bit-twiddling code (bitblt24, lcd_fill_rect) is identical to the GTK
// simulator port; the only Android-specific bits are:
//   - we allocate lcd_buffer ourselves (the GTK port does this inside
//     gtkGui.c during UI setup)
//   - LCD_write_line only flips a dirty flag; the JNI bridge reads the
//     buffer directly, there's no widget to poke.
//   - refresh_gui is a no-op.

#include "c47.h"

#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic ignored "-Wunused-parameter"

// print_caller is a static-inline no-op in hal/lcd.h's non-PC branch.

static bool_t _lcd_dirty = false;

void c47_android_lcd_init(void) {
  if(lcd_buffer == NULL) {
    // SCREEN_HEIGHT rows * (SCREEN_WIDTH/8 + 2) bytes + 2 header. Same shape as gtkGui.c.
    const size_t sz = (size_t)SCREEN_HEIGHT * (SCREEN_WIDTH / 8 + 2) + 2;
    lcd_buffer = (uint8_t *)calloc(sz, 1);
    for(uint8_t row = 0; row < SCREEN_HEIGHT; row++) {
      lcd_buffer[52 * row + 1] = SCREEN_HEIGHT - row - 1;
    }
  }
  _lcd_dirty = true;
}

// True if any line was marked dirty since the last call; clears the flag.
int c47_android_lcd_take_dirty(void) {
  int was = _lcd_dirty ? 1 : 0;
  _lcd_dirty = false;
  return was;
}

// Raw access to the packed framebuffer for the JNI-side ARGB unpacker.
// Layout matches c47_android_lcd_copy_to's source: 240 rows of 52 bytes
// (header byte + row-index byte + 50 bytes of LSB-first bits, right edge first).
const uint8_t *c47_android_lcd_raw(void) {
  return lcd_buffer;
}

// Copy the current 400x240 image into `out` as 1-byte-per-pixel (0 = off, 1 = on).
// `out` must be SCREEN_WIDTH * SCREEN_HEIGHT bytes (96000).
//
// Buffer layout (matching the GTK port's LCD_write_line):
//   buffer row 0   -> top of screen, row 239 -> bottom
//   byte 0 of a row -> rightmost 8 pixels (LSB = rightmost)
//   byte 49        -> leftmost 8 pixels (MSB = leftmost)
// Output is left-to-right, top-to-bottom, so we mirror x to read from the
// right end of each row.
void c47_android_lcd_copy_to(uint8_t *out) {
  if(!out || !lcd_buffer) return;
  for(uint32_t row = 0; row < SCREEN_HEIGHT; row++) {
    const uint8_t *line = &lcd_buffer[52 * row + 2];
    uint8_t *dst = out + row * SCREEN_WIDTH;
    for(uint32_t x = 0; x < SCREEN_WIDTH; x++) {
      const uint32_t xr = SCREEN_WIDTH - 1 - x;
      dst[x] = (line[xr >> 3] >> (xr & 7)) & 1u;
    }
  }
}

uint8_t *lcd_line_addr(int row) {
  if(row < 0 || row >= SCREEN_HEIGHT) return NULL;
  lcd_buffer[52 * row] = 1u;
  _lcd_dirty = true;
  return lcd_buffer + row * 52 + 2;
}

void LCD_write_line(uint8_t *line_buf) {
  // No widget to update — just clear the per-line dirty flag and keep the
  // global one set so the JNI side knows to re-read.
  if(line_buf) line_buf[0] = 0u;
  _lcd_dirty = true;
}

void lcd_clear_buf(void) {
  for(uint8_t row = 0; row < SCREEN_HEIGHT; row++) {
    uint8_t *line_buf = lcd_buffer + 52 * row;
    for(uint8_t c = 2; c < 52; c++) line_buf[c] = 255u;
    line_buf[1] = SCREEN_HEIGHT - row - 1;
    line_buf[0] = 1u;
  }
  _lcd_dirty = true;
}

void lcd_refresh(void) {
  for(uint8_t row = 0; row < SCREEN_HEIGHT; row++) {
    if(lcd_buffer[52 * row]) {
      LCD_write_line(&lcd_buffer[52 * row]);
    }
  }
}

void lcd_refresh_lines(uint8_t ln, uint8_t cnt) {
  if((uint16_t)ln + (uint16_t)cnt > SCREEN_HEIGHT) return;
  for(uint8_t row = ln; row < ln + cnt; row++) {
    LCD_write_line(&lcd_buffer[52 * row]);
  }
}

void bitblt24(uint32_t x, uint32_t dx, uint32_t y, uint32_t val, int blt_op, int fill) {
  if(dx < 1 || dx > 24) return;
  if(x >= SCREEN_WIDTH || x + dx > SCREEN_WIDTH) return;

  x = SCREEN_WIDTH - dx - x;
  const uint32_t byte_i = x >> 3;
  const uint32_t bit_off = x & 7u;
  const uint32_t lowmask = (1u << dx) - 1u;
  const uint32_t bytes_needed = (bit_off + dx + 7) / 8;

  uint32_t srcbits;
  if(fill == BLT_SET && blt_op != BLT_XOR) {
    srcbits = (blt_op == BLT_ANDN) ? lowmask << bit_off : 0u;
  } else {
    srcbits = (val & lowmask) << bit_off;
  }
  uint8_t srcbytes[4] = {
      (uint8_t)(srcbits >> 0),
      (uint8_t)(srcbits >> 8),
      (uint8_t)(srcbits >> 16),
      (uint8_t)(srcbits >> 24),
  };
  uint8_t *j = &lcd_buffer[y * (LCD_LINE_SIZE + 2) + byte_i + 2];
  switch(blt_op) {
    case BLT_OR:   for(uint32_t i = 0; i < bytes_needed; i++) j[i] |=  srcbytes[i]; break;
    case BLT_XOR:  for(uint32_t i = 0; i < bytes_needed; i++) j[i] ^=  srcbytes[i]; break;
    case BLT_ANDN: for(uint32_t i = 0; i < bytes_needed; i++) j[i] &= ~srcbytes[i]; break;
    default: return;
  }
  lcd_buffer[y * (LCD_LINE_SIZE + 2)] = 1u;
  _lcd_dirty = true;
}

void lcd_fill_rect(uint32_t x, uint32_t y, uint32_t dx, uint32_t dy, int val) {
  uint32_t endX = x + dx, endY = y + dy;
  if(endX > SCREEN_WIDTH || endY > SCREEN_HEIGHT) return;

  int blt_op = val ? BLT_OR : BLT_ANDN;
  for(uint32_t col = x; col < endX; col += 24) {
    uint32_t cols = (endX - col) < 24 ? (endX - col) : 24;
    for(uint32_t line = y; line < endY; line++) {
      bitblt24(col, cols, line, 0xFFFFFFu, blt_op, BLT_NONE);
    }
  }
}

void refresh_gui(void) {}
void _lcdRefresh(void)  { lcd_refresh(); }
void _lcdSBRefresh(void) { lcd_refresh(); }
void _lcdBandRefresh(uint32_t y, uint32_t dy) { (void)y; (void)dy; lcd_refresh(); }

// ---------------------------------------------------------------------------
// Power-off image
//
// On DMCP hardware the memory LCD keeps its last-drawn pixels when the device
// is powered off, and firmware paints a branded "off image" before cutting
// power (c47.c:928: draw_power_off_image). The GTK simulator doesn't emulate
// this; neither does our Android bridge by default. We provide a real
// implementation here so the UI layer can invoke it directly via JNI —
// program_main()'s OFF state machine is DMCP-only and never runs on Android,
// so nothing else in the engine calls these.
// ---------------------------------------------------------------------------

// Minimal 5x7 font for the fixed off-image string. Each glyph is 7 rows;
// each row byte packs 5 columns in bits 4..0 (bit 4 = leftmost pixel).
typedef struct { char c; uint8_t rows[7]; } off_glyph_t;

static const off_glyph_t OFF_FONT[] = {
  {' ', {0,    0,    0,    0,    0,    0,    0   }},
  {'S', {0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E}},
  {'w', {0,    0,    0x11, 0x11, 0x15, 0x1B, 0x11}},
  {'i', {0x04, 0,    0x0C, 0x04, 0x04, 0x04, 0x0E}},
  {'s', {0,    0,    0x0E, 0x10, 0x0E, 0x01, 0x1E}},
  {'M', {0x11, 0x1B, 0x15, 0x11, 0x11, 0x11, 0x11}},
  {'c', {0,    0,    0x0E, 0x11, 0x10, 0x11, 0x0E}},
  {'r', {0,    0,    0x16, 0x19, 0x10, 0x10, 0x10}},
  {'o', {0,    0,    0x0E, 0x11, 0x11, 0x11, 0x0E}},
  {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
  {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
  {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}},
  {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
  {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
};

static const uint8_t *off_glyph_rows(char c) {
  for(size_t i = 0; i < sizeof(OFF_FONT)/sizeof(OFF_FONT[0]); i++) {
    if(OFF_FONT[i].c == c) return OFF_FONT[i].rows;
  }
  return OFF_FONT[0].rows; // space
}

// Width in pixels of `s` at scale `sc`: 5 px per glyph, 1 px gap between.
static uint32_t off_text_width(const char *s, uint32_t sc) {
  uint32_t n = 0;
  for(const char *p = s; *p; p++) n++;
  if(n == 0) return 0;
  return n * 5u * sc + (n - 1u) * sc;
}

static void off_draw_text(const char *s, uint32_t x, uint32_t y, uint32_t sc) {
  for(const char *p = s; *p; p++) {
    const uint8_t *g = off_glyph_rows(*p);
    for(uint32_t row = 0; row < 7; row++) {
      uint8_t bits = g[row];
      for(uint32_t col = 0; col < 5; col++) {
        if(bits & (1u << (4u - col))) {
          lcd_fill_rect(x + col * sc, y + row * sc, sc, sc, 1);
        }
      }
    }
    x += 5u * sc + sc;
  }
}

void draw_power_off_image(int allow_errors) {
  (void)allow_errors;
  if(lcd_buffer == NULL) return;

  // Paint parchment background (cleared bits render as off-pixel color).
  lcd_fill_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0);

  // Decorative top + bottom rules.
  lcd_fill_rect(20, 18, SCREEN_WIDTH - 40, 2, 1);
  lcd_fill_rect(20, SCREEN_HEIGHT - 20, SCREEN_WIDTH - 40, 2, 1);

  // Title: "SwissMicros" at scale 2.
  {
    const char *t = "SwissMicros";
    uint32_t w = off_text_width(t, 2);
    off_draw_text(t, (SCREEN_WIDTH - w) / 2u, 36, 2);
  }
  // Model: "R47" big at scale 6.
  {
    const char *t = "R47";
    uint32_t w = off_text_width(t, 6);
    off_draw_text(t, (SCREEN_WIDTH - w) / 2u, 80, 6);
  }
  // Status: "OFF" at scale 3.
  {
    const char *t = "OFF";
    uint32_t w = off_text_width(t, 3);
    off_draw_text(t, (SCREEN_WIDTH - w) / 2u, 175, 3);
  }

  _lcd_dirty = true;
}

// DMCP firmware cycles between several off-image variants over long idle
// periods to avoid burn-in. We only have one image, so this is a no-op.
void reset_off_image_cycle(void) {}

// LCD panel power state. On hardware this gates the panel's power rail; on
// Android it's just a flag the UI layer can read back if it wants to dim
// the rendered output. Keeping the symbol defined keeps c47.c (which calls
// these unconditionally from program_main) link-safe.
static int _lcd_power_on = 1;
void LCD_power_off(int clear) { (void)clear; _lcd_power_on = 0; }
void LCD_power_on(void)       { _lcd_power_on = 1; }
int  c47_android_lcd_is_powered(void) { return _lcd_power_on; }
