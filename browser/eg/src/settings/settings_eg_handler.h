// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://settings/eg (P2-16): the Xenon section and its
// Appearance card. It reads and writes ThemeSettings and makes a change show
// at once in every window.

#ifndef CHROME_BROWSER_EG_SETTINGS_SETTINGS_EG_HANDLER_H_
#define CHROME_BROWSER_EG_SETTINGS_SETTINGS_EG_HANDLER_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_service_observer.h"
#include "content/public/browser/web_ui_message_handler.h"

class Profile;

namespace content {
class WebUIDataSource;
}  // namespace content

namespace eg {

struct ThemeSettings;

// The SettingsEgHandler of architecture section 5.1, as a Settings message
// handler (chrome.send) rather than a Mojo interface: chrome://settings binds
// no EG Mojo factory, and a message handler needs no edit to the interface
// binders. Its messages carry the eg.mojom.SettingsEgHandler methods:
//   "egGetThemeSettings" -> ThemeSettings dict (the one call on load, W2)
//   "egSetThemeSettings"(dict) -> bool (false: out of range, nothing saved)
// and the "eg-theme-settings-changed" event is SettingsEgPage's
// OnThemeSettingsChanged. It also carries the leaked-password warning toggle
// (password_manager::prefs::kPasswordLeakDetectionEnabled), whose Chromium
// row Helium's remove-uneeded-ui.patch deleted; the check itself is the
// private HIBP lookup (P5-04):
//   "egGetLeakCheck" -> {enabled, managed}
//   "egSetLeakCheck"(bool), then the "eg-leak-check-changed" event.
// Build 6 (L17) adds the "Use my Google account name and photo" switch
// (eg::pref_names::kGoogleAccountEnabled, read by the Google account
// service) and the default search engine segment:
//   "getGoogleAccountSetting" -> {enabled, managed}
//   "setGoogleAccountSetting"(bool), then "googleAccountSettingChanged"
//   "egGetSearchEngine" -> {id: "google" | "bing" | "other", managed,
//                           loaded}
//   "egSetSearchEngine"("google" | "bing"), then "eg-search-engine-changed"
class SettingsEgHandler : public content::WebUIMessageHandler,
                          public TemplateURLServiceObserver {
 public:
  explicit SettingsEgHandler(Profile* profile);
  SettingsEgHandler(const SettingsEgHandler&) = delete;
  SettingsEgHandler& operator=(const SettingsEgHandler&) = delete;
  ~SettingsEgHandler() override;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;
  void OnJavascriptAllowed() override;
  void OnJavascriptDisallowed() override;

  // TemplateURLServiceObserver:
  void OnTemplateURLServiceChanged() override;
  void OnTemplateURLServiceShuttingDown() override;

 private:
  void HandleGetThemeSettings(const base::ListValue& args);
  void HandleSetThemeSettings(const base::ListValue& args);
  void HandleGetLeakCheck(const base::ListValue& args);
  void HandleSetLeakCheck(const base::ListValue& args);
  base::DictValue LeakCheckState();
  void OnLeakCheckPrefChanged();
  void HandleGetGoogleAccountSetting(const base::ListValue& args);
  void HandleSetGoogleAccountSetting(const base::ListValue& args);
  base::DictValue GoogleAccountState();
  void OnGoogleAccountPrefChanged();
  void HandleGetSearchEngine(const base::ListValue& args);
  void HandleSetSearchEngine(const base::ListValue& args);
  // {id, managed, loaded} of the profile's default search engine; id is "other"
  // while the engine list is still loading or for any engine but Google
  // and Bing.
  base::DictValue SearchEngineState();
  // Sends the current prefs to the page after a change made anywhere (this
  // window, another Settings window or another profile).
  void OnThemePrefChanged();

  raw_ptr<Profile> profile_;
  PrefChangeRegistrar local_state_registrar_;
  PrefChangeRegistrar profile_registrar_;
  base::ScopedObservation<TemplateURLService, TemplateURLServiceObserver>
      template_url_observation_{this};
};

// Applies `after` to the native UI: mode (Local State) goes to every loaded
// profile's ThemeService, which redraws their windows at once. Only a mode
// that differs from `before` is applied, so a save never resets a scheme the
// user picked in Chromium's own Appearance page. The accent is not pushed
// into ThemeService: a user colour there would replace the Xenon token look
// with a Material palette. It reaches the EG pages through the pref; the
// native kColorEgAccent needs the colour mixer to read it (lane 19 / P2-05
// follow-up). Density, radius and font scale are read by the EG pages.
void ApplyNativeTheme(const ThemeSettings& before, const ThemeSettings& after);

// Adds the strings of the Xenon section to chrome://settings.
void AddSettingsEgStrings(content::WebUIDataSource* html_source);

}  // namespace eg

#endif  // CHROME_BROWSER_EG_SETTINGS_SETTINGS_EG_HANDLER_H_
