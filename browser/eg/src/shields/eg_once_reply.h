// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// EgOnceReply (P3-08): runs a reply callback exactly once, with the engine's
// answer when it comes within a timeout, otherwise with a fallback; the
// later of the two is dropped. EgAdblockService uses it so the renderer's
// synchronous cosmetic call never waits more than 50 ms on the engine
// sequence. Single-sequence (UI) only; header-only so the unit test needs no
// extra target.

#ifndef CHROME_BROWSER_EG_SHIELDS_EG_ONCE_REPLY_H_
#define CHROME_BROWSER_EG_SHIELDS_EG_ONCE_REPLY_H_

#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/ref_counted.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"

namespace eg::shields {

template <typename T>
class EgOnceReply : public base::RefCounted<EgOnceReply<T>> {
 public:
  explicit EgOnceReply(base::OnceCallback<void(T)> callback)
      : callback_(std::move(callback)) {}
  EgOnceReply(const EgOnceReply&) = delete;
  EgOnceReply& operator=(const EgOnceReply&) = delete;

  // Runs the callback with `value` unless it already ran.
  void Run(T value) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    if (!callback_) {
      return;  // The timeout (or an earlier reply) already answered.
    }
    timer_.Stop();
    std::move(callback_).Run(std::move(value));
  }

  // After `timeout`, runs the callback with `fallback` unless it ran.
  void StartTimeout(base::TimeDelta timeout, T fallback) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    // Why Unretained: the timer is a member, so it cannot outlive `this`.
    timer_.Start(FROM_HERE, timeout,
                 base::BindOnce(&EgOnceReply::Run, base::Unretained(this),
                                std::move(fallback)));
  }

  bool has_run() const {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    return !callback_;
  }

 private:
  friend class base::RefCounted<EgOnceReply<T>>;
  ~EgOnceReply() = default;

  base::OnceCallback<void(T)> callback_;
  base::OneShotTimer timer_;
  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_EG_ONCE_REPLY_H_
