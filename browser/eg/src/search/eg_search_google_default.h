// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Google is Xenon's default search engine (B6-D12, R4). New profiles and
// profiles that never set an engine follow the prepopulated fallback, which
// search/google-default.patch makes Google. A profile whose stored default is
// still Helium's prepopulated DuckDuckGo, and that never recorded a choice,
// moves to Google once (eg.search.google_default_done); the user can change it
// back at any time. Depends only on //components, so
// //chrome/browser/search_engines (TemplateURLServiceFactory) can call it
// without a dependency cycle.

#ifndef CHROME_BROWSER_EG_SEARCH_EG_SEARCH_GOOGLE_DEFAULT_H_
#define CHROME_BROWSER_EG_SEARCH_EG_SEARCH_GOOGLE_DEFAULT_H_

#include <optional>
#include <string_view>

class PrefService;
class TemplateURLService;

namespace eg::search {

// Prepopulated engine ids in Chromium 159's
// third_party/search_engines_data/resources/definitions/prepopulated_engines.json
// (Google keeps id 1 after Helium renames it to break_stuff_google).
inline constexpr int kGooglePrepopulateId = 1;
inline constexpr int kBingPrepopulateId = 3;
inline constexpr int kDuckDuckGoPrepopulateId = 92;

// "google", "bing" or "duckduckgo" -> its prepopulated id; anything else ->
// nullopt.
std::optional<int> PrepopulateIdForEngine(std::string_view engine_id);

// True when a profile's default should move to Google: the current default is
// the prepopulated DuckDuckGo, and neither half of 159's choice record
// (`user_chose`: default_search_provider.choice_screen_completion_timestamp;
// `choice_screen_done`: ..._completion_version) is set. In Xenon a pick in
// Settings writes that record too (Helium forces the Waffle program, whose
// selection_from_settings_counts_as_choice_screen_choice is true), so a set
// record means the user chose.
bool ShouldSwitchToGoogle(int current_prepopulate_id,
                          bool user_chose,
                          bool choice_screen_done);

// Runs the one-time move for one profile once `service` has loaded (now if it
// already has). Does nothing after eg.search.google_default_done is true, or
// while policy or an extension controls the default. Called from
// TemplateURLServiceFactory when it builds a profile's service.
void MaybeMakeGoogleDefault(TemplateURLService* service,
                            PrefService* profile_prefs);

}  // namespace eg::search

#endif  // CHROME_BROWSER_EG_SEARCH_EG_SEARCH_GOOGLE_DEFAULT_H_
