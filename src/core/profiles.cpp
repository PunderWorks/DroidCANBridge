// profiles.cpp -- see profiles.h.
#include "core/profiles.h"

#include <punder_can/serial_bridge.h>

namespace dcb {

namespace {
using punder_can::serial::kFormat8N1;

// Defaults, from each device's own documentation:
// - AstroPixelsPlus: its command serial (MARC_SERIAL2_BAUD_RATE) is 9600 8N1
//   by default; 2400 is a build option.
// - PSI Pro Connected: 2400 bps by default, to share the line with Teeces
//   lighting; 9600 is a sketch option (_9600BAUDSJEDI_). Commands end in \r,
//   e.g. "4T6|20\r". A PSI rebuilt for 9600 uses the Custom profile.
// - Pololu Maestro: 9600 8N1 is what Amidala's Maestro driver uses
//   (maestro::kDefaultBaud); the Maestro detects the baud rate itself.
// - HCR Vocalizer (embedded): Config.txt BaudRate=9600 on Serial1 by default,
//   as HCR's Arduino library assumes (HCR_BAUD_RATE).
//   Commands sit in <...> containers, e.g. "<SH1>"; queries such as "<QEH>"
//   answer "<QEH,12>", which the bridge carries back to the host. A Vocalizer
//   set to another BaudRate uses the Custom profile.
const Profile kProfiles[] = {
    {ProfileId::kCustom, "custom", "Custom", 9600, kFormat8N1},
    {ProfileId::kAstroPixels, "astropixels", "AstroPixels", 9600, kFormat8N1},
    {ProfileId::kPsiPro, "psipro", "PSI Pro", 2400, kFormat8N1},
    {ProfileId::kMaestro, "maestro", "Pololu Maestro", 9600, kFormat8N1},
    {ProfileId::kHcr, "hcr", "HCR Vocalizer", 9600, kFormat8N1},
};
constexpr uint8_t kCount = sizeof(kProfiles) / sizeof(kProfiles[0]);
}  // namespace

const Profile *findProfile(uint8_t id) {
  for (const Profile &p : kProfiles) {
    if ((uint8_t)p.id == id) return &p;
  }
  return nullptr;
}

uint8_t profileCount() { return kCount; }

const Profile &profileAt(uint8_t i) { return kProfiles[i < kCount ? i : 0]; }

}  // namespace dcb
