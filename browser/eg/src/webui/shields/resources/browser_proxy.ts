// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Mojo connection of chrome://eg-shields (P3-17): one factory call makes the
// handler and the page receiver. Tests swap the instance with setInstance().

import {ShieldsPageCallbackRouter, ShieldsPageHandlerFactory, ShieldsPageHandlerRemote} from './eg_pages.mojom-webui.js';
import type {ShieldsPageHandlerInterface} from './eg_pages.mojom-webui.js';

export class ShieldsBrowserProxy {
  handler: ShieldsPageHandlerInterface;
  callbackRouter: ShieldsPageCallbackRouter;

  constructor(
      handler: ShieldsPageHandlerInterface,
      callbackRouter: ShieldsPageCallbackRouter) {
    this.handler = handler;
    this.callbackRouter = callbackRouter;
  }

  static getInstance(): ShieldsBrowserProxy {
    if (!instance) {
      const handler = new ShieldsPageHandlerRemote();
      const callbackRouter = new ShieldsPageCallbackRouter();
      ShieldsPageHandlerFactory.getRemote().createShieldsPageHandler(
          callbackRouter.$.bindNewPipeAndPassRemote(),
          handler.$.bindNewPipeAndPassReceiver());
      instance = new ShieldsBrowserProxy(handler, callbackRouter);
    }
    return instance;
  }

  static setInstance(proxy: ShieldsBrowserProxy) {
    instance = proxy;
  }
}

let instance: ShieldsBrowserProxy|null = null;
