#pragma once
#include <stdint.h>
namespace ui {
struct Glyph { uint32_t cp; uint32_t off; uint8_t w, h; int8_t x, y; uint8_t adv; };   // bitmap 4-bit, 2 diem / byte
struct Font { uint8_t height, ascent; uint16_t n; const Glyph* g; const uint8_t* bits; };
}
