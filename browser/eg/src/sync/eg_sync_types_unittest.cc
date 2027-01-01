// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// P4-13: saved passwords are among the types Helium's custom sync backend
// (the eg-sync vault) runs, and they stay encrypted by Nigori. Checks the
// type sets sync-the-engine uses; the end-to-end restore is P4-16.

#include "components/sync/base/data_type.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::sync {
namespace {

TEST(EgSyncTypesTest, PasswordsSyncThroughTheVault) {
  const syncer::DataTypeSet types = syncer::CustomSyncSupportedTypes();
  EXPECT_TRUE(types.Has(syncer::PASSWORDS));
  // Nigori must run with passwords: it holds their encryption keys.
  EXPECT_TRUE(types.Has(syncer::NIGORI));
  EXPECT_TRUE(syncer::EncryptableUserTypes().Has(syncer::PASSWORDS));
  // The other types Xenon syncs by default (eg.sync.enabled_types).
  EXPECT_TRUE(types.Has(syncer::BOOKMARKS));
  EXPECT_TRUE(types.Has(syncer::PREFERENCES));
}

}  // namespace
}  // namespace eg::sync
