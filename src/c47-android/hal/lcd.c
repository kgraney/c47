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
