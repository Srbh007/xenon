// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/newtab/eg_ntp_shortcuts.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "url/gurl.h"

namespace eg::webui {

namespace {

constexpr size_t kMaxShortcuts =
    static_cast<size_t>(eg::pref_names::kNtpShortcutsMax);

// Why a limit on the raw input: a URL longer than this is never a shortcut
// the owner typed, and GURL parsing of huge strings is wasted work.
constexpr size_t kMaxUrlBytes = 2048;

bool IsLeadSurrogate(char16_t c) {
  return (c & 0xFC00) == 0xD800;
}

base::ListValue Write(const std::vector<NtpShortcut>& shortcuts) {
  base::ListValue list;
  for (const NtpShortcut& shortcut : shortcuts) {
    base::DictValue dict;
    dict.Set(kNtpShortcutTitleKey, shortcut.title);
    dict.Set(kNtpShortcutUrlKey, shortcut.url);
    list.Append(std::move(dict));
  }
  return list;
}

std::vector<NtpShortcut>::iterator Find(std::vector<NtpShortcut>& shortcuts,
                                        const GURL& url) {
  return std::ranges::find(shortcuts, url.spec(), &NtpShortcut::url);
}

}  // namespace

NtpShortcut::NtpShortcut() = default;
NtpShortcut::NtpShortcut(std::string title, std::string url)
    : title(std::move(title)), url(std::move(url)) {}
NtpShortcut::NtpShortcut(const NtpShortcut&) = default;
NtpShortcut& NtpShortcut::operator=(const NtpShortcut&) = default;
NtpShortcut::NtpShortcut(NtpShortcut&&) = default;
NtpShortcut& NtpShortcut::operator=(NtpShortcut&&) = default;
NtpShortcut::~NtpShortcut() = default;

std::optional<GURL> ParseShortcutUrl(std::string_view url) {
  if (url.empty() || url.size() > kMaxUrlBytes) {
    return std::nullopt;
  }
  GURL gurl(base::TrimWhitespaceASCII(url, base::TRIM_ALL));
  // Why http/https only: javascript:, data:, file: and chrome:// links on a
  // page anyone can click are an attack surface (B6 rules, URLs checked in
  // C++).
  if (!gurl.is_valid() || !gurl.SchemeIsHTTPOrHTTPS() || gurl.host().empty()) {
    return std::nullopt;
  }
  return gurl;
}

std::string CleanShortcutTitle(std::string_view title, const GURL& url) {
  std::u16string text =
      base::CollapseWhitespace(base::UTF8ToUTF16(title), true);
  if (text.size() > kNtpShortcutTitleMaxChars) {
    text.resize(kNtpShortcutTitleMaxChars);
    // Why: cutting between the two halves of a surrogate pair would leave
    // an unpaired half, which UTF-8 cannot hold.
    if (!text.empty() && IsLeadSurrogate(text.back())) {
      text.pop_back();
    }
  }
  text = std::u16string(base::TrimWhitespace(text, base::TRIM_ALL));
  if (text.empty()) {
    return std::string(url.host());
  }
  return base::UTF16ToUTF8(text);
}

std::vector<NtpShortcut> ReadShortcuts(const base::ListValue& list) {
  std::vector<NtpShortcut> shortcuts;
  for (const base::Value& value : list) {
    if (shortcuts.size() >= kMaxShortcuts) {
      break;
    }
    const base::DictValue* dict = value.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* url = dict->FindString(kNtpShortcutUrlKey);
    if (!url) {
      continue;
    }
    std::optional<GURL> gurl = ParseShortcutUrl(*url);
    if (!gurl || std::ranges::contains(shortcuts, gurl->spec(),
                                       &NtpShortcut::url)) {
      continue;
    }
    const std::string* title = dict->FindString(kNtpShortcutTitleKey);
    shortcuts.emplace_back(
        CleanShortcutTitle(title ? std::string_view(*title) : "", *gurl),
        gurl->spec());
  }
  return shortcuts;
}

bool HasShortcut(const base::ListValue& list, const GURL& url) {
  if (!url.is_valid()) {
    return false;
  }
  std::vector<NtpShortcut> shortcuts = ReadShortcuts(list);
  return Find(shortcuts, url) != shortcuts.end();
}

bool AddShortcut(base::ListValue& list,
                 std::string_view title,
                 std::string_view url) {
  std::optional<GURL> gurl = ParseShortcutUrl(url);
  if (!gurl) {
    return false;
  }
  std::vector<NtpShortcut> shortcuts = ReadShortcuts(list);
  if (shortcuts.size() >= kMaxShortcuts ||
      Find(shortcuts, *gurl) != shortcuts.end()) {
    return false;
  }
  shortcuts.emplace_back(CleanShortcutTitle(title, *gurl), gurl->spec());
  list = Write(shortcuts);
  return true;
}

bool UpdateShortcut(base::ListValue& list,
                    std::string_view old_url,
                    std::string_view title,
                    std::string_view url) {
  std::optional<GURL> old_gurl = ParseShortcutUrl(old_url);
  std::optional<GURL> gurl = ParseShortcutUrl(url);
  if (!old_gurl || !gurl) {
    return false;
  }
  std::vector<NtpShortcut> shortcuts = ReadShortcuts(list);
  auto it = Find(shortcuts, *old_gurl);
  if (it == shortcuts.end()) {
    return false;
  }
  if (*gurl != *old_gurl && Find(shortcuts, *gurl) != shortcuts.end()) {
    return false;
  }
  it->title = CleanShortcutTitle(title, *gurl);
  it->url = gurl->spec();
  list = Write(shortcuts);
  return true;
}

bool RemoveShortcut(base::ListValue& list, std::string_view url) {
  std::optional<GURL> gurl = ParseShortcutUrl(url);
  if (!gurl) {
    return false;
  }
  std::vector<NtpShortcut> shortcuts = ReadShortcuts(list);
  auto it = Find(shortcuts, *gurl);
  if (it == shortcuts.end()) {
    return false;
  }
  shortcuts.erase(it);
  list = Write(shortcuts);
  return true;
}

bool MoveShortcut(base::ListValue& list,
                  std::string_view url,
                  size_t new_index) {
  std::optional<GURL> gurl = ParseShortcutUrl(url);
  if (!gurl) {
    return false;
  }
  std::vector<NtpShortcut> shortcuts = ReadShortcuts(list);
  auto it = Find(shortcuts, *gurl);
  if (it == shortcuts.end()) {
    return false;
  }
  NtpShortcut moved = std::move(*it);
  shortcuts.erase(it);
  const size_t index = std::min(new_index, shortcuts.size());
  shortcuts.insert(
      std::next(shortcuts.begin(), static_cast<std::ptrdiff_t>(index)),
      std::move(moved));
  list = Write(shortcuts);
  return true;
}

}  // namespace eg::webui
