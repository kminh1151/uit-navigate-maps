#include "util.h"
namespace sm {
void civilFromEpoch(uint32_t e, uint8_t& hh, uint8_t& mm, uint8_t& d, uint8_t& mo, uint16_t& y, uint8_t& wd) {
  uint32_t days = e / 86400, sec = e % 86400;
  hh = sec / 3600; mm = (sec % 3600) / 60; wd = (days + 4) % 7;   // 1/1/1970 la thu Nam
  int32_t z = (int32_t)days + 719468, era = z / 146097; uint32_t doe = (uint32_t)(z - era * 146097);   // Howard Hinnant
  uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int32_t yy = (int32_t)yoe + era * 400; uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  uint32_t mp = (5 * doy + 2) / 153; d = doy - (153 * mp + 2) / 5 + 1; mo = mp < 10 ? mp + 3 : mp - 9;
  y = yy + (mo <= 2);
}
}
