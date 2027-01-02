// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/settings/settings_eg_handler.h"

#include <optional>
#include <string>

#include "base/check.h"
#include "base/check_op.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/settings/eg_theme_settings.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"

namespace eg {

namespace {

namespace pn = ::eg::pref_names;

constexpr char kChangedEvent[] = "eg-theme-settings-changed";
constexpr char kLeakCheckChangedEvent[] = "eg-leak-check-changed";
constexpr const char* kLeakCheckPref =
    password_manager::prefs::kPasswordLeakDetectionEnabled;

ThemeService::BrowserColorScheme ToColorScheme(const std::string& mode) {
  if (mode == pn::kThemeModeLight) {
    return ThemeService::BrowserColorScheme::kLight;
  }
  if (mode == pn::kThemeModeDark) {
    return ThemeService::BrowserColorScheme::kDark;
  }
  return ThemeService::BrowserColorScheme::kSystem;
}

PrefService* LocalState() {
  return g_browser_process ? g_browser_process->local_state() : nullptr;
}

}  // namespace

SettingsEgHandler::SettingsEgHandler(Profile* profile) : profile_(profile) {
  DCHECK(profile_);
}

SettingsEgHandler::~SettingsEgHandler() = default;

void SettingsEgHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "egGetThemeSettings",
      base::BindRepeating(&SettingsEgHandler::HandleGetThemeSettings,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "egSetThemeSettings",
      base::BindRepeating(&SettingsEgHandler::HandleSetThemeSettings,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "egGetLeakCheck",
      base::BindRepeating(&SettingsEgHandler::HandleGetLeakCheck,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "egSetLeakCheck",
      base::BindRepeating(&SettingsEgHandler::HandleSetLeakCheck,
                          base::Unretained(this)));
}

void SettingsEgHandler::OnJavascriptAllowed() {
  // Why observe while the page can hear it: changes come from other Settings
  // windows and profiles too (W2: events, never polling).
  base::RepeatingClosure changed = base::BindRepeating(
      &SettingsEgHandler::OnThemePrefChanged, base::Unretained(this));
  if (PrefService* local_state = LocalState()) {
    local_state_registrar_.Init(local_state);
    local_state_registrar_.Add(pn::kThemeMode, changed);
    local_state_registrar_.Add(pn::kThemeDensity, changed);
    local_state_registrar_.Add(pn::kThemeRadius, changed);
    local_state_registrar_.Add(pn::kThemeFontScale, changed);
  }
  profile_registrar_.Init(profile_->GetPrefs());
  profile_registrar_.Add(pn::kThemeAccent, changed);
  profile_registrar_.Add(pn::kToolbarButtons, changed);
  profile_registrar_.Add(
      kLeakCheckPref,
      base::BindRepeating(&SettingsEgHandler::OnLeakCheckPrefChanged,
                          base::Unretained(this)));
}

void SettingsEgHandler::OnJavascriptDisallowed() {
  local_state_registrar_.RemoveAll();
  profile_registrar_.RemoveAll();
}

void SettingsEgHandler::HandleGetThemeSettings(const base::ListValue& args) {
  CHECK_EQ(1u, args.size());
  AllowJavascript();
  PrefService* local_state = LocalState();
  if (!local_state) {
    RejectJavascriptCallback(args[0], base::Value());
    return;
  }
  ResolveJavascriptCallback(
      args[0], ThemeSettingsToDict(
                   ReadThemeSettings(*local_state, *profile_->GetPrefs())));
}

void SettingsEgHandler::HandleSetThemeSettings(const base::ListValue& args) {
  CHECK_EQ(2u, args.size());
  AllowJavascript();
  PrefService* local_state = LocalState();
  const base::DictValue* dict = args[1].GetIfDict();
  std::optional<ThemeSettings> after =
      dict ? ThemeSettingsFromDict(*dict) : std::nullopt;
  if (!local_state || !after) {
    // Why log: the page only sends values it offers, so this means a bug or
    // a stale page, worth seeing in the log.
    LOG(WARNING) << "egSetThemeSettings: rejected an invalid ThemeSettings";
    ResolveJavascriptCallback(args[0], base::Value(false));
    return;
  }
  ThemeSettings before = ReadThemeSettings(*local_state, *profile_->GetPrefs());
  WriteThemeSettings(*after, *local_state, *profile_->GetPrefs());
  ApplyNativeTheme(before, *after);
  ResolveJavascriptCallback(args[0], base::Value(true));
}

void SettingsEgHandler::OnThemePrefChanged() {
  PrefService* local_state = LocalState();
  if (!local_state || !IsJavascriptAllowed()) {
    return;
  }
  FireWebUIListener(kChangedEvent,
                    ThemeSettingsToDict(ReadThemeSettings(
                        *local_state, *profile_->GetPrefs())));
}

base::DictValue SettingsEgHandler::LeakCheckState() {
  const PrefService* prefs = profile_->GetPrefs();
  // Why "managed": a policy-set value shows as a locked toggle, not as one
  // that silently snaps back.
  return base::DictValue()
      .Set("enabled", prefs->GetBoolean(kLeakCheckPref))
      .Set("managed", !prefs->IsUserModifiablePreference(kLeakCheckPref));
}

void SettingsEgHandler::HandleGetLeakCheck(const base::ListValue& args) {
  CHECK_EQ(1u, args.size());
  AllowJavascript();
  ResolveJavascriptCallback(args[0], LeakCheckState());
}

void SettingsEgHandler::HandleSetLeakCheck(const base::ListValue& args) {
  CHECK_EQ(1u, args.size());
  PrefService* prefs = profile_->GetPrefs();
  std::optional<bool> enabled = args[0].GetIfBool();
  if (!enabled || !prefs->IsUserModifiablePreference(kLeakCheckPref)) {
    LOG(WARNING) << "egSetLeakCheck: ignored (bad value or managed pref)";
    return;
  }
  prefs->SetBoolean(kLeakCheckPref, *enabled);
}

void SettingsEgHandler::OnLeakCheckPrefChanged() {
  if (IsJavascriptAllowed()) {
    FireWebUIListener(kLeakCheckChangedEvent, LeakCheckState());
  }
}

void ApplyNativeTheme(const ThemeSettings& before,
                      const ThemeSettings& after) {
  if (after.mode != before.mode && g_browser_process &&
      g_browser_process->profile_manager()) {
    // Why every loaded profile: eg.theme.mode is one Local State value for
    // the whole browser, while Chromium keeps the colour scheme per profile.
    const ThemeService::BrowserColorScheme scheme = ToColorScheme(after.mode);
    for (Profile* loaded :
         g_browser_process->profile_manager()->GetLoadedProfiles()) {
      ThemeService* theme = ThemeServiceFactory::GetForProfile(loaded);
      if (theme && theme->GetBrowserColorScheme() != scheme) {
        theme->SetBrowserColorScheme(scheme);
      }
    }
  }
}

void AddSettingsEgStrings(content::WebUIDataSource* html_source) {
  // Why literal strings: Xenon's UI text is English for now; moving them to a
  // .grdp later changes only this function.
  static constexpr struct {
    const char* name;
    const char16_t* value;
  } kStrings[] = {
      {"egPageTitle", u"Xenon"},
      {"egPagesProfiles", u"Profiles"},
      {"egPagesProfilesSub", u"Colours, groups and link rules"},
      {"egPagesMemory", u"Memory"},
      {"egPagesMemorySub", u"Sleeping tabs and the RAM budget"},
      {"egPagesShields", u"Shields"},
      {"egPagesShieldsSub", u"Ad and tracker blocking, per site"},
      {"egPagesAccount", u"Account and backup"},
      {"egPagesAccountSub", u"Sync and .egbak backups"},
      {"egPagesWelcome", u"Import from Chrome"},
      {"egPagesWelcomeSub", u"Bring in Chrome profiles, passwords and tabs"},
      {"egAppearanceTitle", u"Appearance"},
      {"egThemeMode", u"Mode"},
      {"egThemeModeSystem", u"Match Windows"},
      {"egThemeModeLight", u"Light"},
      {"egThemeModeDark", u"Dark"},
      {"egThemeAccent", u"Accent colour"},
      {"egThemeAccentReset", u"Reset"},
      {"egThemeDensity", u"Density"},
      {"egThemeDensityComfortable", u"Comfortable"},
      {"egThemeDensityCompact", u"Compact"},
      {"egThemeRadius", u"Corners"},
      {"egThemeRadiusNormal", u"Normal"},
      {"egThemeRadiusSharp", u"Sharp"},
      {"egThemeRadiusRound", u"Round"},
      {"egThemeFontScale", u"Font size"},
      {"egToolbarButtons", u"Toolbar buttons"},
      {"egToolbarRamMeter", u"RAM meter"},
      {"egToolbarShields", u"Shields"},
      {"egToolbarProfiles", u"Profiles"},
      {"egToolbarDownloads", u"Downloads"},
      {"egPasswordsTitle", u"Passwords"},
      {"egLeakCheck", u"Warn me if a password was found in a data breach"},
      {"egLeakCheckSub",
       u"Only the first 5 characters of a hash of the password leave this "
       u"PC"},
      {"egThemeLoading", u"Loading\u2026"},
      {"egThemeLoadFailed", u"Couldn't load the appearance settings."},
      {"egThemeSaveFailed", u"Couldn't save that change. Try again."},
  };
  for (const auto& entry : kStrings) {
    html_source->AddString(entry.name, entry.value);
  }
  html_source->AddString("egThemeAccentDefault", pn::kThemeAccentDefault);
}

}  // namespace eg
