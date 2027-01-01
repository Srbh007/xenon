// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon disk cache cap (P3-14, F50): each profile's HTTP cache is capped at
// eg.memory.profile_cache_mb (40 MB), and all profiles share
// eg.memory.total_cache_mb (2 GB), because the owner's disk is small.

#ifndef CHROME_BROWSER_EG_MEMORY_EG_CACHE_CAP_H_
#define CHROME_BROWSER_EG_MEMORY_EG_CACHE_CAP_H_

namespace eg::memory {

// Returns the HTTP cache size in bytes for a profile's NetworkContext, given
// Chromium's own size from prefs::kDiskCacheSize (0 means automatic). Called
// by ProfileNetworkContextService when a profile's network context is made.
int GetCappedHttpCacheSize(int chromium_disk_cache_size);

}  // namespace eg::memory

#endif  // CHROME_BROWSER_EG_MEMORY_EG_CACHE_CAP_H_
