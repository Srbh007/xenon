// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The one Mojo connection of chrome://eg-profiles: the handler (calls) and
// the callback router (events from the browser, rule W2).

import {ProfilesPageCallbackRouter, ProfilesPageHandlerFactory, ProfilesPageHandlerRemote} from './eg_pages.mojom-webui.js';

export class ProfilesBrowserProxy {
  callbackRouter: ProfilesPageCallbackRouter;
  handler: ProfilesPageHandlerRemote;

  constructor() {
    this.callbackRouter = new ProfilesPageCallbackRouter();
    this.handler = new ProfilesPageHandlerRemote();
    ProfilesPageHandlerFactory.getRemote().createProfilesPageHandler(
        this.callbackRouter.$.bindNewPipeAndPassRemote(),
        this.handler.$.bindNewPipeAndPassReceiver());
  }

  static getInstance(): ProfilesBrowserProxy {
    return instance || (instance = new ProfilesBrowserProxy());
  }

  // Why: tests swap in a fake proxy.
  static setInstance(proxy: ProfilesBrowserProxy) {
    instance = proxy;
  }
}

let instance: ProfilesBrowserProxy|null = null;
