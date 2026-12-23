#pragma once

#include <vector>

#include "AppManifest.h"

// Installed apps and what the user allowed them. Approvals live in
// /.crosspoint/app_grants.json, so they survive restarts.
namespace appstore {

enum class Grant { Ask, Allowed, Denied };

// Every valid app under /apps, by name. Folders with a broken app.json are logged and left out.
std::vector<AppManifest> scan();

// Ask until the user has answered for exactly what this manifest requests: an app whose
// app.json asks for more is asked about again.
Grant grantFor(const AppManifest& app);
bool setGrant(const AppManifest& app, bool allowed);

// Private data of an app, one JSON object.
std::string dataPath(const AppManifest& app);

}  // namespace appstore
