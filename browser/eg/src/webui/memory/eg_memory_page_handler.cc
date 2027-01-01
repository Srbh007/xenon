// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-memory handler (P3-17). See eg_memory_page_handler.h.

#include "chrome/browser/eg/webui/memory/eg_memory_page_handler.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "chrome/browser/eg/webui/memory/eg_memory_source.h"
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
