#pragma once
#include <stdint.h>

namespace sunrail {
// Victron BlueSolar HEX rev 18, pp. 4–14 and 19. This is read policy only.
// Never infer permission to write from a product family, version or capability.
struct VePolling {
  uint16_t pid, firmware;
  bool haveCaps;
  uint32_t caps;

  uint16_t version() const {
    // Ping includes the image type. RC numbers also occupy bits 12–13.
    if ((firmware & 0xc000) == 0xc000) return firmware & 0x0fff;
    return (firmware & 0xc000) == 0x4000 ? firmware & 0x3fff : 0;
  }
  bool rs() const { return pid==0xA110 || pid==0xA111; }
  bool smart() const {
    return (pid>=0xA050 && pid<=0xA065) || (pid>=0xA068 && pid<=0xA06E) ||
           (pid>=0xA073 && pid<=0xA075) || pid==0xA07E ||
           (pid>=0xA102 && pid<=0xA10E) || (pid>=0xA114 && pid<=0xA116);
  }
  bool smallPanel() const {
    return pid==0x0300 || pid==0xA042 || pid==0xA043 || pid==0xA04C ||
           (pid>=0xA053 && pid<=0xA055) || pid==0xA05F || pid==0xA060 ||
           pid==0xA066 || pid==0xA067 || pid==0xA074 || pid==0xA075 ||
           (pid>=0xA079 && pid<=0xA07D);
  }
  bool has(unsigned bit) const { return !haveCaps || (caps & (1UL<<bit)); }
  bool history() const { return pid && pid!=0x0300 && has(2); }
  uint16_t physical(uint16_t id) const {
    if (rs() && id==0xEDD5) return 0xED8D;
    if (rs() && id==0xEDD7) return 0xED8F;
    return id;
  }
  bool allows(uint16_t id) const {
    const auto v=version();
    if (id>=0x104F && id<=0x106E) return history() && v>=0x0116;
    switch (id) {
    case 0x0205: return smart() && v>=0x0129 && v<=0x0143;
    case 0x0207: return (smart() || rs()) && v>=0x0144;
    case 0xEDFC: return v && v<0x0142;
    case 0xEDBD: return pid && !smallPanel() && has(13);
    case 0xEDDD: case 0xEDDC: case 0xEDD3: case 0xEDD2:
    case 0xEDD1: case 0xEDD0: return history();
    case 0xEDCD: return history() && v>=0x0116;
    case 0xEDEA: return v>=0x0112;
    case 0x0140: case 0xEDDF: case 0xEDB8: return v>=0x0116;
    case 0xEDFD: return v>=0x0116 && has(6);
    case 0xEDF4: return v>=0x0116 && (has(5) || has(6));
    case 0xEDE8: return v>=0x0117 && has(14);
    case 0xEDEC: case 0xEDE6: case 0xEDE0: return v>=0x0130;
    case 0xEDFE: return v>=0x0142 && has(4);
    case 0xEDE5: case 0xEDE4: case 0xEDE3: return v>=0x0142 && has(6);
    case 0xEDCA:
      // Rev 18 lists this from 1.42. A056 app 1.74 returned Unknown ID
      // in the field. Do not extrapolate to other models or releases.
      return v>=0x0142 && pid && !(pid==0xA056 && firmware==0x4174);
    case 0xEDB3: case 0xEDE7: case 0xED2E: return v>=0x0142;
    default: return true;
    }
  }
};
} // namespace sunrail
