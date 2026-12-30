/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for Xenon (Electro Global, 2026): moved from
 * brave/components/brave_shields/core/common/adblock/ to chrome/browser/eg/shields/.
 */

#ifndef CHROME_BROWSER_EG_SHIELDS_RESOLVER_ADBLOCK_DOMAIN_RESOLVER_H_
#define CHROME_BROWSER_EG_SHIELDS_RESOLVER_ADBLOCK_DOMAIN_RESOLVER_H_

#include <stdint.h>

#include <string>

namespace adblock {

struct DomainPosition;

DomainPosition resolve_domain_position(const std::string& host);

}  // namespace adblock

#endif  // CHROME_BROWSER_EG_SHIELDS_RESOLVER_ADBLOCK_DOMAIN_RESOLVER_H_
