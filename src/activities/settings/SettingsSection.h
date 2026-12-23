#pragma once

#include <I18n.h>

#include <cstddef>
#include <cstdint>

// The first SETTINGS_ROW_COUNT are the rows of the Settings screen, in display order.
enum class SettingsSection : uint8_t {
  Network,
  Bluetooth,
  Reader,
  Display,
  Sleep,
  Controls,
  Library,
  Apps,
  General,
  LibraryOptions,  // opens from Library
  End  // no section
};

inline constexpr size_t SETTINGS_SECTION_COUNT = static_cast<size_t>(SettingsSection::End);
inline constexpr size_t SETTINGS_ROW_COUNT = static_cast<size_t>(SettingsSection::LibraryOptions);

inline constexpr StrId SETTINGS_SECTION_TITLES[SETTINGS_SECTION_COUNT] = {
    StrId::STR_FERN_WIFI,  StrId::STR_BT_PAGE_TURNER, StrId::STR_FERN_READING,
    StrId::STR_CAT_DISPLAY, StrId::STR_FERN_SLEEP,    StrId::STR_FERN_CONTROLS,
    StrId::STR_FERN_FILES, StrId::STR_FERN_APPS,      StrId::STR_SETTINGS_GENERAL,
    StrId::STR_FERN_MORE_OPTIONS,
};
