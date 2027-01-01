// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon hover-wake; see eg_hover_wake.h.

#include "chrome/browser/eg/memory/eg_hover_wake.h"

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/memory/eg_memory_budget.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"

namespace eg::memory {

namespace {

// One hover at a time: the mouse is over one tab in one window.
struct HoverWakeState {
  HoverWakeState() = default;
  ~HoverWakeState() = default;

  base::OneShotTimer timer;
  base::WeakPtr<content::WebContents> target;
};

HoverWakeState& State() {
  static base::NoDestructor<HoverWakeState> state;
  return *state;
}

// True for a tab that sleeps (discarded) or was restored without loading.
bool IsAsleep(content::WebContents* contents) {
  return contents->WasDiscarded() || contents->GetController().NeedsReload();
}

// Same steps as TabLifecycleUnit::Load(): ask for a reload, then load.
void WakeIfStillAsleep() {
  content::WebContents* contents = State().target.get();
  State().target.reset();
  if (!contents || !IsAsleep(contents)) {
    return;
  }
  contents->GetController().SetNeedsReload();
  contents->GetController().LoadIfNecessary();
}

int HoverWakeMs() {
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!local_state) {
    return pref_names::kMemoryHoverWakeMsDefault;
  }
  return ClampHoverWakeMs(
      local_state->GetInteger(pref_names::kMemoryHoverWakeMs));
}

}  // namespace

void OnTabHoverChanged(content::WebContents* hovered) {
  HoverWakeState& state = State();
  state.timer.Stop();
  state.target.reset();
  if (!hovered || !IsAsleep(hovered)) {
    return;
  }
  const int ms = HoverWakeMs();
  if (ms <= 0) {
    // 0 turns hover-wake off.
    return;
  }
  state.target = hovered->GetWeakPtr();
  state.timer.Start(FROM_HERE, base::Milliseconds(ms),
                    base::BindOnce(&WakeIfStillAsleep));
}

}  // namespace eg::memory
