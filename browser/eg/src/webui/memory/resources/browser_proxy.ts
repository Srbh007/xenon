// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Mojo connection of chrome://eg-memory (P3-17): one factory call makes the
// handler and the page receiver. Tests swap the instance with setInstance().

import {MemoryPageCallbackRouter, MemoryPageHandlerFactory, MemoryPageHandlerRemote} from './eg_pages.mojom-webui.js';
import type {MemoryPageHandlerInterface} from './eg_pages.mojom-webui.js';

export class MemoryBrowserProxy {
  handler: MemoryPageHandlerInterface;
  callbackRouter: MemoryPageCallbackRouter;

  constructor(
      handler: MemoryPageHandlerInterface,
      callbackRouter: MemoryPageCallbackRouter) {
    this.handler = handler;
    this.callbackRouter = callbackRouter;
  }

  static getInstance(): MemoryBrowserProxy {
    if (!instance) {
      const handler = new MemoryPageHandlerRemote();
      const callbackRouter = new MemoryPageCallbackRouter();
      MemoryPageHandlerFactory.getRemote().createMemoryPageHandler(
          callbackRouter.$.bindNewPipeAndPassRemote(),
          handler.$.bindNewPipeAndPassReceiver());
      instance = new MemoryBrowserProxy(handler, callbackRouter);
    }
    return instance;
  }

  static setInstance(proxy: MemoryBrowserProxy) {
    instance = proxy;
  }
}

let instance: MemoryBrowserProxy|null = null;
