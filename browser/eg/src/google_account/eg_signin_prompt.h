// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The one-time Google sign-in tab of an imported profile (B6-D11, R3). UI
// side: kept out of the Google account service, which is in
// //chrome/browser:core deps and must not depend on //chrome/browser/ui.

#ifndef CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_SIGNIN_PROMPT_H_
#define CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_SIGNIN_PROMPT_H_

class BrowserWindowInterface;

namespace eg::google_account {

// Once the profile's cookie check is done: when the profile of `browser` was
// imported with a Google email, has no Google session cookie and never had
// the tab, marks it prompted and opens one foreground tab
// https://accounts.google.com/ServiceLogin?Email=<email>&continue=<Gmail>
// in the profile's tabbed window. Normal windows only. UI thread.
void MaybeShowSignInPrompt(BrowserWindowInterface* browser);

// Calls MaybeShowSignInPrompt() for every browser window created from now
// on. Called by StartupBrowserCreatorImpl::Launch() (the launch of every
// profile window, also from the profile picker); safe to call again.
void StartSignInPromptWatcher();

}  // namespace eg::google_account

#endif  // CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_SIGNIN_PROMPT_H_
