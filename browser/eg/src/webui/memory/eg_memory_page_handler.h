// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-memory (P3-17): eg.mojom.MemoryPageHandler.
// One GetPageData() on load (rule W2); afterwards the browser pushes new
// numbers to the page (on each EgMemoryPolicy update, or every 10 s when the
// policy does not run), so the page never polls.

#ifndef CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_PAGE_HANDLER_H_

#include <cstdint>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class Profile;

namespace eg {

class EgMemorySource;

class EgMemoryPageHandler : public mojom::MemoryPageHandler {
 public:
  EgMemoryPageHandler(mojo::PendingReceiver<mojom::MemoryPageHandler> receiver,
                      mojo::PendingRemote<mojom::MemoryPage> page,
                      Profile* profile,
                      std::unique_ptr<EgMemorySource> source);
  EgMemoryPageHandler(const EgMemoryPageHandler&) = delete;
  EgMemoryPageHandler& operator=(const EgMemoryPageHandler&) = delete;
  ~EgMemoryPageHandler() override;

  // mojom::MemoryPageHandler:
  void GetPageData(GetPageDataCallback callback) override;
  void FreeMemoryNow(FreeMemoryNowCallback callback) override;

 private:
  // Sends a fresh snapshot to the page (timer and after FreeMemoryNow).
  void PushPageData();
  void OnPushSnapshot(mojom::MemoryPageDataPtr data);

  mojo::Receiver<mojom::MemoryPageHandler> receiver_;
  mojo::Remote<mojom::MemoryPage> page_;
  const raw_ptr<Profile> profile_;
  std::unique_ptr<EgMemorySource> source_;
  // Why a timer owned here: it stops when the tab closes (the handler goes
  // away with the WebUI), so the push can never outlive the page (R7).
  base::RepeatingTimer push_timer_;
  base::OneShotTimer after_free_timer_;
  base::WeakPtrFactory<EgMemoryPageHandler> weak_factory_{this};
};

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_PAGE_HANDLER_H_
