// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profile_id/eg_profile_id_restore.h"

#include <optional>
#include <utility>

#include "base/uuid.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace eg {

namespace {

// eg.link_rules entry key naming the profile (eg_link_rules.h
// kRuleProfileIdKey; that target is private to links/).
constexpr char kRuleProfileIdKey[] = "eg_profile_id";
// eg.profiles meta key (architecture 4.1 EgProfileMeta).
constexpr char kLockWithHelloKey[] = "lock_with_hello";

}  // namespace

void SetEgProfileIdForRestore(ProfileAttributesEntry& entry,
                              PrefService& local_state,
                              const std::string& eg_profile_id) {
  const std::string old_id = entry.GetEgProfileId();
  if (old_id == eg_profile_id ||
      !base::Uuid::ParseLowercase(eg_profile_id).is_valid()) {
    return;
  }
  entry.SetEgProfileIdForRestore(eg_profile_id);
  if (old_id.empty()) {
    return;
  }

  {
    ScopedDictPrefUpdate profiles(&local_state, eg::pref_names::kProfiles);
    std::optional<base::Value> old_meta = profiles->Extract(old_id);
    if (old_meta && old_meta->is_dict()) {
      base::DictValue* restored = profiles->FindDict(eg_profile_id);
      if (!restored) {
        profiles->Set(eg_profile_id, std::move(*old_meta));
      } else {
        for (const auto [key, value] : old_meta->GetDict()) {
          if (!restored->Find(key)) {
            restored->Set(key, value.Clone());
          }
        }
        // Why: moving an id must never turn a Windows Hello lock off.
        if (old_meta->GetDict().FindBool(kLockWithHelloKey).value_or(false)) {
          restored->Set(kLockWithHelloKey, true);
        }
      }
    }
  }

  ScopedListPrefUpdate rules(&local_state, eg::pref_names::kLinkRules);
  for (base::Value& rule : rules.Get()) {
    base::DictValue* dict = rule.GetIfDict();
    const std::string* id = dict ? dict->FindString(kRuleProfileIdKey) : nullptr;
    if (id && *id == old_id) {
      dict->Set(kRuleProfileIdKey, eg_profile_id);
    }
  }
}

}  // namespace eg
