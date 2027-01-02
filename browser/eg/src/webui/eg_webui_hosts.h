// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Host names of every Xenon chrome:// page (docs/architecture.md section
// 5.1). One list, so a route is named once and every page, test and link
// uses the same string (rule R2).

#ifndef CHROME_BROWSER_EG_WEBUI_EG_WEBUI_HOSTS_H_
#define CHROME_BROWSER_EG_WEBUI_EG_WEBUI_HOSTS_H_

namespace eg::webui {

inline constexpr char kProfilesHost[] = "eg-profiles";
inline constexpr char kMemoryHost[] = "eg-memory";
inline constexpr char kShieldsHost[] = "eg-shields";
inline constexpr char kWelcomeHost[] = "eg-welcome";
inline constexpr char kAccountHost[] = "eg-account";
// Build 6 (L2): the Xenon new tab page, chrome://eg-newtab/.
inline constexpr char kNewTabHost[] = "eg-newtab";

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_EG_WEBUI_HOSTS_H_
