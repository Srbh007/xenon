// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields_ui/eg_shields_blocked_count.h"

#include <utility>

#include "base/no_destructor.h"
#include "content/public/browser/browser_thread.h"

namespace eg::shields_ui {

namespace {

// Why NoDestructor: a function-local static with no exit-time destructor,
// as Chromium style requires for globals.
BlockedCountProvider& Provider() {
  static base::NoDestructor<BlockedCountProvider> provider;
  return *provider;
}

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

}  // namespace eg::shields_ui
