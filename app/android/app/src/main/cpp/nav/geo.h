// geo.h - toa do: chieu phang cuc bo (du chinh xac trong 1 thanh pho), goc, khoang cach.
#pragma once
#include <math.h>
#include <stdint.h>

namespace nav {

static const double kDegE7 = 1e-7;
static const double kPi = 3.14159265358979323846;

struct LocalProj {                // x = Dong (m), y = Bac (m)
  double lat0 = 0, lon0 = 0, kx = 111320, ky = 110574;
  void init(double lat, double lon) { lat0 = lat; lon0 = lon; kx = 111320.0 * cos(lat * kPi / 180); ky = 110574.0; }
  void initE7(int32_t lat, int32_t lon) { init(lat * kDegE7, lon * kDegE7); }
  inline void toXY(int32_t latE7, int32_t lonE7, float& x, float& y) const {
    x = (float)((lonE7 * kDegE7 - lon0) * kx); y = (float)((latE7 * kDegE7 - lat0) * ky);
  }
  inline void toLL(float x, float y, int32_t& latE7, int32_t& lonE7) const {
    latE7 = (int32_t)llround((lat0 + y / ky) / kDegE7); lonE7 = (int32_t)llround((lon0 + x / kx) / kDegE7);
  }
};

// huong (0 = Bac, 90 = Dong) cua vec-to (dx Dong, dy Bac)
inline float bearingXY(float dx, float dy) { float b = (float)(atan2(dx, dy) * 180 / kPi); return b < 0 ? b + 360 : b; }
// chenh lech goc b - a trong (-180, 180]; > 0 = lech sang phai
inline float angDiff(float b, float a) { float d = fmodf(b - a + 540.f, 360.f) - 180.f; return d <= -180.f ? d + 360.f : d; }

inline float distE7(int32_t la1, int32_t lo1, int32_t la2, int32_t lo2) {
  double k = cos((la1 + la2) * 0.5 * kDegE7 * kPi / 180);
  double dx = (lo2 - lo1) * kDegE7 * 111320 * k, dy = (la2 - la1) * kDegE7 * 110574;
  return (float)sqrt(dx * dx + dy * dy);
}

// chieu diem P len doan AB (toa do phang): tra ve khoang cach, t in [0,1]
inline float projSeg(float px, float py, float ax, float ay, float bx, float by, float& t) {
  float dx = bx - ax, dy = by - ay, L = dx * dx + dy * dy;
  t = L > 1e-6f ? ((px - ax) * dx + (py - ay) * dy) / L : 0.f;
  if (t < 0) t = 0; else if (t > 1) t = 1;
  float qx = ax + t * dx - px, qy = ay + t * dy - py;
  return sqrtf(qx * qx + qy * qy);
}

}  // namespace nav
