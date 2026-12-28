#pragma once
#include "Protocol.h"
// Decimal scale is a divisor. Negative scale means signed 16-bit.
// Order of the first ten entries sets the fast poll cycle.
struct Reg {
  uint16_t id;
  const char *key;
  int scale;
  int width;
};
static constexpr Reg regs[] = {{0xEDBB, "pv_v", 100, 2},
                               {0xEDBC, "pv_w", 100, 4},
                               {0xEDBD, "pv_a", 10, 2},
                               {0xEDD5, "out_v", 100, 2},
                               {0xEDD7, "out_a", 10, 2},
                               {0x0201, "stage", 1, 1},
                               {0xEDDA, "error", 1, 1},
                               {0xEDB3, "tracker", 1, 1},
                               {0xEDDB, "temp_c", -100, 2},
                               {0x0207, "off_mask", 1, 4},
                               {0x0140, "capabilities", 1, 4},
                               {0xEDD3, "today_kwh", 100, 2},
                               {0xEDD2, "peak_w", 1, 2},
                               {0xEDD1, "yesterday_kwh", 100, 2},
                               {0xEDD0, "yesterday_peak_w", 1, 2},
                               {0xEDDD, "system_kwh", 100, 4},
                               {0xEDDC, "user_kwh", 100, 4},
                               {0xEDD4, "state_mask", 1, 1},
                               {0xEDEC, "battery_temp_c", 100, 2},
                               {0x0200, "mode", 1, 1},
                               {0x0205, "legacy_off", 1, 1},
                               {0xEDDF, "rated_a", 10, 2},
                               {0xEDB8, "max_pv_v", 100, 2},
                               {0xEDCD, "history_version", 1, 1},
                               {0xEDFB, "absorb_h", 100, 2},
                               {0xEDF7, "absorb_v", 100, 2},
                               {0xEDF6, "float_v", 100, 2},
                               {0xEDF0, "limit_a", 10, 2},
                               {0xEDF1, "battery_type", 1, 1},
                               {0xEDFE, "adaptive", 1, 1},
                               {0xEDEF, "system_v", 1, 1},
                               {0xEDE7, "tail_a", 10, 2},
                               {0xED2E, "rebulk_v", 100, 2},
                               {0xEDE0, "cold_cutoff_c", -100, 2},
                               {0xEDF4, "equalize_v", 100, 2},
                               {0xEDFD, "equalize_days", 1, 1},
                               {0xEDF2, "comp_mv_k", -100, 2},
                               {0xEDE6, "cold_limit_a", 10, 2},
                               {0xEDE8, "external_bms", 1, 1},
                               {0xEDEA, "configured_v", 1, 1},
                               {0xEDE5, "equalize_stop", 1, 1},
                               {0xEDE4, "equalize_pct", 1, 1},
                               {0xEDE3, "equalize_h", 100, 2},
                               {0xEDCA, "wire_comp_v", 100, 2},
                               {0x0202, "remote_mask", 1, 4},
                               {0xEDFC, "bulk_limit_h", 100, 2}};
constexpr int NR = sizeof regs / sizeof *regs, FAST = 10;
inline bool decodeReg(const Reg &r, const uint8_t *p, int n, double &result) {
  if (n != r.width && !(n == 4 && (r.id == 0xEDD3 || r.id == 0xEDD1)))
    return false;
  uint32_t raw = n == 4 ? wire::u32(p) : n == 2 ? wire::le(p) : p[0];
  if ((r.id == 0xeDec || r.id == 0xede6) && raw == 65535)
    return false;
  result =
      r.scale < 0 ? double(int16_t(raw)) / (-r.scale) : double(raw) / r.scale;
  if (r.id == 0xeDec)
    result -= 273.15;
  return true;
}
