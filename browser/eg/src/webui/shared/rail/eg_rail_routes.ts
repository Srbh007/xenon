// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The side rail's items: the routes of chrome/browser/eg/ui/eg_routes.cc that
// have in_menu = true, in the same order, with the same id, url, label and
// icon (architecture 5.1, R2). tests/scripts/eg-routes-sync.Tests.ps1 fails
// when this list and eg_routes.cc differ, so edit both together.

// Icon names of the prototype's line icon set.
export type RailIcon = 'home'|'users'|'chip'|'shield'|'key'|'puzzle'|'sliders';

export interface RailRoute {
  id: string;
  url: string;
  label: string;
  icon: RailIcon;
}

// One route per line; the sync test reads these lines.
// clang-format off
export const RAIL_ROUTES: readonly RailRoute[] = [
  {id: 'newtab', url: 'chrome://newtab', label: 'Home', icon: 'home'},
  {id: 'profiles', url: 'chrome://eg-profiles', label: 'Profiles', icon: 'users'},
  {id: 'memory', url: 'chrome://eg-memory', label: 'Memory', icon: 'chip'},
  {id: 'shields', url: 'chrome://eg-shields', label: 'Shields', icon: 'shield'},
  {id: 'passwords', url: 'chrome://password-manager', label: 'Passwords', icon: 'key'},
  {id: 'extensions', url: 'chrome://extensions', label: 'Extensions', icon: 'puzzle'},
  {id: 'settings', url: 'chrome://settings', label: 'Settings', icon: 'sliders'},
];
// clang-format on

// SVG path data (24 x 24 view box, stroked) of the approved prototype's icons.
export const RAIL_ICON_PATHS: Readonly<Record<RailIcon, string>> = {
  home: 'M3 11l9-7 9 7M5 10v10h14V10',
  users: 'M16 19v-1a4 4 0 0 0-4-4H6a4 4 0 0 0-4 4v1M9 10a3.5 3.5 0 1 0 0-7 ' +
      '3.5 3.5 0 0 0 0 7M22 19v-1a4 4 0 0 0-3-3.9M16 3.1a3.5 3.5 0 0 1 0 6.8',
  chip: 'M6 6h12v12H6zM9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 ' +
      '15h4',
  shield: 'M12 3l8 3v6c0 5-3.5 8-8 9-4.5-1-8-4-8-9V6z',
  key: 'M21 2l-2 2m-7.6 7.6a5.5 5.5 0 1 1-7.78 7.78 5.5 5.5 0 0 1 ' +
      '7.78-7.78zm0 0L15.5 7.5m0 0l3 3L22 7l-3-3m-3.5 3.5L19 4',
  puzzle: 'M19.5 11H18V7a2 2 0 0 0-2-2h-4V3.5a2.5 2.5 0 0 0-5 0V5H3a1 1 0 ' +
      '0 0-1 1v3.8h1.5a2.7 2.7 0 0 1 0 5.4H2V19a1 1 0 0 0 1 1h3.8v-1.5a2.7 ' +
      '2.7 0 0 1 5.4 0V20H16a2 2 0 0 0 2-2v-4h1.5a2.5 2.5 0 0 0 0-5z',
  sliders: 'M4 21v-7M4 10V3M12 21v-9M12 8V3M20 21v-5M20 12V3M1 14h6M9 8h6M17 ' +
      '16h6',
};
