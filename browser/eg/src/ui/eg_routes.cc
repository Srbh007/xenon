// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/ui/eg_routes.h"

#include <algorithm>
#include <array>

namespace eg {

namespace {

// Why here and in architecture 5.1 only: R2, names are a contract. Keep the
// two in the same order; the titles are the ones the owner approved.
constexpr auto kRoutes = std::to_array<Route>({
    {"picker", "chrome://profile-picker", "Choose a profile", "Profiles",
     "users", false},
    {"newtab", "chrome://newtab", "New tab", "Home", "home", true},
    {"profiles", "chrome://eg-profiles", "Profiles", "Profiles", "users",
     true},
    {"memory", "chrome://eg-memory", "Memory", "Memory", "chip", true},
    {"shields", "chrome://eg-shields", "Shields", "Shields", "shield", true},
    {"passwords", "chrome://password-manager", "Passwords", "Passwords", "key",
     true},
    {"extensions", "chrome://extensions", "Extensions", "Extensions",
     "puzzle", true},
    {"settings", "chrome://settings", "Settings", "Settings", "sliders", true},
    {"welcome", "chrome://eg-welcome", "Welcome to Xenon", "Welcome", "home",
     false},
    {"account", "chrome://eg-account", "Xenon account", "Account", "users",
     false},
});

}  // namespace

base::span<const Route> GetRoutes() {
  return kRoutes;
}

const Route* FindRoute(std::string_view id) {
  auto it = std::ranges::find(kRoutes, id, &Route::id);
  return it == kRoutes.end() ? nullptr : &*it;
}

}  // namespace eg
