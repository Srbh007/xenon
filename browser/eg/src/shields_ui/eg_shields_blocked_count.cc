// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields_ui/eg_shields_blocked_count.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/observer_list.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"

namespace eg::shields_ui {

namespace {

// At most this many notifications per tab per second (4).
constexpr base::TimeDelta kMinNotifyInterval = base::Milliseconds(250);

// Why NoDestructor: function-local statics with no exit-time destructor,
// as Chromium style requires for globals.
BlockedCountProvider& Provider() {
  static base::NoDestructor<BlockedCountProvider> provider;
  return *provider;
}

base::ObserverList<BlockedCountObserver>& Observers() {
  static base::NoDestructor<base::ObserverList<BlockedCountObserver>>
      observers;
  return *observers;
}

// Per-tab coalescing state. Why WebContentsUserData: it dies with the tab,
// so a closed tab leaves nothing behind and its pending task (bound to a
// weak pointer of this object) is dropped.
class BlockedCountNotifyState
    : public content::WebContentsUserData<BlockedCountNotifyState> {
 public:
  BlockedCountNotifyState(const BlockedCountNotifyState&) = delete;
  BlockedCountNotifyState& operator=(const BlockedCountNotifyState&) = delete;
  ~BlockedCountNotifyState() override;

  // Posts one delivery unless one is already waiting.
  void Schedule();

 private:
  friend class content::WebContentsUserData<BlockedCountNotifyState>;

  explicit BlockedCountNotifyState(content::WebContents* web_contents);

  void Deliver();

  bool scheduled_ = false;
  base::TimeTicks last_sent_;
  base::WeakPtrFactory<BlockedCountNotifyState> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

BlockedCountNotifyState::BlockedCountNotifyState(
    content::WebContents* web_contents)
    : content::WebContentsUserData<BlockedCountNotifyState>(*web_contents) {}

BlockedCountNotifyState::~BlockedCountNotifyState() = default;

void BlockedCountNotifyState::Schedule() {
  if (scheduled_) {
    return;
  }
  scheduled_ = true;
  base::TimeDelta delay;
  if (!last_sent_.is_null()) {
    const base::TimeDelta since = base::TimeTicks::Now() - last_sent_;
    if (since < kMinNotifyInterval) {
      delay = kMinNotifyInterval - since;
    }
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&BlockedCountNotifyState::Deliver,
                     weak_factory_.GetWeakPtr()),
      delay);
}

void BlockedCountNotifyState::Deliver() {
  scheduled_ = false;
  last_sent_ = base::TimeTicks::Now();
  // Why a weak pointer: an observer may close the tab, which destroys the
  // tab and `this`; the others are then not told.
  const base::WeakPtr<content::WebContents> web_contents =
      GetWebContents().GetWeakPtr();
  for (BlockedCountObserver& observer : Observers()) {
    if (!web_contents) {
      return;
    }
    observer.OnBlockedCountChanged(web_contents.get());
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(BlockedCountNotifyState);

}  // namespace

void SetBlockedCountProvider(BlockedCountProvider provider) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  Provider() = std::move(provider);
}

std::optional<int> GetBlockedCount(content::WebContents* web_contents) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!web_contents || Provider().is_null()) {
    return std::nullopt;
  }
  return Provider().Run(web_contents);
}

void AddBlockedCountObserver(BlockedCountObserver* observer) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  Observers().AddObserver(observer);
}

void RemoveBlockedCountObserver(BlockedCountObserver* observer) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  Observers().RemoveObserver(observer);
}

void NotifyBlockedCountChanged(content::WebContents* web_contents) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  // Why skip with no observers: nothing shows the count (no page info open,
  // no Shields pill), so no per-tab state or task is needed.
  if (!web_contents || Observers().empty()) {
    return;
  }
  BlockedCountNotifyState::GetOrCreateForWebContents(web_contents)
      ->Schedule();
}

}  // namespace eg::shields_ui
