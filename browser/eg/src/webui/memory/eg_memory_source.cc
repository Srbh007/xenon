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
#include "base/memory/raw_ptr.h"
#include "base/process/process.h"
#include "base/process/process_handle.h"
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
#include "content/public/browser/render_frame_host.h"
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
  // Only the page's own profile's sleeping tabs (see PageSleepingTabs).
  std::vector<mojom::SleepingTabPtr> sleeping;
};

mojom::SleepingTabPtr MakeSleepingTab(const std::u16string& title,
                                      const GURL& url) {
  auto entry = mojom::SleepingTab::New();
  entry->title = base::UTF16ToUTF8(title);
  entry->host = std::string(url.host());
  return entry;
}

// B6-D13: a tab is awake when its main frame has a live renderer. A
// discarded tab, and a restored tab that never loaded, is asleep. A crashed
// tab also counts as asleep here (it uses no renderer memory either).
bool IsAwake(content::WebContents* contents) {
  if (contents->WasDiscarded()) {
    return false;
  }
  content::RenderFrameHost* frame = contents->GetPrimaryMainFrame();
  return frame && frame->IsRenderFrameLive();
}

// Tabs per original profile path: {all, asleep}; and awake tabs in total
// (the awake cap counts every profile together).
struct TabCounts {
  TabCounts() = default;
  TabCounts(TabCounts&&) = default;
  TabCounts& operator=(TabCounts&&) = default;
  ~TabCounts() = default;

  std::map<base::FilePath, std::pair<uint32_t, uint32_t>> by_profile;
  uint32_t awake = 0;
};

// Why a fresh walk on the UI thread for both sources: one definition of
// "awake" for the header, the rows and the cap (the policy's tab list is
// from its last check, up to 10 s old, and does not know about restored
// tabs that never loaded).
TabCounts CountTabs() {
  TabCounts counts;
  tabs::ForEachTabInterface([&](tabs::TabInterface* tab) {
    content::WebContents* contents = tab->GetContents();
    if (!contents) {
      return true;
    }
    auto& row =
        counts.by_profile[OriginalPathOf(contents->GetBrowserContext())];
    ++row.first;
    if (IsAwake(contents)) {
      ++counts.awake;
    } else {
      ++row.second;
    }
    return true;
  });
  return counts;
}

// The "How sleeping works" settings, from Local State.
void AddSleepSettings(const PrefService* local_state,
                      mojom::MemoryPageData& data) {
  data.awake_cap = static_cast<uint32_t>(std::clamp(
      LocalStateInt(local_state, pn::kMemoryAwakeCap,
                    pn::kMemoryAwakeCapDefault),
      pn::kMemoryAwakeCapMin, pn::kMemoryAwakeCapMax));
  data.idle_sleep_min = static_cast<uint32_t>(
      std::max(1, LocalStateInt(local_state, pn::kMemoryIdleSleepMin,
                                pn::kMemoryIdleSleepMinDefault)));
  data.battery_sleep_min = static_cast<uint32_t>(
      std::max(1, LocalStateInt(local_state, pn::kMemoryBatterySleepMin,
                                pn::kMemoryBatterySleepMinDefault)));
  data.never_sleep_pinned =
      LocalStateBool(local_state, pn::kMemoryNeverSleepPinned, true);
}

// Adds every listed profile (not guest or system) with its name, id,
// colour and numbers, the shared processes' memory, the tab counts, the
// sleep settings and the page profile's sleeping tabs.
mojom::MemoryPageDataPtr Finish(RawNumbers raw,
                                const base::FilePath& current_path) {
  auto data = mojom::MemoryPageData::New();
  data->metrics_available = raw.metrics_available;
  data->total_mb = BytesToMb(raw.total_bytes);
  data->budget_mb = static_cast<uint32_t>(raw.budget_mb);
  data->budget_enabled = raw.budget_enabled;
  // B6-D25: what no profile owns (browser, GPU, network, utilities) is the
  // total minus every profile's renderers.
  uint64_t profile_bytes = 0;
  for (const auto& entry : raw.bytes_by_profile) {
    profile_bytes += entry.second;
  }
  data->shared_mb = raw.total_bytes > profile_bytes
                        ? BytesToMb(raw.total_bytes - profile_bytes)
                        : 0;
  const TabCounts tab_counts = CountTabs();
  data->awake_tab_count = tab_counts.awake;

  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  AddSleepSettings(local_state, *data);

  ProfileManager* manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  if (!manager) {
    return data;
  }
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
    const auto counts = tab_counts.by_profile.find(path);
    if (counts != tab_counts.by_profile.end()) {
      row->tab_count = counts->second.first;
      row->sleeping_tab_count = counts->second.second;
    }
    row->is_current = path == current_path;
    id_by_path[path] = row->eg_profile_id;
    data->profiles.push_back(std::move(row));
  }
  const auto current_id = id_by_path.find(current_path);
  for (auto& tab : raw.sleeping) {
    if (current_id != id_by_path.end()) {
      tab->eg_profile_id = current_id->second;
    }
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
  }
  return raw;
}

// Without the policy: memory_instrumentation's dump (may be null) and
// renderers mapped to profiles.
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
  return raw;
}

// Titles and hosts of sleeping tabs whose own profile is exactly
// `page_profile`. Why exact: a page must never show another profile's tab
// titles, and a normal page never shows incognito tabs (an incognito page
// shows only its own incognito tabs). Other profiles get counts only.
std::vector<mojom::SleepingTabPtr> PageSleepingTabs(
    const Profile* page_profile) {
  std::vector<mojom::SleepingTabPtr> tabs;
  if (!page_profile) {
    return tabs;
  }
  tabs::ForEachTabInterface([&](tabs::TabInterface* tab) {
    content::WebContents* contents = tab->GetContents();
    if (contents && contents->WasDiscarded() &&
        Profile::FromBrowserContext(contents->GetBrowserContext()) ==
            page_profile) {
      tabs.push_back(MakeSleepingTab(contents->GetTitle(),
                                     contents->GetLastCommittedURL()));
    }
    return true;
  });
  return tabs;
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
  ~DefaultMemorySource() override {
    // Why compare with Get(): the policy is owned by the Performance Manager
    // graph and may already be gone; only a policy that is still the live
    // one is touched.
    if (observed_ && memory::EgMemoryPolicy::Get() == observed_) {
      observed_->RemoveObserver(this);
    }
  }

  void GetSnapshot(Profile* current, SnapshotCallback callback) override {
    const base::FilePath current_path =
        current ? current->GetOriginalProfile()->GetPath() : base::FilePath();
    // Why now, not after the dump: `current` may be gone by then.
    std::vector<mojom::SleepingTabPtr> sleeping = PageSleepingTabs(current);
    if (memory::EgMemoryPolicy* policy = memory::EgMemoryPolicy::Get()) {
      RawNumbers raw = FromPolicy(policy->GetSnapshot());
      raw.sleeping = std::move(sleeping);
      std::move(callback).Run(Finish(std::move(raw), current_path));
      return;
    }
    auto* instrumentation =
        memory_instrumentation::MemoryInstrumentation::GetInstance();
    if (!instrumentation) {
      // Why: unit tests and early startup have no coordinator; the page
      // still lists profiles and tabs.
      RawNumbers raw = FromChromium(nullptr);
      raw.sleeping = std::move(sleeping);
      std::move(callback).Run(Finish(std::move(raw), current_path));
      return;
    }
    // Why the path, not the Profile*: the profile may be gone when the dump
    // answers.
    instrumentation->RequestPrivateMemoryFootprint(
        base::kNullProcessId,
        base::BindOnce(
            [](const base::FilePath& current_path,
               std::vector<mojom::SleepingTabPtr> sleeping,
               SnapshotCallback callback,
               memory_instrumentation::mojom::RequestOutcome outcome,
               std::unique_ptr<memory_instrumentation::GlobalMemoryDump>
                   dump) {
              const bool ok =
                  outcome ==
                      memory_instrumentation::mojom::RequestOutcome::kSuccess &&
                  dump;
              RawNumbers raw = FromChromium(ok ? dump.get() : nullptr);
              raw.sleeping = std::move(sleeping);
              std::move(callback).Run(Finish(std::move(raw), current_path));
            },
            current_path, std::move(sleeping), std::move(callback)));
  }

  uint32_t SleepBackgroundTabs() override {
    if (memory::EgMemoryPolicy* policy = memory::EgMemoryPolicy::Get()) {
      return static_cast<uint32_t>(std::max(0, policy->FreeMemoryNow()));
    }
    return SleepWithoutPolicy();
  }

  bool SetOnChanged(base::RepeatingClosure on_changed) override {
    memory::EgMemoryPolicy* policy = memory::EgMemoryPolicy::Get();
    if (observed_ && policy == observed_) {
      on_changed_ = std::move(on_changed);
      return true;
    }
    // Why: the observed policy is gone or was replaced; the old one is never
    // touched (it may be freed), and the live one is observed instead.
    observed_ = nullptr;
    if (!policy) {
      return false;
    }
    on_changed_ = std::move(on_changed);
    observed_ = policy;
    policy->AddObserver(this);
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
  // The policy this source observes; only compared with Get() before use.
  raw_ptr<memory::EgMemoryPolicy, DisableDanglingPtrDetection> observed_ =
      nullptr;
};

}  // namespace

std::unique_ptr<EgMemorySource> CreateDefaultMemorySource() {
  return std::make_unique<DefaultMemorySource>();
}

}  // namespace eg
