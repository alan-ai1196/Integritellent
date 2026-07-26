/// Unit tests for the store layer (StoreDb + StoreApi).
/// These tests validate CRUD correctness, transaction semantics,
/// and the GetBlock column ordering fix.

#include <cstdio>
#include <filesystem>
#include <string>

#include "store/dtos.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/fs.h"
#include "util/time_utils.h"

namespace
{

  /// Root directory unique to this test-run process. Fixed file names under a
  /// per-run directory keep parallel build trees and killed runs from
  /// colliding on the same database paths.
  const std::filesystem::path &TestRunRoot()
  {
    static const std::filesystem::path root = []
    {
      auto path = std::filesystem::temp_directory_path() /
                  ("integri_store_unit_" + std::to_string(aw::util::NowUnixMs()));
      std::error_code ec;
      std::filesystem::create_directories(path, ec);
      return path;
    }();
    return root;
  }

  /// RAII helper that removes the test database (and its WAL/SHM siblings) on
  /// destruction.
  struct TestDbCleanup
  {
    std::filesystem::path path;
    ~TestDbCleanup()
    {
      std::error_code ec;
      std::filesystem::remove(path, ec);
      std::filesystem::remove(path.string() + "-wal", ec);
      std::filesystem::remove(path.string() + "-shm", ec);
    }
  };

  aw::store::StoreDbConfig MakeTempDbConfig(const std::filesystem::path &db_path)
  {
    aw::store::StoreDbConfig config;
    config.db_path = db_path;
    config.busy_timeout_ms = 2000;
    return config;
  }

  // ── StoreDb Open / Close ──────────────────────────────────────────

  bool TestOpenClose()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_open_close.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    const auto result = db.Open();
    if (!result.ok)
    {
      std::fprintf(stderr, "FAIL TestOpenClose: Open() returned ok=false: %s\n",
                   result.error.c_str());
      return false;
    }
    if (db.db() == nullptr)
    {
      std::fprintf(stderr, "FAIL TestOpenClose: db() is nullptr after Open\n");
      return false;
    }
    db.Close();
    if (db.db() != nullptr)
    {
      std::fprintf(stderr, "FAIL TestOpenClose: db() is not nullptr after Close\n");
      return false;
    }
    return true;
  }

  // ── GetBlock column ordering (regression test for the column-index bug) ──

  bool TestGetBlockColumnOrder()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_getblock_cols.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    auto open_result = db.Open();
    if (!open_result.ok)
    {
      std::fprintf(stderr, "FAIL TestGetBlockColumnOrder: Open failed: %s\n",
                   open_result.error.c_str());
      return false;
    }

    aw::store::StoreApi api(&db);

    // Create a block with known data.
    aw::store::PropertyMap props;
    props["key1"] = {"string", "\"hello\""};

    std::string block_id;
    std::string err;
    if (!api.CreateBlock("test_type", std::nullopt, props, &block_id, &err))
    {
      std::fprintf(stderr, "FAIL TestGetBlockColumnOrder: CreateBlock failed: %s\n",
                   err.c_str());
      return false;
    }
    if (block_id.empty())
    {
      std::fprintf(stderr, "FAIL TestGetBlockColumnOrder: block_id is empty\n");
      return false;
    }

    // Read it back.
    auto block_opt = api.GetBlock(block_id, &err);
    if (!block_opt.has_value())
    {
      std::fprintf(stderr, "FAIL TestGetBlockColumnOrder: GetBlock returned nullopt: %s\n",
                   err.c_str());
      return false;
    }

    const auto &block = block_opt->block;
    const auto now = aw::util::NowUnixMs();

    // Verify that created_at_ms and updated_at_ms are plausible (near now).
    const int64_t delta_created = now - block.created_at_ms;
    const int64_t delta_updated = now - block.updated_at_ms;
    if (delta_created < 0 || delta_created > 60'000)
    {
      std::fprintf(stderr,
                   "FAIL TestGetBlockColumnOrder: created_at_ms=%lld is not near now (%lld); "
                   "likely a column-ordering bug (position was read as created_at_ms)\n",
                   static_cast<long long>(block.created_at_ms),
                   static_cast<long long>(now));
      return false;
    }
    if (delta_updated < 0 || delta_updated > 60'000)
    {
      std::fprintf(stderr,
                   "FAIL TestGetBlockColumnOrder: updated_at_ms=%lld is not near now (%lld); "
                   "likely a column-ordering bug\n",
                   static_cast<long long>(block.updated_at_ms),
                   static_cast<long long>(now));
      return false;
    }

    // position should be 0 for a top-level block (the CREATE TABLE default).
    if (block.position != 0)
    {
      std::fprintf(stderr, "FAIL TestGetBlockColumnOrder: position=%lld, expected 0\n",
                   static_cast<long long>(block.position));
      return false;
    }

    // Verify properties were stored and retrieved.
    if (block_opt->properties.size() != 1)
    {
      std::fprintf(stderr,
                   "FAIL TestGetBlockColumnOrder: expected 1 property, got %zu\n",
                   block_opt->properties.size());
      return false;
    }

    return true;
  }

  // ── CreateBlock + DeleteBlock ─────────────────────────────────────

  bool TestCreateAndDeleteBlock()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_crud.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    if (!db.Open().ok)
    {
      std::fprintf(stderr, "FAIL TestCreateAndDeleteBlock: Open failed\n");
      return false;
    }

    aw::store::StoreApi api(&db);

    // Create.
    std::string block_id;
    std::string err;
    if (!api.CreateBlock("test", std::nullopt, {}, &block_id, &err))
    {
      std::fprintf(stderr, "FAIL TestCreateAndDeleteBlock: CreateBlock: %s\n", err.c_str());
      return false;
    }

    // Verify existence.
    auto block = api.GetBlock(block_id, &err);
    if (!block.has_value())
    {
      std::fprintf(stderr, "FAIL TestCreateAndDeleteBlock: GetBlock after create: %s\n",
                   err.c_str());
      return false;
    }

    // Delete.
    if (!api.DeleteBlock(block_id, false, &err))
    {
      std::fprintf(stderr, "FAIL TestCreateAndDeleteBlock: DeleteBlock: %s\n", err.c_str());
      return false;
    }

    // Verify gone.
    block = api.GetBlock(block_id, &err);
    if (block.has_value())
    {
      std::fprintf(stderr, "FAIL TestCreateAndDeleteBlock: GetBlock after delete returned value\n");
      return false;
    }

    return true;
  }

  // ── UpsertProperty + GetProperties ────────────────────────────────

  bool TestPropertyOps()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_props.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    if (!db.Open().ok)
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: Open failed\n");
      return false;
    }

    aw::store::StoreApi api(&db);

    std::string block_id;
    std::string err;
    if (!api.CreateBlock("test", std::nullopt, {}, &block_id, &err))
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: CreateBlock: %s\n", err.c_str());
      return false;
    }

    // Upsert a property.
    if (!api.UpsertProperty(block_id, "my_key", "number", "42", &err))
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: UpsertProperty: %s\n", err.c_str());
      return false;
    }

    // Read back.
    aw::store::PropertyMap props;
    if (!api.GetProperties(block_id, &props, &err))
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: GetProperties: %s\n", err.c_str());
      return false;
    }
    if (props.count("my_key") == 0)
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: 'my_key' not found in properties\n");
      return false;
    }
    if (props["my_key"].value_type != "number")
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: value_type mismatch: %s\n",
                   props["my_key"].value_type.c_str());
      return false;
    }

    // Delete the property.
    if (!api.DeleteProperty(block_id, "my_key", &err))
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: DeleteProperty: %s\n", err.c_str());
      return false;
    }
    props.clear();
    if (!api.GetProperties(block_id, &props, &err))
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: GetProperties after delete: %s\n", err.c_str());
      return false;
    }
    if (!props.empty())
    {
      std::fprintf(stderr, "FAIL TestPropertyOps: properties not empty after delete\n");
      return false;
    }

    return true;
  }

  // ── Child block ordering ──────────────────────────────────────────

  bool TestChildBlockOrdering()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_child_order.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    if (!db.Open().ok)
    {
      std::fprintf(stderr, "FAIL TestChildBlockOrdering: Open failed\n");
      return false;
    }

    aw::store::StoreApi api(&db);

    // Create parent.
    std::string parent_id;
    std::string err;
    if (!api.CreateBlock("folder", std::nullopt, {}, &parent_id, &err))
    {
      std::fprintf(stderr, "FAIL TestChildBlockOrdering: CreateBlock parent: %s\n",
                   err.c_str());
      return false;
    }

    // Create first child at index 0.
    std::string child1_id;
    if (!api.CreateChildBlock(parent_id, "item", {}, 0, &child1_id, &err))
    {
      std::fprintf(stderr, "FAIL TestChildBlockOrdering: CreateChildBlock #1: %s\n",
                   err.c_str());
      return false;
    }

    // Create second child at index 1.
    std::string child2_id;
    if (!api.CreateChildBlock(parent_id, "item", {}, 1, &child2_id, &err))
    {
      std::fprintf(stderr, "FAIL TestChildBlockOrdering: CreateChildBlock #2: %s\n",
                   err.c_str());
      return false;
    }

    // Create third child inserted at index 0 (before the first two).
    std::string child3_id;
    if (!api.CreateChildBlock(parent_id, "item", {}, 0, &child3_id, &err))
    {
      std::fprintf(stderr, "FAIL TestChildBlockOrdering: CreateChildBlock #3 (at 0): %s\n",
                   err.c_str());
      return false;
    }

    // List ordered.
    std::vector<aw::store::BlockWithProperties> children;
    if (!api.ListChildrenOrdered(parent_id, &children, &err))
    {
      std::fprintf(stderr, "FAIL TestChildBlockOrdering: ListChildrenOrdered: %s\n",
                   err.c_str());
      return false;
    }

    if (children.size() != 3)
    {
      std::fprintf(stderr, "FAIL TestChildBlockOrdering: expected 3 children, got %zu\n",
                   children.size());
      return false;
    }

    // Child inserted at 0 should be first.
    if (children[0].block.id != child3_id)
    {
      std::fprintf(stderr,
                   "FAIL TestChildBlockOrdering: first child expected %s, got %s\n",
                   child3_id.c_str(), children[0].block.id.c_str());
      return false;
    }

    return true;
  }

  // ── Dangling relation detection ───────────────────────────────────

  bool TestDanglingRelations()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_dangling.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    if (!db.Open().ok)
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: Open failed\n");
      return false;
    }

    aw::store::StoreApi api(&db);

    // Create two blocks.
    std::string block_a;
    std::string block_b;
    std::string err;
    if (!api.CreateBlock("test", std::nullopt, {}, &block_a, &err))
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: CreateBlock A: %s\n", err.c_str());
      return false;
    }
    if (!api.CreateBlock("test", std::nullopt, {}, &block_b, &err))
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: CreateBlock B: %s\n", err.c_str());
      return false;
    }

    // Add a relation.
    if (!api.AddRelation(block_a, block_b, "ref", &err))
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: AddRelation: %s\n", err.c_str());
      return false;
    }

    // No dangling relations should exist yet.
    int64_t dangling_count = -1;
    if (!api.CountDanglingRelations(&dangling_count, &err))
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: CountDanglingRelations: %s\n",
                   err.c_str());
      return false;
    }
    if (dangling_count != 0)
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: expected 0 dangling, got %lld\n",
                   static_cast<long long>(dangling_count));
      return false;
    }

    // DeleteBlock is responsible for removing the relations that referenced the
    // deleted block, so a normal delete must NOT leave a dangling row behind.
    if (!api.DeleteBlock(block_b, false, &err))
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: DeleteBlock B: %s\n", err.c_str());
      return false;
    }

    if (!api.CountDanglingRelations(&dangling_count, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestDanglingRelations: CountDanglingRelations after delete: %s\n",
                   err.c_str());
      return false;
    }
    if (dangling_count != 0)
    {
      std::fprintf(stderr,
                   "FAIL TestDanglingRelations: DeleteBlock left %lld dangling relation(s); "
                   "it must delete relations referencing the removed block\n",
                   static_cast<long long>(dangling_count));
      return false;
    }

    // `relations` carries no foreign keys and AddRelation does not validate block
    // existence, so a relation pointing at an unknown id is the shape the integrity
    // sweep actually has to repair (imported/migrated data, interrupted writes).
    if (!api.AddRelation(block_a, "blk_does_not_exist", "ref", &err))
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: AddRelation dangling: %s\n",
                   err.c_str());
      return false;
    }

    if (!api.CountDanglingRelations(&dangling_count, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestDanglingRelations: CountDanglingRelations after inject: %s\n",
                   err.c_str());
      return false;
    }
    if (dangling_count != 1)
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: expected 1 dangling, got %lld\n",
                   static_cast<long long>(dangling_count));
      return false;
    }

    // Clean up dangling relations.
    int64_t removed = 0;
    if (!api.RemoveDanglingRelations(&removed, &err))
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: RemoveDanglingRelations: %s\n",
                   err.c_str());
      return false;
    }
    if (removed != 1)
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: expected 1 removed, got %lld\n",
                   static_cast<long long>(removed));
      return false;
    }

    // Verify clean.
    if (!api.CountDanglingRelations(&dangling_count, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestDanglingRelations: CountDanglingRelations after cleanup: %s\n",
                   err.c_str());
      return false;
    }
    if (dangling_count != 0)
    {
      std::fprintf(stderr, "FAIL TestDanglingRelations: expected 0 after cleanup, got %lld\n",
                   static_cast<long long>(dangling_count));
      return false;
    }

    return true;
  }

  // ── CreateBlock under a parent gets a real position ───────────────

  bool TestCreateBlockUnderParentPosition()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_create_parent_pos.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    if (!db.Open().ok)
    {
      std::fprintf(stderr, "FAIL TestCreateBlockUnderParentPosition: Open failed\n");
      return false;
    }

    aw::store::StoreApi api(&db);

    std::string parent_id;
    std::string err;
    if (!api.CreateBlock("folder", std::nullopt, {}, &parent_id, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestCreateBlockUnderParentPosition: CreateBlock parent: %s\n",
                   err.c_str());
      return false;
    }

    // A block created via CreateBlock with a parent must not land at
    // position 0 ahead of the parent's other children.
    std::string child_id;
    if (!api.CreateBlock("item", parent_id, {}, &child_id, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestCreateBlockUnderParentPosition: CreateBlock child: %s\n",
                   err.c_str());
      return false;
    }
    auto child = api.GetBlock(child_id, &err);
    if (!child.has_value())
    {
      std::fprintf(stderr,
                   "FAIL TestCreateBlockUnderParentPosition: GetBlock child: %s\n",
                   err.c_str());
      return false;
    }
    if (child->block.position == 0)
    {
      std::fprintf(stderr,
                   "FAIL TestCreateBlockUnderParentPosition: child position is 0; "
                   "CreateBlock dropped the position computation\n");
      return false;
    }

    // A second child must sort after the first.
    std::string child2_id;
    if (!api.CreateBlock("item", parent_id, {}, &child2_id, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestCreateBlockUnderParentPosition: CreateBlock child #2: %s\n",
                   err.c_str());
      return false;
    }
    auto child2 = api.GetBlock(child2_id, &err);
    if (!child2.has_value())
    {
      std::fprintf(stderr,
                   "FAIL TestCreateBlockUnderParentPosition: GetBlock child #2: %s\n",
                   err.c_str());
      return false;
    }
    if (child2->block.position <= child->block.position)
    {
      std::fprintf(stderr,
                   "FAIL TestCreateBlockUnderParentPosition: second child position %lld "
                   "does not append after first child position %lld\n",
                   static_cast<long long>(child2->block.position),
                   static_cast<long long>(child->block.position));
      return false;
    }

    return true;
  }

  // ── ReparentBlock cycle rejection ─────────────────────────────────

  bool TestReparentBlockRejectsCycles()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_reparent_cycle.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    if (!db.Open().ok)
    {
      std::fprintf(stderr, "FAIL TestReparentBlockRejectsCycles: Open failed\n");
      return false;
    }

    aw::store::StoreApi api(&db);

    std::string parent_id;
    std::string err;
    if (!api.CreateBlock("folder", std::nullopt, {}, &parent_id, &err))
    {
      std::fprintf(stderr, "FAIL TestReparentBlockRejectsCycles: CreateBlock parent: %s\n",
                   err.c_str());
      return false;
    }
    std::string child_id;
    if (!api.CreateChildBlock(parent_id, "item", {}, 0, &child_id, &err))
    {
      std::fprintf(stderr, "FAIL TestReparentBlockRejectsCycles: CreateChildBlock: %s\n",
                   err.c_str());
      return false;
    }

    // Self-parenting must fail.
    err.clear();
    if (api.ReparentBlock(parent_id, parent_id, 0, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestReparentBlockRejectsCycles: ReparentBlock(x, x) succeeded\n");
      return false;
    }

    // Reparenting an ancestor under its own descendant must fail.
    err.clear();
    if (api.ReparentBlock(parent_id, child_id, 0, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestReparentBlockRejectsCycles: ReparentBlock(parent, child) "
                   "created a cycle\n");
      return false;
    }

    // A legitimate reparent must still work.
    std::string other_id;
    if (!api.CreateBlock("folder", std::nullopt, {}, &other_id, &err))
    {
      std::fprintf(stderr, "FAIL TestReparentBlockRejectsCycles: CreateBlock other: %s\n",
                   err.c_str());
      return false;
    }
    if (!api.ReparentBlock(child_id, other_id, 0, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestReparentBlockRejectsCycles: legitimate reparent failed: %s\n",
                   err.c_str());
      return false;
    }

    return true;
  }

  // ── DeleteBlock cascade terminates on a cyclic DB ─────────────────

  bool TestDeleteBlockCascadeTerminatesOnCycle()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_delete_cycle.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    if (!db.Open().ok)
    {
      std::fprintf(stderr, "FAIL TestDeleteBlockCascadeTerminatesOnCycle: Open failed\n");
      return false;
    }

    aw::store::StoreApi api(&db);

    std::string block_id;
    std::string err;
    if (!api.CreateBlock("test", std::nullopt, {}, &block_id, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestDeleteBlockCascadeTerminatesOnCycle: CreateBlock: %s\n",
                   err.c_str());
      return false;
    }

    // blocks.parent_id has no FK and UpsertBlockRow does not validate, so a
    // corrupted/imported DB can contain a self-parent row. The cascade
    // collection loop must not spin on it.
    aw::store::BlockRow row;
    row.id = block_id;
    row.type = "test";
    row.parent_id = block_id;
    if (!api.UpsertBlockRow(row, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestDeleteBlockCascadeTerminatesOnCycle: UpsertBlockRow: %s\n",
                   err.c_str());
      return false;
    }

    if (!api.DeleteBlock(block_id, true, &err))
    {
      std::fprintf(stderr,
                   "FAIL TestDeleteBlockCascadeTerminatesOnCycle: DeleteBlock: %s\n",
                   err.c_str());
      return false;
    }

    auto gone = api.GetBlock(block_id, &err);
    if (gone.has_value())
    {
      std::fprintf(stderr,
                   "FAIL TestDeleteBlockCascadeTerminatesOnCycle: block still exists\n");
      return false;
    }

    return true;
  }

  // ── 64KB JSON value cap ───────────────────────────────────────────

  bool TestValueSizeCap()
  {
    const auto db_path =
        TestRunRoot() / "integri_test_size_cap.db";
    TestDbCleanup cleanup{db_path};

    aw::store::StoreDb db(MakeTempDbConfig(db_path));
    if (!db.Open().ok)
    {
      std::fprintf(stderr, "FAIL TestValueSizeCap: Open failed\n");
      return false;
    }

    aw::store::StoreApi api(&db);

    std::string block_id;
    std::string err;
    if (!api.CreateBlock("test", std::nullopt, {}, &block_id, &err))
    {
      std::fprintf(stderr, "FAIL TestValueSizeCap: CreateBlock: %s\n", err.c_str());
      return false;
    }

    // A 65KB string value should be rejected.
    std::string large_value(65 * 1024 + 1, 'x');
    std::string large_json = "\"" + large_value + "\"";
    const bool ok = api.UpsertProperty(block_id, "oversized", "string", large_json, &err);
    if (ok)
    {
      std::fprintf(stderr, "FAIL TestValueSizeCap: UpsertProperty should have rejected oversized value\n");
      return false;
    }

    return true;
  }

  // ── Schema version consistency ────────────────────────────────────

  bool TestSchemaVersionMatchesBuildConfig()
  {
    const int latest = aw::store::GetLatestSchemaVersion();
    if (latest != AW_EXPECTED_DB_SCHEMA_VERSION)
    {
      std::fprintf(stderr,
                   "FAIL TestSchemaVersionMatchesBuildConfig: kMigrations[] latest=%d but the "
                   "configure-time parse produced %d; fix the parse in CMakeLists.txt\n",
                   latest, static_cast<int>(AW_EXPECTED_DB_SCHEMA_VERSION));
      return false;
    }
    return true;
  }

} // namespace

int main()
{
  struct TestCase
  {
    const char *name;
    bool (*fn)();
  };

  const TestCase tests[] = {
      {"OpenClose", TestOpenClose},
      {"GetBlockColumnOrder", TestGetBlockColumnOrder},
      {"CreateAndDeleteBlock", TestCreateAndDeleteBlock},
      {"PropertyOps", TestPropertyOps},
      {"ChildBlockOrdering", TestChildBlockOrdering},
      {"CreateBlockUnderParentPosition", TestCreateBlockUnderParentPosition},
      {"ReparentBlockRejectsCycles", TestReparentBlockRejectsCycles},
      {"DeleteBlockCascadeTerminatesOnCycle", TestDeleteBlockCascadeTerminatesOnCycle},
      {"DanglingRelations", TestDanglingRelations},
      {"ValueSizeCap", TestValueSizeCap},
      {"SchemaVersionMatchesBuildConfig", TestSchemaVersionMatchesBuildConfig},
  };

  int passed = 0;
  int failed = 0;

  for (const auto &test : tests)
  {
    std::fprintf(stderr, "  RUN  %s\n", test.name);
    if (test.fn())
    {
      std::fprintf(stderr, "  OK   %s\n", test.name);
      ++passed;
    }
    else
    {
      std::fprintf(stderr, "  FAIL %s\n", test.name);
      ++failed;
    }
  }

  std::fprintf(stderr, "\n%d passed, %d failed, %zu total\n",
               passed, failed, sizeof(tests) / sizeof(tests[0]));

  {
    std::error_code ec;
    std::filesystem::remove_all(TestRunRoot(), ec);
  }
  return failed > 0 ? 1 : 0;
}
