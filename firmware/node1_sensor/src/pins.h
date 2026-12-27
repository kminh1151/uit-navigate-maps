// Gan chan NODE 1 - ESP32-C3 SuperMini (v6). Tranh GPIO2/8/9 (chan strapping) cho tin hieu vao.
#pragma once
#define PIN_VSEN      0    // ADC1_CH0: ap 12 V (sau diode) qua cau chia 100k / 10k (14,4 V -> 1,31 V) + tu 100 nF xuong GND
#define PIN_BUZZER    3    // coi du phong 5 V qua 2N2222A (dien tro de 1k)
#define PIN_CAN_TX    4    // -> SN65HVD230 CTX
#define PIN_CAN_RX    5    // <- SN65HVD230 CRX
#define PIN_IMU_SDA   6    // I2C -> GY-521 SDA
#define PIN_IMU_SCL   7    // I2C -> GY-521 SCL
#define PIN_LED       8    // SuperMini: LED xanh (muc thap = sang); DevKitM-1: LED RGB WS2812 (build -e node1_devkitm)
// GPIO9 = nut BOOT tren mach; GPIO20/21 = UART0 (khong dung, log qua USB-CDC)
