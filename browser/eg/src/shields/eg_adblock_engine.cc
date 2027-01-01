// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/eg_adblock_engine.h"

#include <utility>

#include "base/logging.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/gurl.h"

namespace eg::shields {

namespace {

// adblock-rust keeps one process-wide domain resolver; set it once, before
// the first engine is used. It calls resolve_domain_position() in
// resolver/adblock_domain_resolver.cc (net's public suffix list).
void EnsureDomainResolver() {
  [[maybe_unused]] static const bool kResolverSet =
      adblock::set_domain_resolver();
}

std::optional<std::string> ToOptional(const adblock::OptionalString& value) {
  if (!value.has_value) {
    return std::nullopt;
  }
  return std::string(value.value);
}

// The hosts and party that adblock-rust's queries take for one request.
struct RequestParties {
  std::string host;
  std::string source_host;
  bool third_party = false;
};

RequestParties PartiesFor(const GURL& url, const GURL& source_url) {
  RequestParties parties;
  parties.host = std::string(url.host());
  const bool has_source = source_url.is_valid() && source_url.has_host();
  parties.source_host =
      has_source ? std::string(source_url.host()) : parties.host;
  parties.third_party =
      has_source &&
      !net::registry_controlled_domains::SameDomainOrHost(
          url, source_url,
          net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return parties;
}

}  // namespace

EgAdblockMatch::EgAdblockMatch() = default;
EgAdblockMatch::EgAdblockMatch(const EgAdblockMatch&) = default;
EgAdblockMatch& EgAdblockMatch::operator=(const EgAdblockMatch&) = default;
EgAdblockMatch::EgAdblockMatch(EgAdblockMatch&&) = default;
EgAdblockMatch& EgAdblockMatch::operator=(EgAdblockMatch&&) = default;
EgAdblockMatch::~EgAdblockMatch() = default;

EgAdblockEngine::EgAdblockEngine() : engine_(adblock::new_engine()) {
  // Why: the owner builds this object on the UI thread and then uses it only
  // on its engine sequence.
  DETACH_FROM_SEQUENCE(sequence_checker_);
  EnsureDomainResolver();
}

EgAdblockEngine::~EgAdblockEngine() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

bool EgAdblockEngine::LoadSerialized(base::span<const uint8_t> data) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (data.empty()) {
    return false;
  }
  rust::Box<adblock::Engine> engine = adblock::new_engine();
  const std::vector<uint8_t> bytes(data.begin(), data.end());
  if (!engine->deserialize(bytes)) {
    LOG(WARNING) << "EG Shields: cached engine data is not usable";
    return false;
  }
  engine_ = std::move(engine);
  has_rules_ = true;
  ApplyResources();
  return true;
}

bool EgAdblockEngine::LoadLists(const std::vector<std::string>& lists) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  rust::Box<adblock::FilterSet> filter_set =
      adblock::new_filter_set(/*debug=*/false);
  size_t added = 0;
  for (const std::string& list : lists) {
    const std::vector<uint8_t> bytes(list.begin(), list.end());
    adblock::AddFilterListResult result = filter_set->add_filter_list(bytes);
    if (result.result_kind != adblock::ResultKind::Success) {
      LOG(WARNING) << "EG Shields: skipped a filter list: "
                   << std::string(result.error_message);
      continue;
    }
    ++added;
  }
  adblock::BoxEngineResult result =
      adblock::engine_from_filter_set(std::move(filter_set));
  if (result.result_kind != adblock::ResultKind::Success) {
    LOG(ERROR) << "EG Shields: engine build failed: "
               << std::string(result.error_message);
    return false;
  }
  engine_ = std::move(result.value);
  has_rules_ = added > 0;
  ApplyResources();
  return true;
}

void EgAdblockEngine::UseResources(const std::string& resources_json) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  resources_ = adblock::new_resource_storage(resources_json);
  ApplyResources();
}

std::vector<uint8_t> EgAdblockEngine::Serialize() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const rust::Vec<uint8_t> data = engine_->serialize();
  return std::vector<uint8_t>(data.begin(), data.end());
}

bool EgAdblockEngine::has_rules() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return has_rules_;
}

std::string EgAdblockEngine::UrlCosmeticResources(const GURL& url) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!has_rules_ || !url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  return std::string(engine_->url_cosmetic_resources(url.spec()));
}

std::vector<std::string> EgAdblockEngine::HiddenClassIdSelectors(
    const std::vector<std::string>& classes,
    const std::vector<std::string>& ids,
    const std::vector<std::string>& exceptions) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::vector<std::string> selectors;
  if (!has_rules_ || (classes.empty() && ids.empty())) {
    return selectors;
  }
  const adblock::VecStringResult result =
      engine_->hidden_class_id_selectors(classes, ids, exceptions);
  // Why only a warning: a page can send any class name; a bad one must not
  // stop the page, it only loses the generic rules of this batch.
  if (result.result_kind != adblock::ResultKind::Success) {
    LOG(WARNING) << "EG Shields: generic selectors failed: "
                 << std::string(result.error_message);
    return selectors;
  }
  selectors.reserve(result.value.size());
  for (const rust::String& selector : result.value) {
    selectors.emplace_back(selector);
  }
  return selectors;
}

EgAdblockMatch EgAdblockEngine::Matches(const GURL& url,
                                        const GURL& source_url,
                                        std::string_view request_type,
                                        std::string_view method) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  EgAdblockMatch match;
  if (!has_rules_ || !url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return match;
  }
  const RequestParties parties = PartiesFor(url, source_url);

  const adblock::BlockerResult result = engine_->matches(
      url.spec(), parties.host, parties.source_host, std::string(request_type),
      parties.third_party, std::string(method),
      /*previously_matched_rule=*/false,
      /*force_check_exceptions=*/false);
  match.matched = result.matched;
  match.important = result.important;
  match.has_exception = result.has_exception;
  match.redirect = ToOptional(result.redirect);
  match.rewritten_url = ToOptional(result.rewritten_url);
  return match;
}

std::string EgAdblockEngine::GetCspDirectives(const GURL& url,
                                              const GURL& source_url,
                                              std::string_view request_type,
                                              std::string_view method) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!has_rules_ || !url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  const RequestParties parties = PartiesFor(url, source_url);
  const rust::String csp = engine_->get_csp_directives(
      url.spec(), parties.host, parties.source_host, std::string(request_type),
      parties.third_party, std::string(method));
  return std::string(csp);
}

void EgAdblockEngine::ApplyResources() {
  if (resources_) {
    engine_->use_resource_storage(**resources_);
  }
}

}  // namespace eg::shields
