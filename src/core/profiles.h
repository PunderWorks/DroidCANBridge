// profiles.h
// What the bridge is connected to. A profile is a preset and an identity:
// it gives the device UART's starting baud rate and format, and names the
// device so a person reading logs (or Amidala) knows what is on this bridge.
// The bridge never interprets the device's bytes, whatever the profile.
#pragma once

#include <stdint.h>

namespace dcb {

// Stored in the settings page: values never change once shipped. Add new
// profiles at the end.
enum class ProfileId : uint8_t {
  kCustom = 0,       // baud and format set by the builder
  kAstroPixels = 1,  // AstroPixels / AstroPixelsPlus dome lighting
  kPsiPro = 2,       // PSI Pro Connected (Processor State Indicator)
  kMaestro = 3,      // Pololu Maestro servo controller
};

struct Profile {
  ProfileId id;
  const char *key;    // short machine name, e.g. "astropixels"
  const char *name;   // display name, e.g. "AstroPixels"
  uint32_t baud;      // default baud rate
  uint8_t format;     // default punder_can::serial::kFormat*
};

// The profile with this id, or nullptr for an unknown one.
const Profile *findProfile(uint8_t id);
uint8_t profileCount();
const Profile &profileAt(uint8_t i);

}  // namespace dcb
