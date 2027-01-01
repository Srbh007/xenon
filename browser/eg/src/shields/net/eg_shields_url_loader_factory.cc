// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/net/eg_shields_url_loader_factory.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "chrome/browser/eg/shields/eg_adblock_service.h"
#include "chrome/browser/eg/shields/net/eg_shields_blocked_counter.h"
#include "chrome/browser/eg/shields/net/eg_shields_request_policy.h"
#include "chrome/browser/eg/shields/net/eg_shields_site_mode.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/render_frame_host.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/system/data_pipe.h"
#include "net/base/data_url.h"
#include "net/base/isolation_info.h"
#include "net/base/net_errors.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/content_security_policy/content_security_policy.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "services/network/public/mojom/early_hints.mojom.h"
#include "services/network/public/mojom/parsed_headers.mojom.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace eg::shields {

namespace {

using FactoryType = content::ContentBrowserClient::URLLoaderFactoryType;

// Passes every client call through and adds the $csp directives to the
// document response, both to the raw headers and to the parsed policies the
// browser enforces (the network service parsed the headers before us).
// Deletes itself when either pipe closes.
class CspInjectingClient : public network::mojom::URLLoaderClient {
 public:
  static mojo::PendingRemote<network::mojom::URLLoaderClient> Wrap(
      mojo::PendingRemote<network::mojom::URLLoaderClient> target,
      const GURL& url,
      std::string csp) {
    mojo::PendingRemote<network::mojom::URLLoaderClient> remote;
    // Why new: the object owns itself and is deleted in OnDisconnect().
    new CspInjectingClient(remote.InitWithNewPipeAndPassReceiver(),
                           std::move(target), url, std::move(csp));
    return remote;
  }

  CspInjectingClient(const CspInjectingClient&) = delete;
  CspInjectingClient& operator=(const CspInjectingClient&) = delete;

  // network::mojom::URLLoaderClient:
  void OnReceiveEarlyHints(network::mojom::EarlyHintsPtr early_hints) override {
    target_->OnReceiveEarlyHints(std::move(early_hints));
  }

  void OnReceiveResponse(
      network::mojom::URLResponseHeadPtr head,
      mojo::ScopedDataPipeConsumerHandle body,
      std::optional<mojo_base::BigBuffer> cached_metadata) override {
    if (head) {
      if (head->headers) {
        head->headers->AddHeader("Content-Security-Policy", csp_);
      }
      if (head->parsed_headers) {
        std::vector<network::mojom::ContentSecurityPolicyPtr> policies =
            network::ParseContentSecurityPolicies(
                csp_, network::mojom::ContentSecurityPolicyType::kEnforce,
                network::mojom::ContentSecurityPolicySource::kHTTP, url_);
        for (network::mojom::ContentSecurityPolicyPtr& policy : policies) {
          head->parsed_headers->content_security_policy.push_back(
              std::move(policy));
        }
      }
    }
    target_->OnReceiveResponse(std::move(head), std::move(body),
                               std::move(cached_metadata));
  }

  void OnReceiveRedirect(const net::RedirectInfo& redirect_info,
                         network::mojom::URLResponseHeadPtr head) override {
    // Why: the policy is parsed against the URL that finally answers.
    url_ = redirect_info.new_url;
    target_->OnReceiveRedirect(redirect_info, std::move(head));
  }

  void OnUploadProgress(int64_t current_position,
                        int64_t total_size,
                        OnUploadProgressCallback callback) override {
    target_->OnUploadProgress(current_position, total_size,
                              std::move(callback));
  }

  void OnTransferSizeUpdated(int32_t transfer_size_diff) override {
    target_->OnTransferSizeUpdated(transfer_size_diff);
  }

  void OnComplete(const network::URLLoaderCompletionStatus& status) override {
    target_->OnComplete(status);
  }

 private:
  CspInjectingClient(
      mojo::PendingReceiver<network::mojom::URLLoaderClient> receiver,
      mojo::PendingRemote<network::mojom::URLLoaderClient> target,
      const GURL& url,
      std::string csp)
      : receiver_(this, std::move(receiver)),
        target_(std::move(target)),
        url_(url),
        csp_(std::move(csp)) {
    receiver_.set_disconnect_handler(base::BindOnce(
        &CspInjectingClient::OnDisconnect, base::Unretained(this)));
    target_.set_disconnect_handler(base::BindOnce(
        &CspInjectingClient::OnDisconnect, base::Unretained(this)));
  }
  ~CspInjectingClient() override = default;

  // Why both pipes: the loader closing ends the request normally (queued
  // calls still reach the client); the client closing cancels it, and
  // dropping our receiver tells the loader so.
  void OnDisconnect() { delete this; }

  mojo::Receiver<network::mojom::URLLoaderClient> receiver_;
  mojo::Remote<network::mojom::URLLoaderClient> target_;
  GURL url_;
  const std::string csp_;
};

// Answers a request with a $redirect resource (a data: URL made by
// adblock-rust from resources.json). False, with nothing sent, when the URL
// cannot be served.
bool ServeRedirectResource(network::mojom::URLLoaderClient& client,
                           const std::string& data_url) {
  const GURL url(data_url);
  if (!url.is_valid() || !url.SchemeIs("data")) {
    return false;
  }
  std::string mime_type;
  std::string charset;
  std::string data;
  scoped_refptr<net::HttpResponseHeaders> headers;
  if (net::DataURL::BuildResponse(url, "GET", &mime_type, &charset, &data,
                                  &headers) != net::OK ||
      !headers) {
    return false;
  }
  mojo::ScopedDataPipeProducerHandle producer;
  mojo::ScopedDataPipeConsumerHandle consumer;
  const uint32_t capacity =
      static_cast<uint32_t>(std::max<size_t>(data.size(), 1));
  if (mojo::CreateDataPipe(capacity, producer, consumer) != MOJO_RESULT_OK) {
    return false;
  }
  if (!data.empty() &&
      producer->WriteAllData(base::as_byte_span(data)) != MOJO_RESULT_OK) {
    return false;
  }
  producer.reset();

  // Why the CORS header: a page may fetch the stub in cors mode; the
  // resource is public filler, so any origin may read it.
  headers->AddHeader("Access-Control-Allow-Origin", "*");
  auto head = network::mojom::URLResponseHead::New();
  head->mime_type = mime_type;
  head->charset = charset;
  head->headers = std::move(headers);
  head->content_length = static_cast<int64_t>(data.size());

  client.OnReceiveResponse(std::move(head), std::move(consumer), std::nullopt);
  client.OnComplete(network::URLLoaderCompletionStatus(net::OK));
  return true;
}

// Fails the request as blocked. The loader pipe is dropped by the caller;
// the page sees net::ERR_BLOCKED_BY_CLIENT, as for any content blocker.
void BlockRequest(network::mojom::URLLoaderClient& client) {
  client.OnComplete(
      network::URLLoaderCompletionStatus(net::ERR_BLOCKED_BY_CLIENT));
}

// The proxy for one factory pipe (and its clones). Lives on the UI thread
// and deletes itself when the renderer side or the next factory goes away.
class EgShieldsURLLoaderFactory : public network::mojom::URLLoaderFactory {
 public:
  EgShieldsURLLoaderFactory(
      base::WeakPtr<Profile> profile,
      std::optional<content::GlobalRenderFrameHostId> frame_id,
      std::optional<url::Origin> factory_top_site,
      url::Origin factory_initiator,
      mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver,
      mojo::PendingRemote<network::mojom::URLLoaderFactory> target)
      : profile_(std::move(profile)),
        frame_id_(std::move(frame_id)),
        factory_top_site_(std::move(factory_top_site)),
        factory_initiator_(std::move(factory_initiator)),
        target_(std::move(target)) {
    receivers_.Add(this, std::move(receiver));
    receivers_.set_disconnect_handler(base::BindRepeating(
        &EgShieldsURLLoaderFactory::OnDisconnect, base::Unretained(this)));
    target_.set_disconnect_handler(base::BindOnce(
        &EgShieldsURLLoaderFactory::OnDisconnect, base::Unretained(this)));
  }
  EgShieldsURLLoaderFactory(const EgShieldsURLLoaderFactory&) = delete;
  EgShieldsURLLoaderFactory& operator=(const EgShieldsURLLoaderFactory&) =
      delete;
  ~EgShieldsURLLoaderFactory() override = default;

  // network::mojom::URLLoaderFactory:
  void CreateLoaderAndStart(
      mojo::PendingReceiver<network::mojom::URLLoader> loader,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation)
      override {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    EgAdblockService* service = EgAdblockService::Get();
    if (!service || !profile_ || !request.url.SchemeIsHTTPOrHTTPS()) {
      Forward(std::move(loader), request_id, options, request,
              std::move(client), traffic_annotation);
      return;
    }
    const bool is_main_frame =
        request.destination == network::mojom::RequestDestination::kDocument &&
        request.is_outermost_main_frame;
    const url::Origin top_site = TopSiteFor(request, is_main_frame);
    const ShieldsMode mode =
        GetEffectiveShieldsMode(*profile_->GetPrefs(), top_site);
    if (mode == ShieldsMode::kOff) {
      Forward(std::move(loader), request_id, options, request,
              std::move(client), traffic_annotation);
      return;
    }

    const GURL top_url = top_site.GetTupleOrPrecursorTupleIfOpaque().GetURL();
    const std::string request_type(
        RequestTypeFor(request.destination, is_main_frame));
    const bool first_party =
        net::registry_controlled_domains::SameDomainOrHost(
            request.url, top_url,
            net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);

    // Why hold the pipes: nothing reaches the network until the engine
    // answers; calls the page makes meanwhile queue on the loader pipe.
    const uint64_t id = next_pending_id_++;
    auto pending = std::make_unique<PendingRequest>();
    pending->loader = std::move(loader);
    pending->request_id = request_id;
    pending->options = options;
    pending->request = request;
    pending->client = std::move(client);
    pending->traffic_annotation = traffic_annotation;
    pending->mode = mode;
    pending->site_key = ShieldsSiteKey(top_site);
    pending->request_type = request_type;
    pending->first_party = first_party;
    pending_.emplace(id, std::move(pending));

    service->MatchRequest(
        request.url, top_url, request_type,
        /*want_csp=*/IsDocumentRequestType(request_type),
        base::BindOnce(&EgShieldsURLLoaderFactory::OnEngineAnswer,
                       weak_ptr_factory_.GetWeakPtr(), id));
  }

  void Clone(mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver)
      override {
    receivers_.Add(this, std::move(receiver));
  }

 private:
  // A request waiting for the engine.
  struct PendingRequest {
    mojo::PendingReceiver<network::mojom::URLLoader> loader;
    int32_t request_id = 0;
    uint32_t options = 0;
    network::ResourceRequest request;
    mojo::PendingRemote<network::mojom::URLLoaderClient> client;
    net::MutableNetworkTrafficAnnotationTag traffic_annotation;
    ShieldsMode mode = ShieldsMode::kStandard;
    std::string site_key;
    std::string request_type;
    bool first_party = false;
  };

  // The site whose Shields mode applies: the page itself for a top-level
  // navigation, else the top frame the request says (navigations carry it),
  // else the factory's frame, else whoever started the request.
  url::Origin TopSiteFor(const network::ResourceRequest& request,
                         bool is_main_frame) const {
    if (is_main_frame) {
      return url::Origin::Create(request.url);
    }
    if (request.trusted_params &&
        request.trusted_params->isolation_info.top_frame_origin()) {
      return *request.trusted_params->isolation_info.top_frame_origin();
    }
    if (factory_top_site_) {
      return *factory_top_site_;
    }
    if (request.request_initiator) {
      return *request.request_initiator;
    }
    return factory_initiator_;
  }

  void Forward(
      mojo::PendingReceiver<network::mojom::URLLoader> loader,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation) {
    target_->CreateLoaderAndStart(std::move(loader), request_id, options,
                                  request, std::move(client),
                                  traffic_annotation);
  }

  void OnEngineAnswer(uint64_t id, EgAdblockRequestResult result) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    auto it = pending_.find(id);
    if (it == pending_.end()) {
      return;
    }
    std::unique_ptr<PendingRequest> pending = std::move(it->second);
    pending_.erase(it);

    ShieldsEngineAnswer answer;
    answer.matched = result.matched;
    answer.important = result.important;
    answer.has_redirect = result.redirect.has_value();
    switch (DecideRequest(pending->mode, pending->request_type,
                          pending->first_party, answer)) {
      case ShieldsAction::kBlock: {
        mojo::Remote<network::mojom::URLLoaderClient> client(
            std::move(pending->client));
        BlockRequest(*client.get());
        CountBlocked(pending->site_key);
        return;
      }
      case ShieldsAction::kRedirect: {
        mojo::Remote<network::mojom::URLLoaderClient> client(
            std::move(pending->client));
        // Why block on failure: the rule matched; only the stub is missing.
        if (!ServeRedirectResource(*client.get(), *result.redirect)) {
          BlockRequest(*client.get());
        }
        CountBlocked(pending->site_key);
        return;
      }
      case ShieldsAction::kAllow:
        break;
    }
    mojo::PendingRemote<network::mojom::URLLoaderClient> client =
        std::move(pending->client);
    if (!result.csp.empty() && IsDocumentRequestType(pending->request_type)) {
      client = CspInjectingClient::Wrap(std::move(client),
                                        pending->request.url,
                                        std::move(result.csp));
    }
    Forward(std::move(pending->loader), pending->request_id, pending->options,
            pending->request, std::move(client), pending->traffic_annotation);
  }

  void CountBlocked(const std::string& site_key) {
    RecordBlockedRequest(profile_.get(), site_key, frame_id_);
  }

  void OnDisconnect() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    if (receivers_.empty() || !target_.is_connected()) {
      delete this;
    }
  }

  const base::WeakPtr<Profile> profile_;
  const std::optional<content::GlobalRenderFrameHostId> frame_id_;
  const std::optional<url::Origin> factory_top_site_;
  const url::Origin factory_initiator_;
  mojo::ReceiverSet<network::mojom::URLLoaderFactory> receivers_;
  mojo::Remote<network::mojom::URLLoaderFactory> target_;
  std::map<uint64_t, std::unique_ptr<PendingRequest>> pending_;
  uint64_t next_pending_id_ = 1;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<EgShieldsURLLoaderFactory> weak_ptr_factory_{this};
};

bool ShouldProxy(FactoryType type) {
  switch (type) {
    case FactoryType::kNavigation:
    case FactoryType::kDocumentSubResource:
    case FactoryType::kWorkerMainResource:
    case FactoryType::kWorkerSubResource:
    case FactoryType::kServiceWorkerScript:
    case FactoryType::kServiceWorkerSubResource:
      return true;
    case FactoryType::kDownload:
    case FactoryType::kPrefetch:
    case FactoryType::kDevTools:
    case FactoryType::kEarlyHints:
      return false;
  }
  return false;
}

}  // namespace

void MaybeProxyURLLoaderFactory(
    content::BrowserContext* browser_context,
    content::RenderFrameHost* frame,
    content::ContentBrowserClient::URLLoaderFactoryType type,
    const url::Origin& request_initiator,
    const net::IsolationInfo& isolation_info,
    network::URLLoaderFactoryBuilder& factory_builder) {
  if (!browser_context || !ShouldProxy(type)) {
    return;
  }
  Profile* profile = Profile::FromBrowserContext(browser_context);
  if (!profile) {
    return;
  }
  auto [receiver, target] = factory_builder.Append();
  // Why new: the proxy owns itself and is deleted when its pipes close.
  std::optional<content::GlobalRenderFrameHostId> frame_id;
  if (frame) {
    frame_id = frame->GetGlobalId();
  }
  new EgShieldsURLLoaderFactory(profile->GetWeakPtr(), frame_id,
                                isolation_info.top_frame_origin(),
                                request_initiator, std::move(receiver),
                                std::move(target));
}

}  // namespace eg::shields
