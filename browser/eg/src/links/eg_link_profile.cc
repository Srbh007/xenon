// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/links/eg_link_profile.h"

#include "base/command_line.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/links/eg_link_rules.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/profiles/nuke_profile_directory_utils.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace eg::links {

GURL GetFirstWebUrl(const base::CommandLine& command_line) {
  for (const base::CommandLine::StringType& arg : command_line.GetArgs()) {
    // Why FilePath: it turns the native (wide on Windows) string into UTF-8
    // the same way on every platform.
    GURL url(base::FilePath(arg).AsUTF8Unsafe());
    if (url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
      return url;
    }
  }
  return GURL();
}

std::string GetLinkRuleProfileId(const GURL& url) {
  PrefService* local_state = g_browser_process->local_state();
  if (!local_state || !url.is_valid()) {
    return std::string();
  }
  return FindProfileIdForUrl(
      ParseLinkRules(local_state->GetList(eg::pref_names::kLinkRules)), url);
}

base::FilePath GetOpenableProfilePath(const std::string& eg_profile_id) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager || eg_profile_id.empty()) {
    return base::FilePath();
  }
  for (ProfileAttributesEntry* entry :
       profile_manager->GetProfileAttributesStorage()
           .GetAllProfilesAttributes()) {
    if (entry->GetEgProfileId() != eg_profile_id) {
      continue;
    }
    // Why: a locked, hidden or deleted profile can't take the link; the
    // caller then falls back to the last-used profile instead of the picker.
    if (entry->IsSigninRequired() || entry->IsOmitted() ||
        IsProfileDirectoryMarkedForDeletion(entry->GetPath())) {
      return base::FilePath();
    }
    return entry->GetPath();
  }
  return base::FilePath();
}

base::FilePath GetLinkRuleProfilePath(const base::CommandLine& command_line) {
  GURL url = GetFirstWebUrl(command_line);
  if (!url.is_valid()) {
    return base::FilePath();
  }
  return GetOpenableProfilePath(GetLinkRuleProfileId(url));
}

}  // namespace eg::links
