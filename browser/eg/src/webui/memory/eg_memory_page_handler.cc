// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-memory handler (P3-17). See eg_memory_page_handler.h.

#include "chrome/browser/eg/webui/memory/eg_memory_page_handler.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "chrome/browser/eg/webui/memory/eg_memory_source.h"

namespace eg {

namespace {

// Why 10 s (when the source cannot push): memory moves slowly, a memory
// dump costs a little CPU in every process, and the page only needs a
// glance-level number.
constexpr base::TimeDelta kPushInterval = base::Seconds(10);
// Why 2 s: discarded tabs give their memory back over a second or so.
constexpr base::TimeDelta kAfterFreeDelay = base::Seconds(2);

}  // namespace

EgMemoryPageHandler::EgMemoryPageHandler(
    mojo::PendingReceiver<mojom::MemoryPageHandler> receiver,
    mojo::PendingRemote<mojom::MemoryPage> page,
    Profile* profile,
    std::unique_ptr<EgMemorySource> source)
    : receiver_(this, std::move(receiver)),
      page_(std::move(page)),
      profile_(profile),
      source_(std::move(source)) {
  // Why base::Unretained: the source and the timers are members, so they
  // stop calling back before this object is gone.
  const auto push = base::BindRepeating(&EgMemoryPageHandler::PushPageData,
                                        base::Unretained(this));
  // Why the timer only as a fallback: lane 11's policy tells its observers
  // after every check (about every 30 s) and after FreeMemoryNow().
  if (!source_->SetOnChanged(push)) {
    push_timer_.Start(FROM_HERE, kPushInterval, push);
  }
}

EgMemoryPageHandler::~EgMemoryPageHandler() = default;

void EgMemoryPageHandler::GetPageData(GetPageDataCallback callback) {
  source_->GetSnapshot(profile_, std::move(callback));
}

void EgMemoryPageHandler::FreeMemoryNow(FreeMemoryNowCallback callback) {
  std::move(callback).Run(source_->SleepBackgroundTabs());
  after_free_timer_.Start(FROM_HERE, kAfterFreeDelay,
                          base::BindOnce(&EgMemoryPageHandler::PushPageData,
                                         base::Unretained(this)));
}

void EgMemoryPageHandler::PushPageData() {
  // Why a weak pointer: the dump answers asynchronously and the page may
  // have closed by then.
  source_->GetSnapshot(profile_,
                       base::BindOnce(&EgMemoryPageHandler::OnPushSnapshot,
                                      weak_factory_.GetWeakPtr()));
}

void EgMemoryPageHandler::OnPushSnapshot(mojom::MemoryPageDataPtr data) {
  if (page_.is_bound()) {
    page_->OnPageDataChanged(std::move(data));
  }
}

}  // namespace eg
