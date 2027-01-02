// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The one helper every Xenon engine switch uses (B6-D8, A5/A6): the new tab
// page's Google/Bing switch, the Settings search engine segment and the
// command palette's "Search with ... instead".

#ifndef CHROME_BROWSER_EG_SEARCH_EG_SEARCH_DEFAULT_H_
#define CHROME_BROWSER_EG_SEARCH_EG_SEARCH_DEFAULT_H_

#include <string_view>

class Profile;

namespace eg::search {

// Makes `engine_id` ("google", "bing" or "duckduckgo") the profile's default
// search engine, as a user choice (recorded like a pick in Settings). Does
// nothing for an unknown id, or while policy or an extension controls the
// default. An incognito profile changes its original profile's default.
void SetDefaultEngine(Profile* profile, std::string_view engine_id);

}  // namespace eg::search

#endif  // CHROME_BROWSER_EG_SEARCH_EG_SEARCH_DEFAULT_H_
