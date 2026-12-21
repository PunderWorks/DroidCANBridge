// profiles.h
// What the bridge is connected to. A profile is a preset and an identity:
// it gives the device UART's starting baud rate and format, and names the
// device so a person reading logs (or Amidala) knows what is on this bridge.
// The bridge never interprets the device's bytes, whatever the profile.
#pragma once

#include <stdint.h>

#include <punder_can/serial_bridge.h>

namespace dcb {

// Stored in the settings page and reported by GetPortInfo: the numbers are
// PunderCAN's (punderworks.serial.GetPortInfo PROFILE_*) and never change.
enum class ProfileId : uint8_t {
  kCustom = punder_can::serial::kProfileCustom,            // baud and format set by the builder
  kAstroPixels = punder_can::serial::kProfileAstroPixels,  // AstroPixels / AstroPixelsPlus dome lighting
  kPsiPro = punder_can::serial::kProfilePsiPro,            // PSI Pro Connected (Processor State Indicator)
  kMaestro = punder_can::serial::kProfileMaestro,          // Pololu Maestro servo controller
  kHcr = punder_can::serial::kProfileHcr,                  // Human Cyborg Relations (HCR) Vocalizer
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
