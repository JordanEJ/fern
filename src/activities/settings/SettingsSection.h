#pragma once

#include <I18n.h>

#include <cstddef>
#include <cstdint>

// Groups of settings. The first SETTINGS_ROW_COUNT are the rows of the Settings
// screen, in display order; Controls and Library open from System. End doubles
// as "no section" where one is optional.
enum class SettingsSection : uint8_t {
  Reader,
  Display,
  Network,
  Bluetooth,
  Apps,
  Device,
  General,
  Controls,
  Library,
  End
};

inline constexpr size_t SETTINGS_SECTION_COUNT = static_cast<size_t>(SettingsSection::End);
inline constexpr size_t SETTINGS_ROW_COUNT = static_cast<size_t>(SettingsSection::Controls);

inline constexpr StrId SETTINGS_SECTION_TITLES[SETTINGS_SECTION_COUNT] = {
    StrId::STR_FERN_READING, StrId::STR_CAT_DISPLAY,      StrId::STR_FERN_WIFI,
    StrId::STR_BT_PAGE_TURNER, StrId::STR_FERN_APPS,      StrId::STR_FERN_DEVICE,
    StrId::STR_SETTINGS_GENERAL, StrId::STR_FERN_CONTROLS, StrId::STR_LIBRARY,
};
