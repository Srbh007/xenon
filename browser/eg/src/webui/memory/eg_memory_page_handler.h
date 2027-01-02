// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-memory (P3-17): eg.mojom.MemoryPageHandler.
// One GetPageData() on load (rule W2); afterwards the browser pushes new
// numbers to the page (on each EgMemoryPolicy update, or every 10 s when the
// policy does not run), so the page never polls. Nothing is measured while
// the tab is hidden; one refresh follows when it is shown again.

#ifndef CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_PAGE_HANDLER_H_

#include <cstdint>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "content/public/browser/web_contents_observer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace eg {

class EgMemorySource;

class EgMemoryPageHandler : public mojom::MemoryPageHandler,
                            public content::WebContentsObserver {
 public:
  EgMemoryPageHandler(mojo::PendingReceiver<mojom::MemoryPageHandler> receiver,
                      mojo::PendingRemote<mojom::MemoryPage> page,
                      Profile* profile,
                      content::WebContents* web_contents,
                      std::unique_ptr<EgMemorySource> source);
  EgMemoryPageHandler(const EgMemoryPageHandler&) = delete;
  EgMemoryPageHandler& operator=(const EgMemoryPageHandler&) = delete;
  ~EgMemoryPageHandler() override;

  // mojom::MemoryPageHandler:
  void GetPageData(GetPageDataCallback callback) override;
  void FreeMemoryNow(FreeMemoryNowCallback callback) override;
  // The "How sleeping works" settings (build 6, R5). Each checks its range,
  // writes Local State, answers false when the value is out of range or the
  // pref can't be set (missing or managed), and then pushes fresh numbers.
  void SetBudgetMb(uint32_t mb, SetBudgetMbCallback callback) override;
  void SetAwakeCap(uint32_t cap, SetAwakeCapCallback callback) override;
  void SetIdleSleepMin(uint32_t minutes,
                       SetIdleSleepMinCallback callback) override;
  void SetNeverSleepPinned(bool never,
                           SetNeverSleepPinnedCallback callback) override;

  // content::WebContentsObserver:
  void OnVisibilityChanged(content::Visibility visibility) override;

 private:
  // Sends a fresh snapshot to the page (source event, timer, after
  // FreeMemoryNow, on show). Does nothing while the tab is hidden.
  void PushPageData();
  // Fallback timer tick: switches to the policy's events once it exists.
  void OnTimer();
  // Starts the fallback timer unless the source pushes or the tab is hidden.
  void UpdateTimer();
  void OnPushSnapshot(mojom::MemoryPageDataPtr data);
  // Writes an int Local State pref in [min, max]; false when out of range
  // or not user-modifiable.
  bool SetLocalStateInt(const char* path, uint32_t value, int min, int max);

  mojo::Receiver<mojom::MemoryPageHandler> receiver_;
  mojo::Remote<mojom::MemoryPage> page_;
  const raw_ptr<Profile> profile_;
  std::unique_ptr<EgMemorySource> source_;
  // Why a timer owned here: it stops when the tab closes (the handler goes
  // away with the WebUI), so the push can never outlive the page (R7).
  base::RepeatingTimer push_timer_;
  base::OneShotTimer after_free_timer_;
  bool source_pushes_ = false;
  bool visible_ = true;
  // Why: one "Free memory now" per 2 s, so a held key or a script cannot
  // run discards in a loop.
  base::TimeTicks last_free_;
  base::WeakPtrFactory<EgMemoryPageHandler> weak_factory_{this};
};

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_PAGE_HANDLER_H_
