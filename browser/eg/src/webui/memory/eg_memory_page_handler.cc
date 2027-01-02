// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-memory handler (P3-17). See eg_memory_page_handler.h.

#include "chrome/browser/eg/webui/memory/eg_memory_page_handler.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/webui/memory/eg_memory_source.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"

namespace eg {

namespace {

// Why 10 s (when the source cannot push): memory moves slowly, a memory
// dump costs a little CPU in every process, and the page only needs a
// glance-level number.
constexpr base::TimeDelta kPushInterval = base::Seconds(10);
// Why 2 s: discarded tabs give their memory back over a second or so.
constexpr base::TimeDelta kAfterFreeDelay = base::Seconds(2);
constexpr base::TimeDelta kFreeMinInterval = base::Seconds(2);

// Why these ranges: the budget slider offers 0.5 to 4 GB; 8 GB is the most
// an import or a future control may set, 512 MB the least that still holds
// the shared processes and one awake tab. Idle: the page offers 5 to 60 min
// (as eg.memory.unfocused_sleep_min, 1 to 60).
constexpr int kBudgetMbMin = 512;
constexpr int kBudgetMbMax = 8192;
constexpr int kIdleSleepMinMin = 1;
constexpr int kIdleSleepMinMax = 60;

}  // namespace

EgMemoryPageHandler::EgMemoryPageHandler(
    mojo::PendingReceiver<mojom::MemoryPageHandler> receiver,
    mojo::PendingRemote<mojom::MemoryPage> page,
    Profile* profile,
    content::WebContents* web_contents,
    std::unique_ptr<EgMemorySource> source)
    : content::WebContentsObserver(web_contents),
      receiver_(this, std::move(receiver)),
      page_(std::move(page)),
      profile_(profile),
      source_(std::move(source)) {
  visible_ = !web_contents ||
             web_contents->GetVisibility() == content::Visibility::VISIBLE;
  // Why base::Unretained: the source and the timers are members, so they
  // stop calling back before this object is gone.
  source_pushes_ = source_->SetOnChanged(base::BindRepeating(
      &EgMemoryPageHandler::PushPageData, base::Unretained(this)));
  UpdateTimer();
}

EgMemoryPageHandler::~EgMemoryPageHandler() = default;

void EgMemoryPageHandler::GetPageData(GetPageDataCallback callback) {
  source_->GetSnapshot(profile_, std::move(callback));
}

void EgMemoryPageHandler::FreeMemoryNow(FreeMemoryNowCallback callback) {
  const base::TimeTicks now = base::TimeTicks::Now();
  if (!last_free_.is_null() && now - last_free_ < kFreeMinInterval) {
    std::move(callback).Run(0);
    return;
  }
  last_free_ = now;
  std::move(callback).Run(source_->SleepBackgroundTabs());
  after_free_timer_.Start(FROM_HERE, kAfterFreeDelay,
                          base::BindOnce(&EgMemoryPageHandler::PushPageData,
                                         base::Unretained(this)));
}

void EgMemoryPageHandler::SetBudgetMb(uint32_t mb,
                                      SetBudgetMbCallback callback) {
  std::move(callback).Run(SetLocalStateInt(pref_names::kMemoryBudgetMb, mb,
                                           kBudgetMbMin, kBudgetMbMax));
}

void EgMemoryPageHandler::SetAwakeCap(uint32_t cap,
                                      SetAwakeCapCallback callback) {
  std::move(callback).Run(SetLocalStateInt(pref_names::kMemoryAwakeCap, cap,
                                           pref_names::kMemoryAwakeCapMin,
                                           pref_names::kMemoryAwakeCapMax));
}

void EgMemoryPageHandler::SetIdleSleepMin(uint32_t minutes,
                                          SetIdleSleepMinCallback callback) {
  std::move(callback).Run(SetLocalStateInt(pref_names::kMemoryIdleSleepMin,
                                           minutes, kIdleSleepMinMin,
                                           kIdleSleepMinMax));
}

void EgMemoryPageHandler::SetNeverSleepPinned(
    bool never,
    SetNeverSleepPinnedCallback callback) {
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!local_state || !local_state->FindPreference(
                          pref_names::kMemoryNeverSleepPinned) ||
      !local_state->IsUserModifiablePreference(
          pref_names::kMemoryNeverSleepPinned)) {
    std::move(callback).Run(false);
    return;
  }
  local_state->SetBoolean(pref_names::kMemoryNeverSleepPinned, never);
  std::move(callback).Run(true);
  PushPageData();
}

bool EgMemoryPageHandler::SetLocalStateInt(const char* path,
                                           uint32_t value,
                                           int min,
                                           int max) {
  // Why compare as uint32_t first: a value above INT_MAX must not wrap.
  if (value < static_cast<uint32_t>(min) ||
      value > static_cast<uint32_t>(max)) {
    return false;
  }
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  // Why FindPreference: writing an unregistered pref crashes. Why
  // IsUserModifiablePreference: a policy-managed value would ignore the
  // write, and the page must not say "saved".
  if (!local_state || !local_state->FindPreference(path) ||
      !local_state->IsUserModifiablePreference(path)) {
    return false;
  }
  local_state->SetInteger(path, static_cast<int>(value));
  // Why push: the page shows the stored value, and the awake count may
  // change once the policy applies the new setting.
  PushPageData();
  return true;
}

void EgMemoryPageHandler::OnVisibilityChanged(content::Visibility visibility) {
  const bool visible = visibility == content::Visibility::VISIBLE;
  if (visible == visible_) {
    return;
  }
  visible_ = visible;
  UpdateTimer();
  if (visible_) {
    // Why always: numbers shown before the tab was hidden are stale.
    PushPageData();
  }
}

void EgMemoryPageHandler::PushPageData() {
  if (!visible_) {
    return;  // Why: OnVisibilityChanged refreshes once the tab is shown.
  }
  // Why a weak pointer: the dump answers asynchronously and the page may
  // have closed by then.
  source_->GetSnapshot(profile_,
                       base::BindOnce(&EgMemoryPageHandler::OnPushSnapshot,
                                      weak_factory_.GetWeakPtr()));
}

void EgMemoryPageHandler::OnTimer() {
  if (!source_pushes_) {
    // Why ask again: the RAM budget policy may start after the page opened.
    source_pushes_ = source_->SetOnChanged(base::BindRepeating(
        &EgMemoryPageHandler::PushPageData, base::Unretained(this)));
    if (source_pushes_) {
      UpdateTimer();
    }
  }
  PushPageData();
}

void EgMemoryPageHandler::UpdateTimer() {
  if (source_pushes_ || !visible_) {
    push_timer_.Stop();
  } else if (!push_timer_.IsRunning()) {
    push_timer_.Start(FROM_HERE, kPushInterval,
                      base::BindRepeating(&EgMemoryPageHandler::OnTimer,
                                          base::Unretained(this)));
  }
}

void EgMemoryPageHandler::OnPushSnapshot(mojom::MemoryPageDataPtr data) {
  if (page_.is_bound()) {
    page_->OnPageDataChanged(std::move(data));
  }
}

}  // namespace eg
