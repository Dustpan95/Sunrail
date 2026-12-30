#pragma once
// Versioned, 12-byte OTA IDs, including a distinct target for each ESP32 build.
#if defined(ARDUINO_ARCH_ESP32) && ((defined(SUNRAIL_VICTRON) + defined(SUNRAIL_FULL) + defined(SUNRAIL_HELTEC)) != 1)
#error "Select exactly one Sunrail PlatformIO environment."
#endif
#if defined(ARDUINO_ARCH_ESP32) && defined(SUNRAIL_HELTEC) && (!defined(CONFIG_IDF_TARGET_ESP32S3) || !defined(SUNRAIL_WIRED))
#error "The Heltec V3 environment requires a wired ESP32-S3."
#endif
#if defined(ARDUINO_ARCH_ESP32) && !defined(SUNRAIL_HELTEC) && !defined(CONFIG_IDF_TARGET_ESP32)
#error "WROOM profiles require the original ESP32."
#endif
namespace sunrail {
constexpr char Version[] = "0.8.0-rc1";
#if defined(SUNRAIL_HELTEC)
constexpr char Profile[] = "heltec-v3";
constexpr char Target[] = "SR-HTV3RW-1!";
constexpr unsigned SlotSize = 0x330000, ChipId = 9;
#elif defined(SUNRAIL_VICTRON)
constexpr char Profile[] = "esp32-wroom-victron";
constexpr char Target[] = "SR-VEONLY-1!";
constexpr unsigned SlotSize = 0x140000, ChipId = 0;
#else
constexpr char Profile[] = "esp32-wroom-full";
constexpr char Target[] = "SR-WRFULL-1!";
constexpr unsigned SlotSize = 0x140000, ChipId = 0;
#endif
static_assert(sizeof(Target) == 13, "The on-wire target has 12 bytes.");
}
