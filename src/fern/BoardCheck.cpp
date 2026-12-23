// Keeps the simulator honest: scripts/sim_a4_profile.py copies these numbers.
#include <BoardConfig.h>

#if FREEINK_DEVICE_EEGO_A4
namespace {
constexpr auto& A4 = BoardConfig::EEGO_A4;
static_assert(A4.viewableInsets.top == 24, "A4 inset top");
static_assert(A4.viewableInsets.right == 8, "A4 inset right");
static_assert(A4.viewableInsets.bottom == 16, "A4 inset bottom");
static_assert(A4.viewableInsets.left == 8, "A4 inset left");
static_assert(A4.headerOffsetY == 6, "A4 header offset");
static_assert(A4.cornerRadius == 24, "A4 corner radius");
static_assert(A4.bottomCornerRadius == 40, "A4 bottom corner radius");
static_assert(A4.statusBarOffsetY == 6, "A4 status bar offset");
static_assert(A4.tabBarOffsetY == 8, "A4 tab bar offset");
static_assert(A4.tabBarHeightPct == 80, "A4 tab bar height");
static_assert(A4.tabBarWidthPct == 80, "A4 tab bar width");
}  // namespace
#endif
