// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Default EgMemorySource (P3-17): lane 11's EgMemoryPolicy when it runs,
// otherwise Chromium's memory metrics and tab lifecycle. UI thread only.
// See eg_memory_source.h.

#include "chrome/browser/eg/webui/memory/eg_memory_source.h"

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/process/process.h"
#include "base/process/process_handle.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/memory/eg_memory_policy.h"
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
base::FilePath OriginalPathOf(content::BrowserContext* context) {
  Profile* profile = Profile::FromBrowserContext(context);
  return profile ? profile->GetOriginalProfile()->GetPath() : base::FilePath();
}

uint32_t BytesToMb(uint64_t bytes) {
  return static_cast<uint32_t>((bytes + 512 * 1024) / (1024 * 1024));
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

// Numbers from either source, keyed by the original profile's path, before
// profile names and ids are added.
struct RawNumbers {
  RawNumbers() = default;
  RawNumbers(RawNumbers&&) = default;
  RawNumbers& operator=(RawNumbers&&) = default;
  ~RawNumbers() = default;

  bool metrics_available = false;
  uint64_t total_bytes = 0;
  uint64_t budget_mb = 0;
  bool budget_enabled = false;
  std::map<base::FilePath, uint64_t> bytes_by_profile;
  std::map<base::FilePath, std::pair<uint32_t, uint32_t>> tabs_by_profile;
  std::vector<std::pair<base::FilePath, mojom::SleepingTabPtr>> sleeping;
};

mojom::SleepingTabPtr MakeSleepingTab(const std::u16string& title,
                                      const GURL& url) {
  auto entry = mojom::SleepingTab::New();
  entry->title = base::UTF16ToUTF8(title);
  entry->host = std::string(url.host());
  return entry;
}

// Adds every listed profile (not guest or system) with its name, id and
// colour, and the sleeping tabs of those profiles.
mojom::MemoryPageDataPtr Finish(RawNumbers raw,
                                const base::FilePath& current_path) {
  auto data = mojom::MemoryPageData::New();
  data->metrics_available = raw.metrics_available;
  data->total_mb = BytesToMb(raw.total_bytes);
  data->budget_mb = static_cast<uint32_t>(raw.budget_mb);
  data->budget_enabled = raw.budget_enabled;

  ProfileManager* manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  if (!manager) {
    return data;
  }
  PrefService* local_state = g_browser_process->local_state();
  const base::DictValue* metas =
      local_state ? &local_state->GetDict(pn::kProfiles) : nullptr;
  std::map<base::FilePath, std::string> id_by_path;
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
    const base::FilePath& path = profile->GetPath();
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
    const auto bytes = raw.bytes_by_profile.find(path);
    row->memory_mb =
        bytes == raw.bytes_by_profile.end() ? 0 : BytesToMb(bytes->second);
    const auto counts = raw.tabs_by_profile.find(path);
    if (counts != raw.tabs_by_profile.end()) {
      row->tab_count = counts->second.first;
      row->sleeping_tab_count = counts->second.second;
    }
    row->is_current = path == current_path;
    id_by_path[path] = row->eg_profile_id;
    data->profiles.push_back(std::move(row));
  }
  for (auto& [path, tab] : raw.sleeping) {
    const auto id = id_by_path.find(path);
    if (id == id_by_path.end()) {
      continue;  // Why: guest and system profiles are not listed.
    }
    tab->eg_profile_id = id->second;
    data->sleeping_tabs.push_back(std::move(tab));
  }
  return data;
}

// Lane 11's policy: its snapshot already has totals, budget and per-tab
// state, measured by the Performance Manager.
RawNumbers FromPolicy(const memory::EgMemorySnapshot& snapshot) {
  RawNumbers raw;
  raw.metrics_available = true;
  raw.total_bytes = snapshot.total_bytes;
  raw.budget_mb = snapshot.budget_bytes / (1024 * 1024);
  raw.budget_enabled = snapshot.budget_enabled;
  for (const memory::EgProfileMemory& profile : snapshot.profiles) {
    raw.bytes_by_profile[profile.profile_path] = profile.bytes;
    raw.tabs_by_profile[profile.profile_path] = {
        static_cast<uint32_t>(std::max(0, profile.tabs)),
        static_cast<uint32_t>(std::max(0, profile.sleeping_tabs))};
  }
  for (const memory::EgTabMemory& tab : snapshot.tab_list) {
    if (tab.sleeping) {
      raw.sleeping.emplace_back(tab.profile_path,
                                MakeSleepingTab(tab.title, tab.url));
    }
  }
  return raw;
}

// Without the policy: memory_instrumentation's dump (may be null), renderers
// mapped to profiles, and every tab's discarded state.
RawNumbers FromChromium(const memory_instrumentation::GlobalMemoryDump* dump) {
  RawNumbers raw;
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  raw.budget_mb = static_cast<uint64_t>(
      std::max(0, LocalStateInt(local_state, pn::kMemoryBudgetMb, 0)));
  raw.budget_enabled =
      LocalStateBool(local_state, pn::kMemoryBudgetEnabled, false);
  raw.metrics_available = dump != nullptr;

  std::map<base::ProcessId, uint64_t> bytes_by_pid;
  if (dump) {
    for (const auto& process : dump->process_dumps()) {
      const uint64_t bytes =
          uint64_t{process.os_dump().private_footprint_kb} * 1024;
      bytes_by_pid[process.pid()] = bytes;
      raw.total_bytes += bytes;
    }
  }
  for (auto it = content::RenderProcessHost::AllHostsIterator(); !it.IsAtEnd();
       it.Advance()) {
    content::RenderProcessHost* host = it.GetCurrentValue();
    if (!host || !host->IsInitializedAndNotDead() ||
        !host->GetProcess().IsValid()) {
      continue;
    }
    const auto found = bytes_by_pid.find(host->GetProcess().Pid());
    if (found != bytes_by_pid.end()) {
      raw.bytes_by_profile[OriginalPathOf(host->GetBrowserContext())] +=
          found->second;
    }
  }
  tabs::ForEachTabInterface([&](tabs::TabInterface* tab) {
    content::WebContents* contents = tab->GetContents();
    if (!contents) {
      return true;
    }
    const base::FilePath path = OriginalPathOf(contents->GetBrowserContext());
    auto& counts = raw.tabs_by_profile[path];
    ++counts.first;
    if (contents->WasDiscarded()) {
      ++counts.second;
      raw.sleeping.emplace_back(
          path, MakeSleepingTab(contents->GetTitle(),
                                contents->GetLastCommittedURL()));
    }
    return true;
  });
  return raw;
}

// Chromium-only "Free memory now", for when the policy does not run.
uint32_t SleepWithoutPolicy() {
  const bool keep_pinned = LocalStateBool(
      g_browser_process ? g_browser_process->local_state() : nullptr,
      pn::kMemoryNeverSleepPinned, true);
  // Why collect first: a discard swaps the tab's WebContents, so the tab
  // list is not walked while tabs change.
  std::vector<content::WebContents*> candidates;
  tabs::ForEachTabInterface([&](tabs::TabInterface* tab) {
    content::WebContents* contents = tab->GetContents();
    if (contents && !tab->IsActivated() && !tab->IsVisible() &&
        !(keep_pinned && tab->IsPinned()) && !contents->WasDiscarded() &&
        !contents->IsCurrentlyAudible()) {
      candidates.push_back(contents);
    }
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

class DefaultMemorySource : public EgMemorySource,
                            public memory::EgMemoryPolicy::Observer {
 public:
  DefaultMemorySource() = default;
  DefaultMemorySource(const DefaultMemorySource&) = delete;
  DefaultMemorySource& operator=(const DefaultMemorySource&) = delete;
  ~DefaultMemorySource() override = default;

  void GetSnapshot(Profile* current, SnapshotCallback callback) override {
    const base::FilePath current_path =
        current ? current->GetOriginalProfile()->GetPath() : base::FilePath();
    if (memory::EgMemoryPolicy* policy = memory::EgMemoryPolicy::Get()) {
      std::move(callback).Run(
          Finish(FromPolicy(policy->GetSnapshot()), current_path));
      return;
    }
    auto* instrumentation =
        memory_instrumentation::MemoryInstrumentation::GetInstance();
    if (!instrumentation) {
      // Why: unit tests and early startup have no coordinator; the page
      // still lists profiles and tabs.
      std::move(callback).Run(Finish(FromChromium(nullptr), current_path));
      return;
    }
    // Why the path, not the Profile*: the profile may be gone when the dump
    // answers.
    instrumentation->RequestPrivateMemoryFootprint(
        base::kNullProcessId,
        base::BindOnce(
            [](const base::FilePath& current_path, SnapshotCallback callback,
               memory_instrumentation::mojom::RequestOutcome outcome,
               std::unique_ptr<memory_instrumentation::GlobalMemoryDump>
                   dump) {
              const bool ok =
                  outcome ==
                      memory_instrumentation::mojom::RequestOutcome::kSuccess &&
                  dump;
              std::move(callback).Run(Finish(
                  FromChromium(ok ? dump.get() : nullptr), current_path));
            },
            current_path, std::move(callback)));
  }

  uint32_t SleepBackgroundTabs() override {
    if (memory::EgMemoryPolicy* policy = memory::EgMemoryPolicy::Get()) {
      return static_cast<uint32_t>(std::max(0, policy->FreeMemoryNow()));
    }
    return SleepWithoutPolicy();
  }

  bool SetOnChanged(base::RepeatingClosure on_changed) override {
    memory::EgMemoryPolicy* policy = memory::EgMemoryPolicy::Get();
    if (!policy) {
      return false;
    }
    on_changed_ = std::move(on_changed);
    observation_.Observe(policy);
    return true;
  }

  // memory::EgMemoryPolicy::Observer:
  void OnMemorySnapshotUpdated(
      const memory::EgMemorySnapshot& snapshot) override {
    if (on_changed_) {
      on_changed_.Run();
    }
  }

 private:
  base::RepeatingClosure on_changed_;
  // Why a scoped observation: it removes this observer when the page closes.
  // The policy lives in the Performance Manager graph, which is torn down
  // only after every browser window (and so every WebUI) is gone.
  base::ScopedObservation<memory::EgMemoryPolicy,
                          memory::EgMemoryPolicy::Observer>
      observation_{this};
};

}  // namespace

std::unique_ptr<EgMemorySource> CreateDefaultMemorySource() {
  return std::make_unique<DefaultMemorySource>();
}

}  // namespace eg
