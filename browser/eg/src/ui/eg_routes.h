// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon routes: every Xenon page with its address, title, menu label and icon.
// Purpose: one table (architecture 5.1, the ROUTES object of the approved
// prototype) that the Xenon menu bar, the side rail and the tab titles read,
// so a page is added or renamed in one place.

#ifndef CHROME_BROWSER_EG_UI_EG_ROUTES_H_
#define CHROME_BROWSER_EG_UI_EG_ROUTES_H_

#include <string_view>

#include "base/containers/span.h"

namespace eg {

struct Route {
  // Stable id, also the last part of the address shown to the user
  // (xenon://<id>, architecture 5.1).
  std::string_view id;
  // The WebUI URL the page is served from today.
  std::string_view url;
  // Tab and window title.
  std::string_view title;
  // Short label in the Xenon menu bar and the side rail.
  std::string_view label;
  // Icon name from the prototype icon set (users, home, chip, shield, key,
  // puzzle, sliders); the menu maps it to a vector icon.
  std::string_view icon;
  // Shown in the Xenon menu bar.
  bool in_menu;
};

// All routes in menu order.
base::span<const Route> GetRoutes();

// The route with `id`, or nullptr.
const Route* FindRoute(std::string_view id);

}  // namespace eg

#endif  // CHROME_BROWSER_EG_UI_EG_ROUTES_H_
