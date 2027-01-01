// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for EgOnceReply (P3-08): the cosmetic reply to the renderer
// runs exactly once, with the engine's answer or with "" after the timeout.

#include "chrome/browser/eg/shields/eg_once_reply.h"

#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/scoped_refptr.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::shields {

namespace {

constexpr base::TimeDelta kTimeout = base::Milliseconds(50);

class EgOnceReplyTest : public testing::Test {
 protected:
  scoped_refptr<EgOnceReply<std::string>> MakeReply() {
    auto reply = base::MakeRefCounted<EgOnceReply<std::string>>(
        base::BindOnce(
            [](std::vector<std::string>* answers, std::string value) {
              answers->push_back(std::move(value));
            },
            &answers_));
    reply->StartTimeout(kTimeout, std::string());
    return reply;
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  std::vector<std::string> answers_;
};

}  // namespace

TEST_F(EgOnceReplyTest, EngineAnswerInTimeWins) {
  scoped_refptr<EgOnceReply<std::string>> reply = MakeReply();
  task_environment_.FastForwardBy(base::Milliseconds(10));
  reply->Run("{\"hide_selectors\":[]}");
  EXPECT_TRUE(reply->has_run());
  // The timeout no longer fires.
  task_environment_.FastForwardBy(kTimeout * 2);
  EXPECT_EQ((std::vector<std::string>{"{\"hide_selectors\":[]}"}), answers_);
}

TEST_F(EgOnceReplyTest, TimeoutAnswersEmptyAndDropsLateReply) {
  scoped_refptr<EgOnceReply<std::string>> reply = MakeReply();
  task_environment_.FastForwardBy(kTimeout - base::Milliseconds(1));
  EXPECT_FALSE(reply->has_run());
  task_environment_.FastForwardBy(base::Milliseconds(2));
  EXPECT_TRUE(reply->has_run());
  // The engine's late answer is dropped.
  reply->Run("late");
  EXPECT_EQ((std::vector<std::string>{""}), answers_);
}

TEST_F(EgOnceReplyTest, SecondAnswerIsDropped) {
  scoped_refptr<EgOnceReply<std::string>> reply = MakeReply();
  reply->Run("first");
  reply->Run("second");
  task_environment_.FastForwardBy(kTimeout * 2);
  EXPECT_EQ((std::vector<std::string>{"first"}), answers_);
}

}  // namespace eg::shields
