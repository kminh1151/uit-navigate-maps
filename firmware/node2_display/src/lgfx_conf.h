// Cau hinh LovyanGFX: ST7796S 480x320 SPI 40 MHz + XPT2046 (chung bus, 2,5 MHz)
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <algorithm>
#include "pins.h"

// XPT2046 voi cach tinh luc an chuan (z = Z1 + 4095 - Z2, nhu cac thu vien XPT2046 thong dung):
// cong thuc goc cua LovyanGFX lech theo vi tri -> co cho phai de rat manh. TOUCH_Z_MIN nho = nhay hon.
#ifndef TOUCH_Z_MIN
#define TOUCH_Z_MIN 220
#endif
class TouchXPT2046Nhe : public lgfx::Touch_XPT2046 {
 public:
  uint_fast8_t getTouchRaw(lgfx::touch_point_t* tp, uint_fast8_t count) override {
    if (!_inited || count == 0) return 0;
    tp->size = 0;
    uint8_t d[57];
    memset(d, 0, 8); d[0] = 0x91; d[2] = 0xB1; d[4] = 0xD1; d[6] = 0xC1;
    memcpy(&d[8], d, 8); memcpy(&d[16], d, 16); memcpy(&d[32], d, 24); d[56] = 0x80;
    lgfx::spi::beginTransaction(_cfg.spi_host, _cfg.freq, 0);
    lgfx::gpio_lo(_cfg.pin_cs); lgfx::spi::readBytes(_cfg.spi_host, d, 57); lgfx::gpio_hi(_cfg.pin_cs);
    lgfx::spi::endTransaction(_cfg.spi_host);
    int xt[7], yt[7], ix = 0, iy = 0, zn = 0; long zs = 0;
    for (int j = 0; j < 7; ++j) {
      const uint8_t* p = &d[j * 8];
      int y = (p[1] << 8 | p[2]) >> 3, z1 = (p[3] << 8 | p[4]) >> 3, x = (p[5] << 8 | p[6]) >> 3, z2 = (p[7] << 8 | p[8]) >> 3;
      int z = z1 + 4095 - z2;
      if (z < TOUCH_Z_MIN || z1 < 20) continue;
      zs += z; zn++;
      if (x > 64 && x < 4032) xt[ix++] = x;
      if (y > 64 && y < 4032) yt[iy++] = y;
    }
    if (zn < 3 || ix < 3 || iy < 3) return 0;
    std::sort(xt, xt + ix); std::sort(yt, yt + iy);
    tp->x = xt[ix >> 1]; tp->y = yt[iy >> 1];
    int sz = (int)(zs / zn) >> 4; tp->size = sz < 1 ? 1 : sz > 255 ? 255 : sz;
    return 1;
  }
};

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796 panel_;
  lgfx::Bus_SPI bus_;
  TouchXPT2046Nhe touch_;
 public:
  LGFX() {
    { auto c = bus_.config();
      c.spi_host = SPI2_HOST; c.spi_mode = 0;
      c.freq_write = 27000000;   // day dupont dai: 27 MHz cho on dinh (40 MHz de soc hinh)
      c.freq_read = 16000000; c.spi_3wire = false; c.use_lock = true; c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = PIN_LCD_SCK; c.pin_mosi = PIN_LCD_MOSI; c.pin_miso = PIN_LCD_MISO; c.pin_dc = PIN_LCD_DC;
      bus_.config(c); panel_.setBus(&bus_); }
    { auto c = panel_.config();
      c.pin_cs = PIN_LCD_CS; c.pin_rst = PIN_LCD_RST; c.pin_busy = -1;
      c.panel_width = 320; c.panel_height = 480; c.offset_x = 0; c.offset_y = 0; c.offset_rotation = 0;
      c.readable = false;        // khong noi SDO cua LCD
      c.invert = false; c.rgb_order = false; c.dlen_16bit = false; c.bus_shared = true;
      panel_.config(c); }
    { auto c = touch_.config();
      c.x_min = 0; c.x_max = 319; c.y_min = 0; c.y_max = 479;
      c.pin_int = -1;            // doc cam ung bang SPI (do ap luc), khong can day T_IRQ
      c.bus_shared = true; c.offset_rotation = 0;
      c.spi_host = SPI2_HOST; c.freq = 1000000;   // 1 MHz: day dupont dai, 2,5 MHz doc cam ung bi nhieu
      c.pin_sclk = PIN_LCD_SCK; c.pin_mosi = PIN_LCD_MOSI; c.pin_miso = PIN_LCD_MISO; c.pin_cs = PIN_TOUCH_CS;
      touch_.config(c); panel_.setTouch(&touch_); }
    setPanel(&panel_);
  }
};
