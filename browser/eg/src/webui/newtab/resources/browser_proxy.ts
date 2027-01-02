// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The one Mojo connection of chrome://eg-newtab: the handler (calls) and the
// callback router (events from the browser, rule W2). The Google bar
// (google_bar.ts, profile_menu.ts) shares it through getInstance().

import {NewTabPageCallbackRouter, NewTabPageHandlerFactory, NewTabPageHandlerRemote} from './eg_pages.mojom-webui.js';

export class NewTabBrowserProxy {
  callbackRouter: NewTabPageCallbackRouter;
  handler: NewTabPageHandlerRemote;

  constructor() {
    this.callbackRouter = new NewTabPageCallbackRouter();
    this.handler = new NewTabPageHandlerRemote();
    NewTabPageHandlerFactory.getRemote().createNewTabPageHandler(
        this.callbackRouter.$.bindNewPipeAndPassRemote(),
        this.handler.$.bindNewPipeAndPassReceiver());
  }

  static getInstance(): NewTabBrowserProxy {
    return instance || (instance = new NewTabBrowserProxy());
  }

  // Why: tests swap in a fake proxy.
  static setInstance(proxy: NewTabBrowserProxy) {
    instance = proxy;
  }
}

let instance: NewTabBrowserProxy|null = null;
