// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) leaked-password check (P5-04, F28). Replaces Chromium's Google
// lookupSingleLeak request, which needs a Google account, with the Have I
// Been Pwned range lookup: one GET of the first 5 hex characters of the
// password's SHA-1, no cookies, no username. Created by
// LeakDetectionCheckFactoryImpl (passwords/leak-check-hibp.patch), so it runs
// only when the "warn about leaked passwords" setting
// (kPasswordLeakDetectionEnabled) is on and the profile is not off the record.

#ifndef COMPONENTS_PASSWORD_MANAGER_CORE_BROWSER_LEAK_DETECTION_EG_EG_HIBP_LEAK_CHECK_H_
#define COMPONENTS_PASSWORD_MANAGER_CORE_BROWSER_LEAK_DETECTION_EG_EG_HIBP_LEAK_CHECK_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "components/password_manager/core/browser/leak_detection/leak_detection_check.h"

class GURL;

namespace net {
struct RedirectInfo;
}  // namespace net

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
namespace mojom {
class URLResponseHead;
}  // namespace mojom
}  // namespace network

namespace eg::passwords {

class EgHibpLeakCheck : public password_manager::LeakDetectionCheck {
 public:
  explicit EgHibpLeakCheck(
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  ~EgHibpLeakCheck() override;

  // LeakDetectionCheck:
  void Start(password_manager::LeakDetectionInitiator initiator,
             const password_manager::PasswordForm& credentials,
             LeakDetectionCallback callback) override;

 private:
  // Why the suffix is bound here: it never leaves the PC and the password
  // itself is not kept after Start().
  void OnRangeResponse(std::string suffix, std::optional<std::string> body);

  // Why: a redirect could send the request to another host, so any redirect
  // ends the check with an error instead of being followed.
  void OnRedirect(const GURL& url_before_redirect,
                  const net::RedirectInfo& redirect_info,
                  const network::mojom::URLResponseHead& response_head,
                  std::vector<std::string>* removed_headers);

  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  LeakDetectionCallback callback_;
  base::WeakPtrFactory<EgHibpLeakCheck> weak_ptr_factory_{this};
};

}  // namespace eg::passwords

#endif  // COMPONENTS_PASSWORD_MANAGER_CORE_BROWSER_LEAK_DETECTION_EG_EG_HIBP_LEAK_CHECK_H_
