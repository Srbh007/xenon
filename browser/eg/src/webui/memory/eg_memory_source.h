// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Where chrome://eg-memory gets its numbers (P3-17). The page handler talks
// only to this small interface. The default source uses lane 11's
// EgMemoryPolicy (P3-11) when it runs, and Chromium's own memory metrics
// when it does not (early startup, tests).

#ifndef CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_SOURCE_H_
#define CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_SOURCE_H_

#include <cstdint>
#include <memory>

#include "base/functional/callback.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"

class Profile;

namespace eg {

class EgMemorySource {
 public:
  using SnapshotCallback = base::OnceCallback<void(mojom::MemoryPageDataPtr)>;

  virtual ~EgMemorySource() = default;

  // Builds the page data. `current` is the profile that owns the page
  // (incognito for an incognito page); its original profile's entry gets
  // is_current. Sleeping tab titles and hosts are only those of tabs whose
  // own profile is exactly `current`; other profiles get numbers only.
  // Also fills the build 6 fields: shared_mb (total minus every profile's
  // renderers, B6-D25), awake_tab_count (tabs with a live main frame, all
  // profiles), and the sleep settings from Local State.
  // Runs `callback` on the calling sequence, possibly later (the memory
  // dump is asynchronous).
  virtual void GetSnapshot(Profile* current, SnapshotCallback callback) = 0;

  // Puts every background tab that may sleep to sleep and returns how many
  // slept. Never the active, pinned (while eg.memory.never_sleep_pinned is
  // on), audible or already sleeping tab.
  virtual uint32_t SleepBackgroundTabs() = 0;

  // Asks the source to run `on_changed` whenever it has new numbers.
  // Returns false when it cannot; the handler then refreshes on a timer.
  virtual bool SetOnChanged(base::RepeatingClosure on_changed) = 0;
};

// EgMemoryPolicy's snapshot and FreeMemoryNow() when the policy exists;
// otherwise the memory_instrumentation private footprint per process,
// renderers mapped to profiles, and discards through the tab lifecycle
// units.
std::unique_ptr<EgMemorySource> CreateDefaultMemorySource();

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_SOURCE_H_
