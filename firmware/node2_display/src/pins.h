// Gan chan NODE 2 - ESP32-S3-DevKitC-1 N16R8 (v6).
// KHONG dung: GPIO26-32 (flash), 33-37 (PSRAM octal), 19/20 (USB), 0/3/45/46 (strapping), 43/44 (UART0 log).
#pragma once
// Man 4" ST7796S + cam ung XPT2046: chung bus SPI2 (FSPI)
#define PIN_LCD_SCK    12   // -> SCK  va T_CLK
#define PIN_LCD_MOSI   11   // -> SDI(MOSI) va T_DIN
#define PIN_LCD_MISO   13   // <- T_DO  (KHONG noi SDO(MISO) cua LCD: chan do khong tha noi, lam hong doc cam ung)
#define PIN_LCD_CS     10   // -> CS
#define PIN_LCD_DC      9   // -> DC/RS
#define PIN_LCD_RST    14   // -> RESET
#define PIN_LCD_BL     21   // -> LED (den nen, PWM 5 kHz)
#define PIN_TOUCH_CS    1   // -> T_CS
#define PIN_TOUCH_IRQ   2   // <- T_IRQ (muc thap khi cham)
// The nho tren chinh module man hinh (SD_CS/SD_MOSI/SD_MISO/SD_SCK): bus SPI rieng (SPI3) de doc ban do nhanh
#define PIN_SD_SCK     39
#define PIN_SD_MOSI    40
#define PIN_SD_MISO    41
#define PIN_SD_CS      42
// GPS ATGM336H (UART1)
#define PIN_GPS_RX     18   // <- TX cua GPS
#define PIN_GPS_TX     17   // -> RX cua GPS
// CAN (TWAI) -> SN65HVD230
#define PIN_CAN_TX      5   // -> CTX
#define PIN_CAN_RX      6   // <- CRX
// Khac
#define PIN_LDR         4   // ADC1_CH3: quang tro GL5528 tu 3V3 xuong chan nay + 10k xuong GND (sang -> ap cao)
#define PIN_BUZZER      7   // coi chu dong 5 V qua 2N2222A (dien tro de 1k)
