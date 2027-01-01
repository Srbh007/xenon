// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The one Mojo connection of chrome://eg-account: the handler (calls) and
// the callback router (events from the browser, rule W2).

import {AccountPageCallbackRouter, AccountPageHandlerFactory, AccountPageHandlerRemote} from './eg_account.mojom-webui.js';

export class AccountBrowserProxy {
  callbackRouter: AccountPageCallbackRouter;
  handler: AccountPageHandlerRemote;

  constructor() {
    this.callbackRouter = new AccountPageCallbackRouter();
    this.handler = new AccountPageHandlerRemote();
    AccountPageHandlerFactory.getRemote().createAccountPageHandler(
        this.callbackRouter.$.bindNewPipeAndPassRemote(),
        this.handler.$.bindNewPipeAndPassReceiver());
  }

  static getInstance(): AccountBrowserProxy {
    return instance || (instance = new AccountBrowserProxy());
  }

  // Why: tests swap in a fake proxy.
  static setInstance(proxy: AccountBrowserProxy) {
    instance = proxy;
  }
}

let instance: AccountBrowserProxy|null = null;
