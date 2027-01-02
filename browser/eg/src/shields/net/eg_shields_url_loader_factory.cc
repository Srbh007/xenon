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
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/shields/eg_adblock_service.h"
#include "chrome/browser/eg/shields/net/eg_shields_blocked_counter.h"
#include "chrome/browser/eg/shields/net/eg_shields_request_policy.h"
#include "chrome/browser/eg/shields/net/eg_shields_site_mode.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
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
#include "net/base/request_priority.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/content_security_policy/content_security_policy.h"
#include "services/network/public/cpp/http_request_headers_update_params.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "services/network/public/mojom/early_hints.mojom.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "services/network/public/mojom/parsed_headers.mojom.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace eg::shields {

namespace {

using FactoryType = content::ContentBrowserClient::URLLoaderFactoryType;
using Destination = network::mojom::RequestDestination;

// How one request is judged; set when it starts and again when a top-level
// navigation is redirected to another site.
struct RequestContext {
  ShieldsMode mode = ShieldsMode::kStandard;
  // The top-level site as a URL (the engine's source) and as its
  // eg.shields.sites key.
  GURL top_url;
  std::string site_key;
  std::string request_type;
  bool is_main_frame = false;
  // A $redirect stub may answer it (subresources of documents only).
  bool allow_stub = false;
};

bool IsFirstParty(const GURL& url, const GURL& top_url) {
  return net::registry_controlled_domains::SameDomainOrHost(
      url, top_url,
      net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
}

ShieldsEngineAnswer ToAnswer(const EgAdblockRequestResult& result) {
  ShieldsEngineAnswer answer;
  answer.matched = result.matched;
  answer.important = result.important;
  answer.has_redirect = result.redirect.has_value();
  return answer;
}

// Why: a worker's main script must carry real parsed headers (COEP, CSP)
// that a stub does not have, so workers are blocked instead.
bool IsWorkerDestination(Destination destination) {
  return destination == Destination::kWorker ||
         destination == Destination::kSharedWorker ||
         destination == Destination::kServiceWorker;
}

// The response type the network service would give: basic for the page's
// own origin, cors for cors requests, opaque for cross-origin no-cors.
network::mojom::FetchResponseType StubResponseType(
    const network::ResourceRequest& request) {
  if (request.request_initiator &&
      request.request_initiator->IsSameOriginWith(request.url)) {
    return network::mojom::FetchResponseType::kBasic;
  }
  switch (request.mode) {
    case network::mojom::RequestMode::kCors:
    case network::mojom::RequestMode::kCorsWithForcedPreflight:
      return network::mojom::FetchResponseType::kCors;
    case network::mojom::RequestMode::kNoCors:
      return network::mojom::FetchResponseType::kOpaque;
    case network::mojom::RequestMode::kSameOrigin:
    case network::mojom::RequestMode::kNavigate:
      return network::mojom::FetchResponseType::kBasic;
  }
  return network::mojom::FetchResponseType::kBasic;
}

// Answers a request with a $redirect resource (a data: URL made by
// adblock-rust from resources.json). False, with nothing sent, when the URL
// cannot be served.
bool ServeRedirectResource(network::mojom::URLLoaderClient& client,
                           const std::string& data_url,
                           network::mojom::FetchResponseType response_type) {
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
  const base::Time now = base::Time::Now();
  auto head = network::mojom::URLResponseHead::New();
  head->request_time = now;
  head->response_time = now;
  head->mime_type = mime_type;
  head->charset = charset;
  head->headers = std::move(headers);
  head->content_length = static_cast<int64_t>(data.size());
  head->response_type = response_type;

  client.OnReceiveResponse(std::move(head), std::move(consumer), std::nullopt);
  client.OnComplete(network::URLLoaderCompletionStatus(net::OK));
  return true;
}

class EgShieldsURLLoaderFactory;

// One checked request, from the page's CreateLoaderAndStart() to its
// OnComplete(). It holds the page's loader and client pipes while the engine
// answers, then starts the real loader through the factory's target and
// sits between the two: every server redirect is checked again before the
// page sees it, and the $csp directives are added to a document response.
// Owned by the factory; it asks the factory to delete it when it is done.
class InProgressRequest : public network::mojom::URLLoader,
                          public network::mojom::URLLoaderClient {
 public:
  InProgressRequest(
      EgShieldsURLLoaderFactory* factory,
      uint64_t id,
      base::WeakPtr<Profile> profile,
      std::optional<content::GlobalRenderFrameHostId> frame_id,
      RequestContext context,
      mojo::PendingReceiver<network::mojom::URLLoader> loader,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation);
  InProgressRequest(const InProgressRequest&) = delete;
  InProgressRequest& operator=(const InProgressRequest&) = delete;
  ~InProgressRequest() override = default;

  // Asks the engine about the request.
  void Start();
  bool started() const { return started_; }
  // The factory's target went away before the request started: fail it.
  // The factory deletes this object right after.
  void FailBeforeStart(int error) {
    client_->OnComplete(network::URLLoaderCompletionStatus(error));
  }

  // network::mojom::URLLoader:
  void FollowRedirect(network::HttpRequestHeadersUpdateParams headers_update,
                      const std::optional<GURL>& new_url) override {
    if (target_loader_) {
      target_loader_->FollowRedirect(std::move(headers_update), new_url);
    }
  }
  void SetPriority(net::RequestPriority priority,
                   int32_t intra_priority_value) override {
    if (target_loader_) {
      target_loader_->SetPriority(priority, intra_priority_value);
    }
  }

  // network::mojom::URLLoaderClient:
  void OnReceiveEarlyHints(network::mojom::EarlyHintsPtr early_hints) override {
    client_->OnReceiveEarlyHints(std::move(early_hints));
  }
  void OnReceiveResponse(
      network::mojom::URLResponseHeadPtr head,
      mojo::ScopedDataPipeConsumerHandle body,
      std::optional<mojo_base::BigBuffer> cached_metadata) override;
  void OnReceiveRedirect(const net::RedirectInfo& redirect_info,
                         network::mojom::URLResponseHeadPtr head) override;
  void OnUploadProgress(int64_t current_position,
                        int64_t total_size,
                        OnUploadProgressCallback callback) override {
    client_->OnUploadProgress(current_position, total_size,
                              std::move(callback));
  }
  void OnTransferSizeUpdated(int32_t transfer_size_diff) override {
    client_->OnTransferSizeUpdated(transfer_size_diff);
  }
  void OnComplete(const network::URLLoaderCompletionStatus& status) override {
    client_->OnComplete(status);
    Done();
  }

 private:
  void OnStartAnswer(EgAdblockRequestResult result);
  void StartTarget();
  void OnRedirectAnswer(net::RedirectInfo redirect_info,
                        network::mojom::URLResponseHeadPtr head,
                        RequestContext next,
                        EgAdblockRequestResult result);
  void CountBlocked();
  // Fails the request for the page, then Done().
  void CompleteWithError(int error);
  // Asks the factory to delete this object. Return right after calling it.
  void Done();

  const raw_ptr<EgShieldsURLLoaderFactory> factory_;
  const uint64_t id_;
  const base::WeakPtr<Profile> profile_;
  const std::optional<content::GlobalRenderFrameHostId> frame_id_;
  RequestContext context_;
  // The URL being loaded now (changes on redirects); CSP is parsed for it.
  GURL url_;
  // $csp directives for url_ (documents only).
  std::string csp_;
  const int32_t request_id_;
  const uint32_t options_;
  network::ResourceRequest request_;
  const net::MutableNetworkTrafficAnnotationTag traffic_annotation_;
  bool started_ = false;

  mojo::Receiver<network::mojom::URLLoader> loader_receiver_;
  mojo::Remote<network::mojom::URLLoaderClient> client_;
  mojo::Remote<network::mojom::URLLoader> target_loader_;
  mojo::Receiver<network::mojom::URLLoaderClient> target_client_receiver_{
      this};

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<InProgressRequest> weak_ptr_factory_{this};
};

// The proxy for one factory pipe (and its clones). Lives on the UI thread.
// It owns the requests it checks and deletes itself once the page side is
// gone and no request is left. If the next factory goes away first, the
// requests still waiting for the engine fail with net::ERR_FAILED.
class EgShieldsURLLoaderFactory : public network::mojom::URLLoaderFactory {
 public:
  EgShieldsURLLoaderFactory(
      base::WeakPtr<Profile> profile,
      std::optional<content::GlobalRenderFrameHostId> frame_id,
      std::optional<url::Origin> factory_top_site,
      url::Origin factory_initiator,
      bool allow_stubs,
      mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver,
      mojo::PendingRemote<network::mojom::URLLoaderFactory> target)
      : profile_(std::move(profile)),
        frame_id_(std::move(frame_id)),
        factory_top_site_(std::move(factory_top_site)),
        factory_initiator_(std::move(factory_initiator)),
        allow_stubs_(allow_stubs),
        target_(std::move(target)) {
    receivers_.Add(this, std::move(receiver));
    receivers_.set_disconnect_handler(
        base::BindRepeating(&EgShieldsURLLoaderFactory::MaybeDeleteSelf,
                            base::Unretained(this)));
    target_.set_disconnect_handler(
        base::BindOnce(&EgShieldsURLLoaderFactory::OnTargetDisconnected,
                       base::Unretained(this)));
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
    if (!target_.is_connected()) {
      mojo::Remote<network::mojom::URLLoaderClient>(std::move(client))
          ->OnComplete(network::URLLoaderCompletionStatus(net::ERR_FAILED));
      return;
    }
    if (!EgAdblockService::Get() || !profile_ ||
        !request.url.SchemeIsHTTPOrHTTPS()) {
      target_->CreateLoaderAndStart(std::move(loader), request_id, options,
                                    request, std::move(client),
                                    traffic_annotation);
      return;
    }
    RequestContext context;
    context.is_main_frame =
        request.destination == Destination::kDocument &&
        request.is_outermost_main_frame;
    const url::Origin top_site = TopSiteFor(request, context.is_main_frame);
    context.mode = GetEffectiveShieldsMode(*profile_->GetPrefs(), top_site);
    if (context.mode == ShieldsMode::kOff) {
      target_->CreateLoaderAndStart(std::move(loader), request_id, options,
                                    request, std::move(client),
                                    traffic_annotation);
      return;
    }
    context.top_url = top_site.GetTupleOrPrecursorTupleIfOpaque().GetURL();
    context.site_key = ShieldsSiteKey(top_site);
    context.request_type =
        std::string(RequestTypeFor(request.destination, context.is_main_frame));
    context.allow_stub =
        allow_stubs_ && !IsWorkerDestination(request.destination);

    const uint64_t id = next_request_id_++;
    auto in_progress = std::make_unique<InProgressRequest>(
        this, id, profile_, frame_id_, std::move(context), std::move(loader),
        request_id, options, request, std::move(client), traffic_annotation);
    InProgressRequest* raw = in_progress.get();
    requests_.emplace(id, std::move(in_progress));
    raw->Start();
  }

  void Clone(mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver)
      override {
    receivers_.Add(this, std::move(receiver));
  }

  network::mojom::URLLoaderFactory* target() { return target_.get(); }

  // Deletes the request `id` (it is done), and this factory if nothing is
  // left. The caller must not touch either afterwards.
  void RemoveRequest(uint64_t id) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    requests_.erase(id);
    MaybeDeleteSelf();
  }

 private:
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

  void OnTargetDisconnected() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    // Why only the waiting ones: a started request has its own loader pipe
    // to the network and finishes on its own.
    for (auto it = requests_.begin(); it != requests_.end();) {
      if (!it->second->started()) {
        it->second->FailBeforeStart(net::ERR_FAILED);
        it = requests_.erase(it);
      } else {
        ++it;
      }
    }
    MaybeDeleteSelf();
  }

  void MaybeDeleteSelf() {
    if (receivers_.empty() && requests_.empty()) {
      delete this;
    }
  }

  const base::WeakPtr<Profile> profile_;
  const std::optional<content::GlobalRenderFrameHostId> frame_id_;
  const std::optional<url::Origin> factory_top_site_;
  const url::Origin factory_initiator_;
  const bool allow_stubs_;
  mojo::ReceiverSet<network::mojom::URLLoaderFactory> receivers_;
  mojo::Remote<network::mojom::URLLoaderFactory> target_;
  std::map<uint64_t, std::unique_ptr<InProgressRequest>> requests_;
  uint64_t next_request_id_ = 1;

  SEQUENCE_CHECKER(sequence_checker_);
};

InProgressRequest::InProgressRequest(
    EgShieldsURLLoaderFactory* factory,
    uint64_t id,
    base::WeakPtr<Profile> profile,
    std::optional<content::GlobalRenderFrameHostId> frame_id,
    RequestContext context,
    mojo::PendingReceiver<network::mojom::URLLoader> loader,
    int32_t request_id,
    uint32_t options,
    const network::ResourceRequest& request,
    mojo::PendingRemote<network::mojom::URLLoaderClient> client,
    const net::MutableNetworkTrafficAnnotationTag& traffic_annotation)
    : factory_(factory),
      id_(id),
      profile_(std::move(profile)),
      frame_id_(std::move(frame_id)),
      context_(std::move(context)),
      url_(request.url),
      request_id_(request_id),
      options_(options),
      request_(request),
      traffic_annotation_(traffic_annotation),
      loader_receiver_(this, std::move(loader)),
      client_(std::move(client)) {
  // Why pause: calls the page makes before the real loader exists
  // (SetPriority) wait in the pipe and reach it once it starts.
  loader_receiver_.Pause();
  // Why both: the page cancels by closing its pipes, also while the engine
  // is still answering; the request is then dropped.
  loader_receiver_.set_disconnect_handler(
      base::BindOnce(&InProgressRequest::Done, base::Unretained(this)));
  client_.set_disconnect_handler(
      base::BindOnce(&InProgressRequest::Done, base::Unretained(this)));
}

void InProgressRequest::Start() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  EgAdblockService* service = EgAdblockService::Get();
  if (!service) {
    StartTarget();
    return;
  }
  service->MatchRequest(
      url_, context_.top_url, context_.request_type,
      /*want_csp=*/IsDocumentRequestType(context_.request_type),
      base::BindOnce(&InProgressRequest::OnStartAnswer,
                     weak_ptr_factory_.GetWeakPtr()));
}

void InProgressRequest::OnStartAnswer(EgAdblockRequestResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  switch (DecideRequest(context_.mode, context_.request_type,
                        IsFirstParty(url_, context_.top_url), ToAnswer(result),
                        context_.allow_stub)) {
    case ShieldsAction::kBlock:
      CountBlocked();
      CompleteWithError(net::ERR_BLOCKED_BY_CLIENT);
      return;
    case ShieldsAction::kRedirect:
      CountBlocked();
      // Why block on failure: the rule matched; only the stub is missing.
      if (!ServeRedirectResource(*client_.get(), *result.redirect,
                                 StubResponseType(request_))) {
        client_->OnComplete(
            network::URLLoaderCompletionStatus(net::ERR_BLOCKED_BY_CLIENT));
      }
      Done();
      return;
    case ShieldsAction::kAllow:
      break;
  }
  csp_ = std::move(result.csp);
  StartTarget();
}

void InProgressRequest::StartTarget() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  started_ = true;
  factory_->target()->CreateLoaderAndStart(
      target_loader_.BindNewPipeAndPassReceiver(), request_id_, options_,
      request_, target_client_receiver_.BindNewPipeAndPassRemote(),
      traffic_annotation_);
  // Why: the network side closing its client pipe ends the request (after
  // OnComplete, or when it failed without one).
  target_client_receiver_.set_disconnect_handler(
      base::BindOnce(&InProgressRequest::Done, base::Unretained(this)));
  loader_receiver_.Resume();
}

void InProgressRequest::OnReceiveResponse(
    network::mojom::URLResponseHeadPtr head,
    mojo::ScopedDataPipeConsumerHandle body,
    std::optional<mojo_base::BigBuffer> cached_metadata) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (head && !csp_.empty() && IsDocumentRequestType(context_.request_type)) {
    // Both the raw header and the parsed policy: the network service parsed
    // the headers before us, and the browser enforces the parsed ones.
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
  client_->OnReceiveResponse(std::move(head), std::move(body),
                             std::move(cached_metadata));
}

void InProgressRequest::OnReceiveRedirect(
    const net::RedirectInfo& redirect_info,
    network::mojom::URLResponseHeadPtr head) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  EgAdblockService* service = EgAdblockService::Get();
  RequestContext next = context_;
  if (context_.is_main_frame) {
    // A top-level redirect changes the site, and so its Shields mode.
    const url::Origin site = url::Origin::Create(redirect_info.new_url);
    next.top_url = site.GetTupleOrPrecursorTupleIfOpaque().GetURL();
    next.site_key = ShieldsSiteKey(site);
    next.mode = profile_
                    ? GetEffectiveShieldsMode(*profile_->GetPrefs(), site)
                    : ShieldsMode::kOff;
  }
  if (!service || !redirect_info.new_url.SchemeIsHTTPOrHTTPS() ||
      next.mode == ShieldsMode::kOff) {
    context_ = std::move(next);
    url_ = redirect_info.new_url;
    csp_.clear();
    client_->OnReceiveRedirect(redirect_info, std::move(head));
    return;
  }
  // Why pause: nothing else from the network may reach the page before the
  // redirect itself does.
  target_client_receiver_.Pause();
  const GURL new_url = redirect_info.new_url;
  const GURL top_url = next.top_url;
  const std::string request_type = next.request_type;
  service->MatchRequest(
      new_url, top_url, request_type,
      /*want_csp=*/IsDocumentRequestType(request_type),
      base::BindOnce(&InProgressRequest::OnRedirectAnswer,
                     weak_ptr_factory_.GetWeakPtr(), redirect_info,
                     std::move(head), std::move(next)));
}

void InProgressRequest::OnRedirectAnswer(
    net::RedirectInfo redirect_info,
    network::mojom::URLResponseHeadPtr head,
    RequestContext next,
    EgAdblockRequestResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  target_client_receiver_.Resume();
  context_ = std::move(next);
  if (DecideRedirect(context_.mode, context_.request_type,
                     IsFirstParty(redirect_info.new_url, context_.top_url),
                     ToAnswer(result)) != ShieldsAction::kAllow) {
    CountBlocked();
    CompleteWithError(net::ERR_BLOCKED_BY_CLIENT);
    return;
  }
  url_ = redirect_info.new_url;
  csp_ = std::move(result.csp);
  client_->OnReceiveRedirect(redirect_info, std::move(head));
}

void InProgressRequest::CountBlocked() {
  RecordBlockedRequest(profile_.get(), context_.site_key, frame_id_,
                       /*for_next_page=*/context_.is_main_frame);
}

void InProgressRequest::CompleteWithError(int error) {
  client_->OnComplete(network::URLLoaderCompletionStatus(error));
  Done();
}

void InProgressRequest::Done() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Deletes this object (and maybe the factory).
  factory_->RemoveRequest(id_);
}

bool ShouldProxy(FactoryType type) {
  switch (type) {
    case FactoryType::kNavigation:
    case FactoryType::kDocumentSubResource:
    case FactoryType::kWorkerMainResource:
    case FactoryType::kWorkerSubResource:
    case FactoryType::kServiceWorkerScript:
    case FactoryType::kServiceWorkerSubResource:
    case FactoryType::kPrefetch:
    case FactoryType::kEarlyHints:
      return true;
    case FactoryType::kDownload:
    case FactoryType::kDevTools:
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
  // Why here: every page load passes through, before anything is counted,
  // so the Shields row and pill get the count without a Chromium hook.
  InstallBlockedCountProvider();
  if (!browser_context || !ShouldProxy(type)) {
    return;
  }
  Profile* profile = Profile::FromBrowserContext(browser_context);
  // Fast path: with Shields off for the profile no proxy is added. Why this
  // is safe: every new document and navigation gets a new factory, so
  // turning Shields on applies from the next page load.
  if (!profile ||
      !profile->GetPrefs()->GetBoolean(::eg::pref_names::kShieldsEnabled)) {
    return;
  }
  // Fast path: pages that are not web sites (chrome://, extensions) have no
  // Shields mode. Navigations and prefetches are judged per request (their
  // factory's initiator is not the page being loaded).
  if (type != FactoryType::kNavigation && type != FactoryType::kPrefetch) {
    const url::Origin& site =
        isolation_info.top_frame_origin().value_or(request_initiator);
    if (ShieldsSiteKey(site).empty()) {
      return;
    }
  }
  std::optional<content::GlobalRenderFrameHostId> frame_id;
  if (frame) {
    frame_id = frame->GetGlobalId();
  }
  auto [receiver, target] = factory_builder.Append();
  // Why new: the proxy owns itself and is deleted when its pipes close.
  new EgShieldsURLLoaderFactory(
      profile->GetWeakPtr(), frame_id, isolation_info.top_frame_origin(),
      request_initiator,
      /*allow_stubs=*/type == FactoryType::kDocumentSubResource,
      std::move(receiver), std::move(target));
}

}  // namespace eg::shields
