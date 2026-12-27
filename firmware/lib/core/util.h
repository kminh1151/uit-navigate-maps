#pragma once
#include <stdint.h>
namespace sm {
// Ngay gio dan su tu epoch (khong can thu vien thoi gian - chay duoc tren STM32 va may tinh)
void civilFromEpoch(uint32_t e, uint8_t& hh, uint8_t& mm, uint8_t& d, uint8_t& mo, uint16_t& y, uint8_t& wd);
}
