#pragma once

struct AppManifest;
class GfxRenderer;

namespace appicon {
constexpr int SIZE = 60;
// The app's icon (a BMP of up to 60x60) centred on cx, cy; its first letter when it has none.
void draw(const GfxRenderer& renderer, const AppManifest& app, int cx, int cy);
// Three bars, for the built-in Stats app.
void drawStats(const GfxRenderer& renderer, int cx, int cy);
}  // namespace appicon
