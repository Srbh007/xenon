// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Default EgMemorySource (P3-17): Chromium's memory metrics and tab
// lifecycle, read on the UI thread. See eg_memory_source.h.

#include "chrome/browser/eg/webui/memory/eg_memory_source.h"

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/process/process.h"
#include "base/process/process_handle.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/ui/tab_contents/tab_contents_iterator.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "services/resource_coordinator/public/cpp/memory_instrumentation/global_memory_dump.h"
#include "services/resource_coordinator/public/cpp/memory_instrumentation/memory_instrumentation.h"
#include "url/gurl.h"

namespace eg {

namespace {

namespace pn = pref_names;

// Why the original profile: an incognito window's memory and tabs belong to
// the profile it was opened from, which is what the owner recognises.
Profile* OriginalOf(content::BrowserContext* context) {
  Profile* profile = Profile::FromBrowserContext(context);
  return profile ? profile->GetOriginalProfile() : nullptr;
}

uint32_t KbToMb(uint64_t kb) {
  return static_cast<uint32_t>((kb + 512) / 1024);
}

// Why FindPreference first: reading an unregistered pref crashes; a build
// without the memory prefs (or a test) still gets a page, just no budget.
int LocalStateInt(const PrefService* local_state, const char* path, int def) {
  if (!local_state || !local_state->FindPreference(path)) {
    return def;
  }
  return local_state->GetInteger(path);
}

bool LocalStateBool(const PrefService* local_state,
                    const char* path,
                    bool def) {
  if (!local_state || !local_state->FindPreference(path)) {
    return def;
  }
  return local_state->GetBoolean(path);
}

class DefaultMemorySource : public EgMemorySource {
 public:
  DefaultMemorySource() = default;
  DefaultMemorySource(const DefaultMemorySource&) = delete;
  DefaultMemorySource& operator=(const DefaultMemorySource&) = delete;
  ~DefaultMemorySource() override = default;

  void GetSnapshot(Profile* current, SnapshotCallback callback) override {
    auto* instrumentation =
        memory_instrumentation::MemoryInstrumentation::GetInstance();
    if (!instrumentation) {
      // Why: unit tests and early startup have no coordinator; the page
      // still lists profiles and tabs.
      std::move(callback).Run(Build(
          current ? current->GetOriginalProfile() : nullptr, nullptr));
      return;
    }
    // Why a raw pointer is safe: `current` is only compared, never
    // dereferenced, after the dump (the profile may be gone by then).
    instrumentation->RequestPrivateMemoryFootprint(
        base::kNullProcessId,
        base::BindOnce(
            [](const void* current_key, SnapshotCallback callback,
               memory_instrumentation::mojom::RequestOutcome outcome,
               std::unique_ptr<memory_instrumentation::GlobalMemoryDump>
                   dump) {
              const bool ok =
                  outcome ==
                      memory_instrumentation::mojom::RequestOutcome::kSuccess &&
                  dump;
              std::move(callback).Run(
                  Build(current_key, ok ? dump.get() : nullptr));
            },
            static_cast<const void*>(current ? current->GetOriginalProfile()
                                             : nullptr),
            std::move(callback)));
  }

  uint32_t SleepBackgroundTabs() override {
    const bool keep_pinned =
        LocalStateBool(g_browser_process ? g_browser_process->local_state()
                                         : nullptr,
                       pn::kMemoryNeverSleepPinned, true);
    // Why collect first: a discard swaps the tab's WebContents, so the tab
    // list is not walked while tabs change.
    std::vector<content::WebContents*> candidates;
    tabs::ForEachTabInterface([&](tabs::TabInterface* tab) {
      content::WebContents* contents = tab->GetContents();
      if (!contents || tab->IsActivated() || tab->IsVisible() ||
          (keep_pinned && tab->IsPinned()) || contents->WasDiscarded() ||
          contents->IsCurrentlyAudible()) {
        return true;
      }
      candidates.push_back(contents);
      return true;
    });
    uint32_t slept = 0;
    for (content::WebContents* contents : candidates) {
      auto* unit =
          resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
              contents);
      // Why URGENT: it keeps Chromium's protections (capturing, form input,
      // recent audio, PDF...), which match TabSleepState's "never sleeps".
      if (unit &&
          unit->DiscardTab(::mojom::LifecycleUnitDiscardReason::URGENT)) {
        ++slept;
      }
    }
    return slept;
  }

 private:
  // `dump` may be null: then no MB numbers are filled in.
  static mojom::MemoryPageDataPtr Build(
      const void* current_key,
      const memory_instrumentation::GlobalMemoryDump* dump) {
    auto data = mojom::MemoryPageData::New();
    PrefService* local_state =
        g_browser_process ? g_browser_process->local_state() : nullptr;
    data->budget_mb = static_cast<uint32_t>(
        std::max(0, LocalStateInt(local_state, pn::kMemoryBudgetMb, 0)));
    data->budget_enabled =
        LocalStateBool(local_state, pn::kMemoryBudgetEnabled, false);
    data->metrics_available = dump != nullptr;

    std::map<base::ProcessId, uint64_t> kb_by_pid;
    if (dump) {
      uint64_t total_kb = 0;
      for (const auto& process : dump->process_dumps()) {
        const uint64_t kb = process.os_dump().private_footprint_kb;
        kb_by_pid[process.pid()] = kb;
        total_kb += kb;
      }
      data->total_mb = KbToMb(total_kb);
    }

    // Renderer memory per profile.
    std::map<const Profile*, uint64_t> kb_by_profile;
    for (auto it = content::RenderProcessHost::AllHostsIterator();
         !it.IsAtEnd(); it.Advance()) {
      content::RenderProcessHost* host = it.GetCurrentValue();
      if (!host || !host->IsInitializedAndNotDead() ||
          !host->GetProcess().IsValid()) {
        continue;
      }
      const auto found = kb_by_pid.find(host->GetProcess().Pid());
      if (found == kb_by_pid.end()) {
        continue;
      }
      if (const Profile* profile = OriginalOf(host->GetBrowserContext())) {
        kb_by_profile[profile] += found->second;
      }
    }

    // Tabs per profile, and the sleeping ones.
    struct TabCounts {
      uint32_t tabs = 0;
      uint32_t sleeping = 0;
    };
    std::map<const Profile*, TabCounts> tabs_by_profile;
    std::vector<std::pair<const Profile*, mojom::SleepingTabPtr>> sleeping;
    tabs::ForEachTabInterface([&](tabs::TabInterface* tab) {
      content::WebContents* contents = tab->GetContents();
      if (!contents) {
        return true;
      }
      const Profile* profile = OriginalOf(contents->GetBrowserContext());
      TabCounts& counts = tabs_by_profile[profile];
      ++counts.tabs;
      if (contents->WasDiscarded()) {
        ++counts.sleeping;
        auto entry = mojom::SleepingTab::New();
        entry->title = base::UTF16ToUTF8(contents->GetTitle());
        entry->host = std::string(contents->GetLastCommittedURL().host());
        sleeping.emplace_back(profile, std::move(entry));
      }
      return true;
    });

    ProfileManager* manager =
        g_browser_process ? g_browser_process->profile_manager() : nullptr;
    if (!manager) {
      return data;
    }
    const base::DictValue* metas =
        local_state ? &local_state->GetDict(pn::kProfiles) : nullptr;
    std::map<const Profile*, std::string> id_by_profile;
    for (Profile* profile : manager->GetLoadedProfiles()) {
      if (!profile || profile->IsOffTheRecord() || profile->IsGuestSession() ||
          profile->IsSystemProfile()) {
        continue;
      }
      const ProfileAttributesEntry* entry =
          manager->GetProfileAttributesStorage().GetProfileAttributesWithPath(
              profile->GetPath());
      if (!entry) {
        continue;
      }
      auto row = mojom::ProfileMemory::New();
      row->eg_profile_id = entry->GetEgProfileId();
      row->name = base::UTF16ToUTF8(entry->GetLocalProfileName());
      if (metas) {
        if (const base::DictValue* meta = metas->FindDict(row->eg_profile_id)) {
          if (const std::string* color = meta->FindString("color")) {
            row->color = *color;
          }
        }
      }
      const auto kb = kb_by_profile.find(profile);
      row->memory_mb = kb == kb_by_profile.end() ? 0 : KbToMb(kb->second);
      const auto counts = tabs_by_profile.find(profile);
      if (counts != tabs_by_profile.end()) {
        row->tab_count = counts->second.tabs;
        row->sleeping_tab_count = counts->second.sleeping;
      }
      row->is_current = static_cast<const void*>(profile) == current_key;
      id_by_profile[profile] = row->eg_profile_id;
      data->profiles.push_back(std::move(row));
    }
    for (auto& [profile, tab] : sleeping) {
      const auto id = id_by_profile.find(profile);
      if (id == id_by_profile.end()) {
        continue;  // Why: guest and system profiles are not listed.
      }
      tab->eg_profile_id = id->second;
      data->sleeping_tabs.push_back(std::move(tab));
    }
    return data;
  }
};

}  // namespace

std::unique_ptr<EgMemorySource> CreateDefaultMemorySource() {
  return std::make_unique<DefaultMemorySource>();
}

}  // namespace eg
