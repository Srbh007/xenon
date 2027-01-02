// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/password_manager/core/browser/leak_detection/eg/eg_hibp_leak_check.h"

#include <algorithm>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/types/expected.h"
#include "components/password_manager/core/browser/leak_detection/eg/eg_hibp_range.h"
#include "components/password_manager/core/browser/leak_detection/leak_detection_types.h"
#include "components/password_manager/core/browser/password_form.h"
#include "net/base/load_flags.h"
#include "net/http/http_response_headers.h"
#include "net/http/http_status_code.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

namespace eg::passwords {

namespace {

using password_manager::IsLeaked;
using password_manager::LeakDetectionError;

// Why 10 s (R7): the check runs after a sign-in and only shows a warning, so
// a slow server must not keep a request open; there is no retry.
constexpr base::TimeDelta kTimeout = base::Seconds(10);
// A padded reply is about 800-1000 lines of 40 bytes; 1 MB leaves room
// without letting a broken server use much memory.
constexpr size_t kMaxBodyBytes = 1024 * 1024;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("eg_hibp_leak_check", R"(
        semantics {
          sender: "Xenon leaked-password check"
          description:
            "Checks whether a password the user just signed in with appears "
            "in the Have I Been Pwned list of leaked passwords. Only the "
            "first 5 hex characters of the password's SHA-1 hash are sent "
            "(k-anonymity); the reply lists every known hash suffix with "
            "that prefix and the match is made on the PC."
          trigger:
            "The user signs in or saves a password on a site while the "
            "'warn about leaked passwords' setting is on."
          internal {
            contacts {
              owners: "xenon-team"
            }
          }
          user_data {
            type: OTHER
          }
          data:
            "The first 5 hex characters of the SHA-1 hash of the password. "
            "No username, cookies or credentials."
          destination: OTHER
          destination_other: "api.pwnedpasswords.com (Have I Been Pwned)."
          last_reviewed: "2027-01-01"
        }
        policy {
          cookies_allowed: NO
          setting:
            "Settings > Xenon > Passwords > 'Warn about leaked passwords' "
            "(the kPasswordLeakDetectionEnabled pref, on by default)."
          policy_exception_justification: "Not implemented."
        })");

}  // namespace

EgHibpLeakCheck::EgHibpLeakCheck(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory)
    : url_loader_factory_(std::move(url_loader_factory)) {}

EgHibpLeakCheck::~EgHibpLeakCheck() = default;

void EgHibpLeakCheck::Start(password_manager::LeakDetectionInitiator initiator,
                            const password_manager::PasswordForm& credentials,
                            LeakDetectionCallback callback) {
  DCHECK(!loader_);
  callback_ = std::move(callback);

  std::u16string utf16_password = credentials.password_value.value();
  std::string utf8_password = base::UTF16ToUTF8(utf16_password);
  HibpHash hash = HashPasswordForHibp(utf8_password);
  // Why: the plaintext copies are not needed once hashed.
  std::ranges::fill(utf16_password, u'\0');
  std::ranges::fill(utf8_password, '\0');

  auto request = std::make_unique<network::ResourceRequest>();
  request->url = HibpRangeUrl(hash.prefix);
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  // Why no cache: the prefix must not be written to the disk cache.
  request->load_flags = net::LOAD_DISABLE_CACHE;
  // Why padding: every reply is about the same size, so the traffic does not
  // hint at the prefix (HIBP range API option).
  request->headers.SetHeader("Add-Padding", "true");

  loader_ = network::SimpleURLLoader::Create(std::move(request),
                                             kTrafficAnnotation);
  loader_->SetTimeoutDuration(kTimeout);
  loader_->SetOnRedirectCallback(base::BindRepeating(
      &EgHibpLeakCheck::OnRedirect, weak_ptr_factory_.GetWeakPtr()));
  loader_->DownloadToString(
      url_loader_factory_.get(),
      base::BindOnce(&EgHibpLeakCheck::OnRangeResponse,
                     weak_ptr_factory_.GetWeakPtr(), std::move(hash.suffix)),
      kMaxBodyBytes);
}

void EgHibpLeakCheck::OnRangeResponse(std::string suffix,
                                      std::optional<std::string> body) {
  const int net_error = loader_->NetError();
  int response_code = 0;
  if (const network::mojom::URLResponseHead* head = loader_->ResponseInfo();
      head && head->headers) {
    response_code = head->headers->response_code();
  }
  loader_.reset();

  if (!body) {
    LOG(WARNING) << "EG leak check: HIBP range lookup failed, net error "
                 << net_error << ", HTTP " << response_code;
    LeakDetectionError error = LeakDetectionError::kNetworkError;
    if (response_code == net::HTTP_TOO_MANY_REQUESTS) {
      error = LeakDetectionError::kQuotaLimit;
    } else if (response_code != 0) {
      error = LeakDetectionError::kInvalidServerResponse;
    }
    // Why last: the owner may delete this check from inside the callback.
    std::move(callback_).Run(base::unexpected(error));
    return;
  }

  std::move(callback_).Run(IsLeaked(HibpRangeContains(*body, suffix)));
}

void EgHibpLeakCheck::OnRedirect(
    const GURL& url_before_redirect,
    const net::RedirectInfo& redirect_info,
    const network::mojom::URLResponseHead& response_head,
    std::vector<std::string>* removed_headers) {
  LOG(WARNING) << "EG leak check: HIBP range lookup redirected, not followed";
  // Why reset first: deleting the loader inside this callback is allowed and
  // stops the request; the owner may delete this check from the callback.
  loader_.reset();
  std::move(callback_).Run(
      base::unexpected(LeakDetectionError::kInvalidServerResponse));
}

}  // namespace eg::passwords
