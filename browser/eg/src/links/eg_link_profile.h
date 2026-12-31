// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) link rules, browser side (P2-09): reads Local State
// eg.link_rules and finds the profile a link belongs to. Used by
// GetStartupProfilePath() for links passed on the command line (cold start
// and the process-singleton path) and by the "Open link as" context menu.

#ifndef CHROME_BROWSER_EG_LINKS_EG_LINK_PROFILE_H_
#define CHROME_BROWSER_EG_LINKS_EG_LINK_PROFILE_H_

#include <string>

#include "base/files/file_path.h"

class GURL;

namespace base {
class CommandLine;
}  // namespace base

namespace eg::links {

// Returns the first http or https URL among the loose arguments of
// `command_line` (how Windows hands a link to the default browser), or an
// empty GURL.
GURL GetFirstWebUrl(const base::CommandLine& command_line);

// Returns the eg_profile_id of the most specific enabled rule for `url`, or
// an empty string. Reads Local State; empty when it isn't ready.
std::string GetLinkRuleProfileId(const GURL& url);

// Returns the folder of the profile with `eg_profile_id` if it can be opened
// now (exists, not locked, not hidden, not being deleted), else empty.
base::FilePath GetOpenableProfilePath(const std::string& eg_profile_id);

// Both of the above for the first web URL on `command_line`: the profile
// folder a rule sends the link to, or empty (then the caller keeps the
// last-used profile, as Chromium does).
base::FilePath GetLinkRuleProfilePath(const base::CommandLine& command_line);

}  // namespace eg::links

#endif  // CHROME_BROWSER_EG_LINKS_EG_LINK_PROFILE_H_
