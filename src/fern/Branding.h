#pragma once

// The one place that names the OS. After changing it run
//   python3 scripts/fern_assets.py
// to redraw the launcher wordmark and the logo page. Storage paths, settings keys, the app format
// and the Lua API never contain the name, so renaming breaks nothing.
#define OS_NAME "Fern"
#define OS_VERSION "0.1"
// Lower-case on the launcher, as designed.
#define OS_WORDMARK "fern"
// The web address, "<this>.local". Lower-case letters, digits and hyphens only.
#define OS_HOSTNAME "fern"
