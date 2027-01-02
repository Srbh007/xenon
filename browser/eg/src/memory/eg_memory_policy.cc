// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon RAM budget policy; see eg_memory_policy.h.

#include "chrome/browser/eg/memory/eg_memory_policy.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/location.h"
#include "base/power_monitor/power_monitor.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/memory/eg_memory_budget.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/performance_manager/policies/cannot_discard_reason.h"
#include "chrome/browser/performance_manager/policies/discard_eligibility_policy.h"
#include "chrome/browser/performance_manager/policies/page_discarding_helper.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/performance_manager/public/decorators/page_live_state_decorator.h"
#include "components/performance_manager/public/graph/process_node.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/process_type.h"

namespace eg::memory {

namespace {

using performance_manager::Graph;
using performance_manager::PageLiveStateDecorator;
using performance_manager::PageNode;
using performance_manager::PageType;
using performance_manager::ProcessNode;
using performance_manager::policies::CanDiscardResult;
using performance_manager::policies::CannotDiscardReason;
using performance_manager::policies::DiscardEligibilityPolicy;
using performance_manager::policies::PageDiscardingHelper;

constexpr uint64_t kMiB = 1024 * 1024;
// Why 30 s: a tab the user just left must not sleep at once when the awake
// cap or the budget is passed; Chromium's urgent discards use a similar
// guard. D13 lowered it from 1 minute.
constexpr base::TimeDelta kMinHiddenForBudget = kMinHiddenForCap;

// The pure rules clamp to the same range the prefs are registered with.
static_assert(kAwakeCapMin == pref_names::kMemoryAwakeCapMin);
static_assert(kAwakeCapMax == pref_names::kMemoryAwakeCapMax);
// How long the budget step waits for fresh process numbers after a discard.
constexpr base::TimeDelta kFreshMetricsWaitLimit = base::Minutes(3);

// The memory prefs, read fresh on every check so a change in
// chrome://eg-memory or Settings applies within kCheckInterval.
struct MemoryPrefs {
  int budget_mb = pref_names::kMemoryBudgetMbDefault;
  bool budget_enabled = true;
  int idle_sleep_min = pref_names::kMemoryIdleSleepMinDefault;
  int battery_sleep_min = pref_names::kMemoryBatterySleepMinDefault;
  bool never_sleep_pinned = true;
  int awake_cap = pref_names::kMemoryAwakeCapDefault;
  int unfocused_sleep_min = pref_names::kMemoryUnfocusedSleepMinDefault;
};

MemoryPrefs ReadPrefs() {
  MemoryPrefs p;
  // Why the null check: the graph can outlive Local State at shutdown.
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!local_state) {
    return p;
  }
  p.budget_mb = local_state->GetInteger(pref_names::kMemoryBudgetMb);
  p.budget_enabled = local_state->GetBoolean(pref_names::kMemoryBudgetEnabled);
  p.idle_sleep_min = local_state->GetInteger(pref_names::kMemoryIdleSleepMin);
  p.battery_sleep_min =
      local_state->GetInteger(pref_names::kMemoryBatterySleepMin);
  p.never_sleep_pinned =
      local_state->GetBoolean(pref_names::kMemoryNeverSleepPinned);
  p.awake_cap = local_state->GetInteger(pref_names::kMemoryAwakeCap);
  p.unfocused_sleep_min =
      local_state->GetInteger(pref_names::kMemoryUnfocusedSleepMin);
  return p;
}

bool IsOnBattery() {
  base::PowerMonitor* monitor = base::PowerMonitor::GetInstance();
  return monitor && monitor->IsInitialized() && monitor->IsOnBatteryPower();
}

// The tab's stable id, or Null for a page that is not a tab strip tab.
tabs::TabHandle HandleOf(const PageNode* page_node) {
  content::WebContents* contents = page_node->GetWebContents().get();
  if (!contents) {
    return tabs::TabHandle::Null();
  }
  const tabs::TabInterface* tab =
      tabs::TabInterface::MaybeGetFromContents(contents);
  return tab ? tab->GetHandle() : tabs::TabHandle::Null();
}

bool IsSleeping(const PageNode* page_node) {
  const auto* data = PageLiveStateDecorator::Data::FromPageNode(page_node);
  return data && data->IsDiscarded();
}

// D5: a tab is awake when it has a live main frame and renderer. Discarded,
// crashed and restored-but-never-loaded tabs are not awake.
bool IsAwake(const PageNode* page_node) {
  if (page_node->GetType() != PageType::kTab || IsSleeping(page_node)) {
    return false;
  }
  content::WebContents* contents = page_node->GetWebContents().get();
  if (!contents) {
    return false;
  }
  content::RenderFrameHost* main_frame = contents->GetPrimaryMainFrame();
  return main_frame && main_frame->IsRenderFrameLive();
}

// The window of `page_node`'s tab, or null (not a tab strip tab).
const BrowserWindowInterface* WindowOf(const PageNode* page_node) {
  content::WebContents* contents = page_node->GetWebContents().get();
  if (!contents) {
    return nullptr;
  }
  const tabs::TabInterface* tab =
      tabs::TabInterface::MaybeGetFromContents(contents);
  return tab ? tab->GetBrowserWindowInterface() : nullptr;
}

// The window the user works in: the active Xenon window, else the window of
// the tab that last had focus (the user is in another app), else null.
const BrowserWindowInterface* FocusedWindow(const Graph* graph,
                                            tabs::TabHandle last_focused) {
  for (const PageNode* page : graph->GetAllPageNodes()) {
    if (page->GetType() != PageType::kTab) {
      continue;
    }
    const BrowserWindowInterface* window = WindowOf(page);
    if (window && window->IsActive()) {
      return window;
    }
  }
  const tabs::TabInterface* tab = last_focused.Get();
  return tab ? tab->GetBrowserWindowInterface() : nullptr;
}

// Sum of the private memory of every process (browser, GPU, renderers,
// utilities): the number the RAM meter and the 1 GB target use.
uint64_t TotalPrivateBytes(const Graph* graph) {
  uint64_t total = 0;
  for (const ProcessNode* process : graph->GetAllProcessNodes()) {
    total += process->GetPrivateFootprint().InBytes();
  }
  return total;
}

// D25: the private memory of the processes every profile shares (browser,
// GPU, network, utilities): every process that is not a renderer.
uint64_t SharedPrivateBytes(const Graph* graph) {
  uint64_t total = 0;
  for (const ProcessNode* process : graph->GetAllProcessNodes()) {
    if (process->GetProcessType() != content::PROCESS_TYPE_RENDERER) {
      total += process->GetPrivateFootprint().InBytes();
    }
  }
  return total;
}

}  // namespace

EgTabMemory::EgTabMemory() = default;
EgTabMemory::EgTabMemory(const EgTabMemory&) = default;
EgTabMemory& EgTabMemory::operator=(const EgTabMemory&) = default;
EgTabMemory::~EgTabMemory() = default;

EgMemorySnapshot::EgMemorySnapshot() = default;
EgMemorySnapshot::EgMemorySnapshot(const EgMemorySnapshot&) = default;
EgMemorySnapshot& EgMemorySnapshot::operator=(const EgMemorySnapshot&) =
    default;
EgMemorySnapshot::~EgMemorySnapshot() = default;

EgMemoryPolicy::EgMemoryPolicy() = default;

EgMemoryPolicy::~EgMemoryPolicy() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

// static
EgMemoryPolicy* EgMemoryPolicy::Get() {
  if (!performance_manager::PerformanceManager::IsAvailable()) {
    return nullptr;
  }
  return GetFromGraph(performance_manager::PerformanceManager::GetGraph());
}

void EgMemoryPolicy::OnPassedToGraph(Graph* graph) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  metrics_interest_ = performance_manager::ProcessMetricsDecorator::
      RegisterInterestForProcessMetrics(graph);
  graph->AddPageNodeObserver(this);
  // Why base::Unretained: the timer is a member, so it stops before `this`
  // goes away.
  check_timer_.Start(FROM_HERE, kCheckInterval,
                     base::BindRepeating(&EgMemoryPolicy::Check,
                                         base::Unretained(this)));
}

void EgMemoryPolicy::OnTakenFromGraph(Graph* graph) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  graph->RemovePageNodeObserver(this);
  check_timer_.Stop();
  // Why: a pending ScheduleCheck() task must not run after this.
  weak_factory_.InvalidateWeakPtrs();
  check_pending_ = false;
  metrics_interest_.reset();
  tabs_.clear();
}

void EgMemoryPolicy::OnIsVisibleChanged(const PageNode* page_node) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (page_node->GetType() != PageType::kTab) {
    return;
  }
  const tabs::TabHandle handle = HandleOf(page_node);
  if (page_node->IsVisible() && handle != tabs::TabHandle::Null()) {
    tabs_[handle].ever_visible = true;
  }
  // A tab switch: the tab just hidden may now be over the awake cap.
  ScheduleCheck();
}

void EgMemoryPolicy::OnIsFocusedChanged(const PageNode* page_node) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (page_node->GetType() != PageType::kTab) {
    return;
  }
  if (page_node->IsFocused()) {
    const tabs::TabHandle handle = HandleOf(page_node);
    if (handle != tabs::TabHandle::Null()) {
      last_focused_tab_ = handle;
    }
  }
  // A window focus change: the unfocused limit moves to other tabs.
  ScheduleCheck();
}

void EgMemoryPolicy::OnLoadingStateChanged(
    const PageNode* page_node,
    PageNode::LoadingState previous_state) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (page_node->GetType() != PageType::kTab ||
      page_node->GetLoadingState() != PageNode::LoadingState::kLoadedIdle) {
    return;
  }
  const tabs::TabHandle handle = HandleOf(page_node);
  if (handle == tabs::TabHandle::Null()) {
    return;
  }
  TabRecord& record = tabs_[handle];
  if (record.first_load_done) {
    return;
  }
  record.first_load_done = true;
  if (record.ever_visible || page_node->IsVisible()) {
    return;
  }
  // D13: opened in the background; the next check sleeps it if the awake
  // cap is reached.
  record.opened_in_background = true;
  ScheduleCheck();
}

void EgMemoryPolicy::ScheduleCheck() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (check_pending_) {
    return;
  }
  check_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&EgMemoryPolicy::RunScheduledCheck,
                     weak_factory_.GetWeakPtr()),
      kEventCheckDelay);
}

void EgMemoryPolicy::RunScheduledCheck() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  check_pending_ = false;
  Check();
}

EgMemorySnapshot EgMemoryPolicy::GetSnapshot() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  EgMemorySnapshot snapshot;
  const Graph* graph = GetOwningGraph();
  if (!graph) {
    return snapshot;
  }
  const MemoryPrefs prefs = ReadPrefs();
  snapshot.total_bytes = TotalPrivateBytes(graph);
  snapshot.shared_bytes = SharedPrivateBytes(graph);
  snapshot.awake_cap = ClampAwakeCap(prefs.awake_cap);
  snapshot.budget_enabled = prefs.budget_enabled;
  snapshot.budget_bytes =
      static_cast<uint64_t>(ClampBudgetMb(prefs.budget_mb)) * kMiB;
  snapshot.on_battery = IsOnBattery();
  snapshot.idle_limit = IdleLimit(prefs.idle_sleep_min,
                                  prefs.battery_sleep_min,
                                  snapshot.on_battery);

  std::map<base::FilePath, EgProfileMemory> by_profile;
  for (const PageNode* page : graph->GetAllPageNodes()) {
    if (page->GetType() != PageType::kTab) {
      continue;
    }
    content::WebContents* contents = page->GetWebContents().get();
    if (!contents) {
      continue;
    }
    EgTabMemory tab;
    tab.profile_path =
        Profile::FromBrowserContext(contents->GetBrowserContext())->GetPath();
    tab.title = contents->GetTitle();
    tab.url = page->GetMainFrameUrl();
    tab.sleeping = IsSleeping(page);
    tab.keep_awake = IsKeepAwake(contents);
    // Why the record: it keeps the awake size across a discard, and the
    // never-sleep result of the last check (no second eligibility pass).
    auto it = tabs_.find(HandleOf(page));
    const TabRecord* record = it == tabs_.end() ? nullptr : &it->second;
    if (tab.sleeping) {
      tab.saved_bytes = record ? record->awake_bytes : 0;
    } else {
      tab.bytes = page->EstimatePrivateFootprintSize().InBytes();
      tab.can_sleep = record && record->can_sleep;
    }

    EgProfileMemory& profile = by_profile[tab.profile_path];
    profile.profile_path = tab.profile_path;
    profile.bytes += tab.bytes;
    profile.saved_bytes += tab.saved_bytes;
    profile.tabs++;
    snapshot.tabs++;
    snapshot.saved_bytes += tab.saved_bytes;
    if (tab.sleeping) {
      profile.sleeping_tabs++;
      snapshot.sleeping_tabs++;
    }
    if (IsAwake(page)) {
      snapshot.awake_tab_count++;
    }
    snapshot.tab_list.push_back(std::move(tab));
  }
  for (auto& entry : by_profile) {
    snapshot.profiles.push_back(std::move(entry.second));
  }
  return snapshot;
}

int EgMemoryPolicy::FreeMemoryNow() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Graph* graph = GetOwningGraph();
  if (!graph) {
    return 0;
  }
  std::vector<const PageNode*> pages;
  for (const PageNode* page : graph->GetAllPageNodes()) {
    const tabs::TabHandle handle = HandleOf(page);
    if (handle == tabs::TabHandle::Null() || IsSleeping(page) ||
        !CanSleep(page, base::TimeDelta())) {
      continue;
    }
    TabRecord& record = tabs_[handle];
    record.awake_bytes = page->EstimatePrivateFootprintSize().InBytes();
    record.sleeping = true;
    record.can_sleep = false;
    pages.push_back(page);
  }
  Sleep(pages);
  // Why fresh numbers: the meter should show the freed memory now, not at
  // the next 2-minute metrics refresh.
  RequestFreshMetrics();
  return static_cast<int>(pages.size());
}

// static
bool EgMemoryPolicy::SetKeepAwake(content::WebContents* contents,
                                  bool keep_awake) {
  auto* unit =
      resource_coordinator::TabLifecycleUnitExternal::FromWebContents(contents);
  if (!unit) {
    return false;
  }
  unit->SetAutoDiscardable(!keep_awake);
  return true;
}

// static
bool EgMemoryPolicy::IsKeepAwake(content::WebContents* contents) {
  auto* unit =
      resource_coordinator::TabLifecycleUnitExternal::FromWebContents(contents);
  return unit && !unit->IsAutoDiscardable();
}

void EgMemoryPolicy::AddObserver(Observer* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.AddObserver(observer);
}

void EgMemoryPolicy::RemoveObserver(Observer* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.RemoveObserver(observer);
}

void EgMemoryPolicy::Check() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Graph* graph = GetOwningGraph();
  if (!graph) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  const MemoryPrefs prefs = ReadPrefs();
  BudgetInput input;
  input.total_bytes = TotalPrivateBytes(graph);
  input.budget_bytes =
      static_cast<uint64_t>(ClampBudgetMb(prefs.budget_mb)) * kMiB;
  input.idle_limit = IdleLimit(prefs.idle_sleep_min, prefs.battery_sleep_min,
                               IsOnBattery());
  input.unfocused_limit =
      base::Minutes(ClampUnfocusedSleepMinutes(prefs.unfocused_sleep_min));
  input.awake_cap = static_cast<size_t>(ClampAwakeCap(prefs.awake_cap));
  input.min_hidden_for_cap = kMinHiddenForBudget;
  // Why a limit: if the metrics answer never comes, the budget must not stay
  // off for good.
  if (awaiting_fresh_metrics_ &&
      now - metrics_requested_at_ > kFreshMetricsWaitLimit) {
    awaiting_fresh_metrics_ = false;
  }
  // Closed tabs: their handle no longer resolves.
  std::erase_if(tabs_, [](const auto& entry) { return !entry.first.Get(); });

  // D13: awake tabs across all profiles (visible ones included), first, so a
  // tab opened in the background knows whether the cap is reached.
  for (const PageNode* page : graph->GetAllPageNodes()) {
    if (IsAwake(page)) {
      input.awake_count++;
    }
  }
  const bool over_cap = input.awake_count > input.awake_cap;
  const BrowserWindowInterface* focused_window =
      FocusedWindow(graph, last_focused_tab_);

  std::vector<const PageNode*> pages;
  std::vector<SleepCandidate> candidates;
  for (const PageNode* page : graph->GetAllPageNodes()) {
    if (page->GetType() != PageType::kTab) {
      continue;
    }
    const tabs::TabHandle handle = HandleOf(page);
    if (handle == tabs::TabHandle::Null()) {
      continue;
    }
    TabRecord& record = tabs_[handle];
    // Why read and clear: D13 sleeps a background tab only at the first
    // check after its first load; later it follows the normal rules.
    const bool opened_in_background = record.opened_in_background && over_cap;
    record.opened_in_background = false;
    if (page->IsVisible()) {
      record.ever_visible = true;
    }
    // Why: a tab already loaded when its record appears (open before the
    // policy started) must not count a later reload as its first load.
    if (page->GetLoadingState() == PageNode::LoadingState::kLoadedIdle) {
      record.first_load_done = true;
    }
    if (IsSleeping(page)) {
      record.sleeping = true;
      record.can_sleep = false;
      continue;
    }
    if (record.sleeping) {
      // Asleep at the last check, awake now: it woke (hover-wake, a click or
      // a reload) at most kCheckInterval ago.
      record.sleeping = false;
      record.last_wake = now;
    }
    record.awake_bytes = page->EstimatePrivateFootprintSize().InBytes();
    record.can_sleep = CanSleep(
        page, opened_in_background ? base::TimeDelta() : kMinHiddenForBudget);
    if (!record.can_sleep) {
      continue;
    }
    SleepCandidate candidate;
    // A woken tab stays awake for at least the idle time under the idle and
    // budget rules, so a tab woken by hover-wake and not opened is not slept
    // again at once (loop guard); the awake cap still applies to it.
    candidate.recently_woken = !record.last_wake.is_null() &&
                               now - record.last_wake < input.idle_limit;
    candidate.id = static_cast<int>(pages.size());
    candidate.bytes = record.awake_bytes;
    candidate.hidden_for =
        HiddenFor(now, page->GetLastVisibilityChangeTime(), record.last_wake);
    // Why "no focused window = focused": with no window known, the normal
    // idle limit applies (the old behaviour).
    candidate.in_focused_window =
        !focused_window || WindowOf(page) == focused_window;
    candidate.opened_in_background = opened_in_background;
    pages.push_back(page);
    candidates.push_back(candidate);
  }

  budget_exhausted_ =
      UpdateBudgetExhausted(budget_exhausted_, input.total_bytes,
                            input.budget_bytes,
                            static_cast<size_t>(std::ranges::count_if(
                                candidates, [](const SleepCandidate& c) {
                                  return !c.recently_woken;
                                })));
  // The budget step runs only on fresh numbers and while something is left
  // to sleep; the idle and awake-cap rules always run.
  input.budget_enabled = prefs.budget_enabled && !awaiting_fresh_metrics_ &&
                         !budget_exhausted_;

  std::vector<const PageNode*> to_sleep;
  for (int id : PickTabsToSleep(input, std::move(candidates))) {
    const PageNode* page = pages[static_cast<size_t>(id)];
    tabs_[HandleOf(page)].sleeping = true;
    to_sleep.push_back(page);
  }
  if (to_sleep.empty()) {
    NotifyObservers();
    return;
  }
  VLOG(1) << "EG memory: sleeping " << to_sleep.size() << " tabs, awake "
          << input.awake_count << " of cap " << input.awake_cap << ", total "
          << input.total_bytes / kMiB << " MB, budget "
          << input.budget_bytes / kMiB << " MB";
  Sleep(to_sleep);
  RequestFreshMetrics();
}

void EgMemoryPolicy::RequestFreshMetrics() {
  auto* metrics = performance_manager::ProcessMetricsDecorator::GetFromGraph(
      GetOwningGraph());
  if (!metrics) {
    NotifyObservers();
    return;
  }
  awaiting_fresh_metrics_ = true;
  metrics_requested_at_ = base::TimeTicks::Now();
  metrics->RequestImmediateMetrics(base::BindOnce(
      &EgMemoryPolicy::OnFreshMetrics, weak_factory_.GetWeakPtr()));
}

void EgMemoryPolicy::OnFreshMetrics() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  awaiting_fresh_metrics_ = false;
  NotifyObservers();
}

bool EgMemoryPolicy::CanSleep(const PageNode* page_node,
                              base::TimeDelta min_hidden) const {
  if (page_node->GetType() != PageType::kTab) {
    return false;
  }
  // D4: the active tab of every window never sleeps, also when the window is
  // minimised or occluded (then the page is hidden). Chromium's kActiveTab
  // rule needs PageLiveStateDecorator data, which a page may not have yet.
  content::WebContents* contents = page_node->GetWebContents().get();
  const tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  if (!tab || tab->IsActivated()) {
    return false;
  }
  auto* eligibility = DiscardEligibilityPolicy::GetFromGraph(GetOwningGraph());
  if (!eligibility) {
    return false;
  }
  std::vector<CannotDiscardReason> reasons;
  const CanDiscardResult result =
      eligibility->CanDiscardWithCustomRecentVisibilityWindow(
          page_node, DiscardEligibilityPolicy::DiscardReason::PROACTIVE,
          min_hidden, &reasons);
  if (result == CanDiscardResult::kEligible) {
    return true;
  }
  // DM4: pinned tabs never sleep unless eg.memory.never_sleep_pinned is off;
  // then a tab protected only for being pinned may sleep.
  if (result != CanDiscardResult::kProtected || reasons.empty() ||
      ReadPrefs().never_sleep_pinned) {
    return false;
  }
  return std::ranges::all_of(reasons, [](CannotDiscardReason reason) {
    return reason == CannotDiscardReason::kPinnedTab;
  });
}

void EgMemoryPolicy::Sleep(const std::vector<const PageNode*>& pages) {
  if (pages.empty()) {
    return;
  }
  auto* helper = PageDiscardingHelper::GetFromGraph(GetOwningGraph());
  if (!helper) {
    LOG(WARNING) << "EG memory: no PageDiscardingHelper, " << pages.size()
                 << " tabs stay awake";
    return;
  }
  // Why no eligibility policy here: CanSleep() already checked every page,
  // including the pinned-tab exception the default check would refuse.
  helper->ImmediatelyDiscardMultiplePages(
      pages, DiscardEligibilityPolicy::DiscardReason::PROACTIVE,
      /*ignore_recent_visibility=*/true, /*eligibility_policy=*/nullptr);
}

void EgMemoryPolicy::NotifyObservers() {
  if (observers_.empty()) {
    return;
  }
  const EgMemorySnapshot snapshot = GetSnapshot();
  for (Observer& observer : observers_) {
    observer.OnMemorySnapshotUpdated(snapshot);
  }
}

}  // namespace eg::memory
