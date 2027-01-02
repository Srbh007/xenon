// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon RAM budget (P3-11, P3-13, B6-D13): one budget for all profiles.
// Every 10 s, and 1 s after a tab switch or window focus change, it sleeps
// (Chromium's own discard): any tab hidden longer than
// eg.memory.idle_sleep_min (eg.memory.battery_sleep_min on battery,
// eg.memory.unfocused_sleep_min in a window that is not the focused one);
// the least recently used background tabs while more than
// eg.memory.awake_cap tabs are awake across all profiles; and more of them
// while total use is over eg.memory.budget_mb. A tab opened in the
// background while the cap is reached sleeps right after its first load.
// Never-sleep rules come from Chromium's DiscardEligibilityPolicy (pinned,
// audio, calls and capture, form text, notifications, "keep awake"), and the
// active tab of every window never sleeps (also minimised or occluded).
// Also the C++ API for the RAM meter (P3-16) and chrome://eg-memory (P3-17).
// UI thread only.

#ifndef CHROME_BROWSER_EG_MEMORY_EG_MEMORY_POLICY_H_
#define CHROME_BROWSER_EG_MEMORY_EG_MEMORY_POLICY_H_

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "components/performance_manager/public/decorators/process_metrics_decorator.h"
#include "components/performance_manager/public/graph/graph.h"
#include "components/performance_manager/public/graph/graph_registered.h"
#include "components/performance_manager/public/graph/page_node.h"
#include "components/tabs/public/tab_interface.h"
#include "url/gurl.h"

namespace content {
class WebContents;
}  // namespace content

namespace eg::memory {

// One tab, for chrome://eg-memory.
struct EgTabMemory {
  EgTabMemory();
  EgTabMemory(const EgTabMemory&);
  EgTabMemory& operator=(const EgTabMemory&);
  ~EgTabMemory();

  base::FilePath profile_path;
  std::u16string title;
  GURL url;
  // Estimated private memory now (0 while sleeping).
  uint64_t bytes = 0;
  // While sleeping: the memory the tab used when it was last awake.
  uint64_t saved_bytes = 0;
  bool sleeping = false;
  // True if the never-sleep rules allowed this tab to sleep at the last
  // check (about every 10 s).
  bool can_sleep = false;
  // The per-tab "keep awake" switch (F46).
  bool keep_awake = false;
};

// One profile's share. Shared processes (browser, GPU, utilities) are only
// in EgMemorySnapshot::total_bytes.
struct EgProfileMemory {
  base::FilePath profile_path;
  uint64_t bytes = 0;
  uint64_t saved_bytes = 0;
  int tabs = 0;
  int sleeping_tabs = 0;
};

struct EgMemorySnapshot {
  EgMemorySnapshot();
  EgMemorySnapshot(const EgMemorySnapshot&);
  EgMemorySnapshot& operator=(const EgMemorySnapshot&);
  ~EgMemorySnapshot();

  // Private memory footprint (Performance Manager) of every browser process
  // (what the RAM meter shows). Not the Windows private working set, which
  // the Performance Manager does not measure.
  uint64_t total_bytes = 0;
  // D25: the part of total_bytes used by processes every profile shares
  // (browser, GPU, network, utilities: every non-renderer process).
  uint64_t shared_bytes = 0;
  uint64_t budget_bytes = 0;
  bool budget_enabled = true;
  // "Saved by sleeping": the last awake memory of every sleeping tab.
  uint64_t saved_bytes = 0;
  int tabs = 0;
  int sleeping_tabs = 0;
  // D13: tabs with a live main frame and renderer (visible ones included;
  // discarded and restored-but-unloaded tabs are not awake), and the most
  // that may stay awake across all profiles (eg.memory.awake_cap).
  size_t awake_tab_count = 0;
  int awake_cap = 0;
  bool on_battery = false;
  // Hidden time after which a tab sleeps (shorter on battery, DM11).
  base::TimeDelta idle_limit;
  // Sorted by profile path.
  std::vector<EgProfileMemory> profiles;
  std::vector<EgTabMemory> tab_list;
};

class EgMemoryPolicy
    : public performance_manager::GraphOwnedAndRegistered<EgMemoryPolicy>,
      public performance_manager::PageNodeObserver {
 public:
  // For the RAM meter and chrome://eg-memory (rule W2: events, not polls).
  class Observer : public base::CheckedObserver {
   public:
    // Called after every check (every 10 s and after tab switches) and after
    // FreeMemoryNow().
    virtual void OnMemorySnapshotUpdated(const EgMemorySnapshot& snapshot) = 0;
  };

  // How often the budget is checked. Why 10 s: D13 keeps at most
  // eg.memory.awake_cap tabs awake, so a tab over the cap must sleep soon
  // (DM11 also asks the battery rule to apply within 1 minute).
  static constexpr base::TimeDelta kCheckInterval = base::Seconds(10);
  // A tab switch or window focus change runs one check after this delay.
  // Why a delay: one switch fires several events; they share one check.
  static constexpr base::TimeDelta kEventCheckDelay = base::Seconds(1);

  EgMemoryPolicy();
  EgMemoryPolicy(const EgMemoryPolicy&) = delete;
  EgMemoryPolicy& operator=(const EgMemoryPolicy&) = delete;
  ~EgMemoryPolicy() override;

  // The policy in the Performance Manager graph, or null (early startup,
  // shutdown, tests without a graph).
  static EgMemoryPolicy* Get();

  // Memory now: total, per profile and per tab.
  EgMemorySnapshot GetSnapshot() const;

  // "Free memory now": every background tab the never-sleep rules allow
  // sleeps at once. Returns how many tabs went to sleep. Observers get a
  // new snapshot when fresh process numbers arrive.
  int FreeMemoryNow();

  // Per-tab "keep awake" (F46); uses Chromium's auto-discardable flag, so
  // memory saver and the extensions API respect it too. Returns false if
  // `contents` is not a tab.
  static bool SetKeepAwake(content::WebContents* contents, bool keep_awake);
  static bool IsKeepAwake(content::WebContents* contents);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // GraphOwned:
  void OnPassedToGraph(performance_manager::Graph* graph) override;
  void OnTakenFromGraph(performance_manager::Graph* graph) override;

  // PageNodeObserver:
  void OnIsVisibleChanged(const performance_manager::PageNode* page_node)
      override;
  void OnIsFocusedChanged(const performance_manager::PageNode* page_node)
      override;
  void OnLoadingStateChanged(
      const performance_manager::PageNode* page_node,
      performance_manager::PageNode::LoadingState previous_state) override;

 private:
  // What the policy remembers about one tab between checks. Why keyed by
  // TabHandle, not PageNode: a discard can replace the tab's WebContents and
  // PageNode, and "saved by sleeping" must survive that.
  struct TabRecord {
    // Memory when the tab was last seen awake.
    uint64_t awake_bytes = 0;
    bool sleeping = false;
    // CanSleep() result of the last check, reused by GetSnapshot().
    bool can_sleep = false;
    // When the tab was last seen waking from sleep (hover-wake or click).
    base::TimeTicks last_wake;
    // D13: seen visible at least once since the policy started.
    bool ever_visible = false;
    // D13: its first load finished (kLoadedIdle).
    bool first_load_done = false;
    // D13: the first load finished while the tab had never been visible;
    // the next check sleeps it if the awake cap is reached, then clears it.
    bool opened_in_background = false;
  };

  // Asks ProcessMetricsDecorator for fresh process numbers (after a discard)
  // and pauses the budget step until they arrive.
  void RequestFreshMetrics();
  // Called when ProcessMetricsDecorator has fresh process numbers.
  void OnFreshMetrics();
  // Runs every kCheckInterval: records awake sizes, sleeps idle and
  // over-budget tabs, then tells observers.
  void Check();
  // Runs one Check() kEventCheckDelay from now, unless one is pending.
  void ScheduleCheck();
  void RunScheduledCheck();
  // True if the never-sleep rules let `page_node` sleep after it has been
  // hidden at least `min_hidden`.
  bool CanSleep(const performance_manager::PageNode* page_node,
                base::TimeDelta min_hidden) const;
  // Sleeps `pages` through Chromium's PageDiscardingHelper.
  void Sleep(const std::vector<const performance_manager::PageNode*>& pages);
  void NotifyObservers();

  // Keeps ProcessMetricsDecorator measuring process memory.
  std::unique_ptr<performance_manager::ProcessMetricsDecorator::
                      ScopedMetricsInterestToken>
      metrics_interest_;
  std::map<tabs::TabHandle, TabRecord> tabs_;
  // Why: after a budget discard the process numbers are up to 2 minutes old;
  // the budget step waits for fresh ones so it does not discard twice.
  bool awaiting_fresh_metrics_ = false;
  base::TimeTicks metrics_requested_at_;
  // See UpdateBudgetExhausted() in eg_memory_budget.h.
  bool budget_exhausted_ = false;
  // True while a ScheduleCheck() task is pending (never more than one).
  bool check_pending_ = false;
  // The tab that last had focus: its window counts as the focused one while
  // no Xenon window is active (the user is in another app).
  tabs::TabHandle last_focused_tab_ = tabs::TabHandle::Null();
  base::RepeatingTimer check_timer_;
  base::ObserverList<Observer> observers_;

  SEQUENCE_CHECKER(sequence_checker_);

  base::WeakPtrFactory<EgMemoryPolicy> weak_factory_{this};
};

}  // namespace eg::memory

#endif  // CHROME_BROWSER_EG_MEMORY_EG_MEMORY_POLICY_H_
