// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The "Shortcuts" row of chrome://eg-newtab (B6-D7): the per-profile list
// pref eg.ntp.shortcuts, a list of {"title", "url"} dicts. Pure functions
// over base::ListValue so the rules are unit tested without a browser. The
// page handler copies the pref, calls one of these and writes the copy back
// only when it returns true.

#ifndef CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NTP_SHORTCUTS_H_
#define CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NTP_SHORTCUTS_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"
#include "url/gurl.h"

namespace eg::webui {

inline constexpr char kNtpShortcutTitleKey[] = "title";
inline constexpr char kNtpShortcutUrlKey[] = "url";
// Longest title kept, in UTF-16 code units (what the page counts).
inline constexpr size_t kNtpShortcutTitleMaxChars = 100;

struct NtpShortcut {
  NtpShortcut();
  NtpShortcut(std::string title, std::string url);
  NtpShortcut(const NtpShortcut&);
  NtpShortcut& operator=(const NtpShortcut&);
  NtpShortcut(NtpShortcut&&);
  NtpShortcut& operator=(NtpShortcut&&);
  ~NtpShortcut();

  std::string title;
  // Canonical spec (GURL::spec()), http or https only.
  std::string url;
};

// The URL a shortcut may hold: a valid http or https URL, or nullopt
// (javascript:, chrome://, file:, data: and anything unparsable).
std::optional<GURL> ParseShortcutUrl(std::string_view url);

// Whitespace trimmed and collapsed, at most kNtpShortcutTitleMaxChars; an
// empty result becomes the URL's host.
std::string CleanShortcutTitle(std::string_view title, const GURL& url);

// Every valid entry of `list` in order: entries that are not dicts, lack a
// key or hold a URL ParseShortcutUrl() refuses are skipped, as are repeats of
// a URL; at most kNtpShortcutsMax entries. A hand-edited pref never blanks
// the row.
std::vector<NtpShortcut> ReadShortcuts(const base::ListValue& list);

// True if `list` holds a valid shortcut for `url` (canonical comparison).
bool HasShortcut(const base::ListValue& list, const GURL& url);

// Appends a shortcut. False (and `list` unchanged) when the URL is refused,
// already in the list, or the list already has kNtpShortcutsMax entries.
// On success `list` is rewritten in canonical form.
bool AddShortcut(base::ListValue& list,
                 std::string_view title,
                 std::string_view url);

// Replaces the shortcut for `old_url` in place. False when `old_url` is not
// in the list, `url` is refused, or `url` is another shortcut's URL.
bool UpdateShortcut(base::ListValue& list,
                    std::string_view old_url,
                    std::string_view title,
                    std::string_view url);

// Removes the shortcut for `url`. False when it is not in the list.
bool RemoveShortcut(base::ListValue& list, std::string_view url);

// Moves the shortcut for `url` to `new_index`, clamped to the last slot.
// False when `url` is not in the list.
bool MoveShortcut(base::ListValue& list, std::string_view url, size_t new_index);

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NTP_SHORTCUTS_H_
