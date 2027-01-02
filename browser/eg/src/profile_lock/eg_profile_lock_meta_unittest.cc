// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profile_lock/eg_profile_lock_meta.h"

#include "base/time/time.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::profile_lock {

namespace {

constexpr char kId[] = "0f8fad5b-d9cb-469f-a165-70867728950e";

}  // namespace

TEST(EgProfileLockMetaTest, MissingMeansUnlocked) {
  base::DictValue profiles;
  EXPECT_FALSE(IsLockedInMeta(profiles, kId));
  EXPECT_FALSE(IsLockedInMeta(profiles, ""));
  profiles.Set(kId, base::DictValue().Set("color", "#0E7C66"));
  EXPECT_FALSE(IsLockedInMeta(profiles, kId));
}

TEST(EgProfileLockMetaTest, OnlyExplicitTrueLocks) {
  base::DictValue profiles;
  profiles.Set(kId, base::DictValue().Set(kLockWithHelloKey, "true"));
  EXPECT_FALSE(IsLockedInMeta(profiles, kId));
  profiles.Set(kId, base::DictValue().Set(kLockWithHelloKey, false));
  EXPECT_FALSE(IsLockedInMeta(profiles, kId));
  profiles.Set(kId, base::DictValue().Set(kLockWithHelloKey, true));
  EXPECT_TRUE(IsLockedInMeta(profiles, kId));
}

TEST(EgProfileLockMetaTest, SetKeepsOtherKeys) {
  base::DictValue profiles;
  profiles.Set(kId, base::DictValue().Set("color", "#0E7C66"));
  SetLockedInMeta(profiles, kId, true);
  EXPECT_TRUE(IsLockedInMeta(profiles, kId));
  const base::DictValue* meta = profiles.FindDict(kId);
  ASSERT_TRUE(meta);
  EXPECT_EQ("#0E7C66", *meta->FindString("color"));
  SetLockedInMeta(profiles, kId, false);
  EXPECT_FALSE(IsLockedInMeta(profiles, kId));
}

TEST(EgProfileLockMetaTest, SetCreatesMetaAndIgnoresEmptyId) {
  base::DictValue profiles;
  SetLockedInMeta(profiles, "", true);
  EXPECT_TRUE(profiles.empty());
  SetLockedInMeta(profiles, kId, true);
  EXPECT_TRUE(IsLockedInMeta(profiles, kId));
}

TEST(EgProfileLockMetaTest, MustAskToUnlock) {
  EXPECT_TRUE(MustAskToUnlock(true, false, false));
  EXPECT_FALSE(MustAskToUnlock(false, false, false));
  EXPECT_FALSE(MustAskToUnlock(true, true, false));
  EXPECT_FALSE(MustAskToUnlock(true, false, true));
}

TEST(EgProfileLockMetaTest, UnlockGrantFreshness) {
  const base::TimeTicks t = base::TimeTicks() + base::Seconds(100);
  EXPECT_TRUE(IsUnlockGrantFresh(t, t));
  EXPECT_TRUE(IsUnlockGrantFresh(t, t + kUnlockGrantLifetime));
  EXPECT_FALSE(
      IsUnlockGrantFresh(t, t + kUnlockGrantLifetime + base::Seconds(1)));
  EXPECT_FALSE(IsUnlockGrantFresh(t, t - base::Seconds(1)));
  EXPECT_FALSE(IsUnlockGrantFresh(base::TimeTicks(), t));
}

}  // namespace eg::profile_lock
