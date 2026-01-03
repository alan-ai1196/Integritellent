#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "store/dtos.h"

namespace aw::store {

class StoreDb;

class StoreApi {
 public:
  explicit StoreApi(StoreDb* db);

  bool CreateBlock(const std::string& type, const std::optional<std::string>& parent_id,
                   const PropertyMap& props, std::string* out_block_id,
                   std::string* error);
  bool CreateChildBlock(const std::string& parent_id, const std::string& type,
                        const PropertyMap& props, int insert_index,
                        std::string* out_block_id, std::string* error);
  bool UpsertBlockRow(const BlockRow& block, std::string* error);
  std::optional<BlockWithProperties> GetBlock(const std::string& block_id,
                                              std::string* error) const;
  bool UpdateBlock(const std::string& block_id, const PropertyMap& patch_props,
                   int64_t updated_at_ms, std::string* error);
  bool UpdateBlockProps(const std::string& block_id, const PropertyMap& patch_props,
                        std::string* error);
  bool DeleteBlock(const std::string& block_id, bool cascade_children, std::string* error);
  bool ListChildren(const std::string& parent_id, std::vector<BlockRow>* out,
                    std::string* error) const;
  bool ListChildrenOrdered(const std::string& parent_id,
                           std::vector<BlockWithProperties>* out,
                           std::string* error) const;
  bool MoveChildBlock(const std::string& parent_id, const std::string& block_id,
                      int new_index, std::string* error);
  bool ReparentBlock(const std::string& block_id, const std::string& new_parent_id,
                     int insert_index, std::string* error);

  bool UpsertProperty(const std::string& block_id, const std::string& key,
                      const std::string& value_type, const std::string& value_json,
                      std::string* error);
  bool DeleteProperty(const std::string& block_id, const std::string& key,
                      std::string* error);
  bool GetProperties(const std::string& block_id, PropertyMap* out,
                     std::string* error) const;

  bool AddRelation(const std::string& from_id, const std::string& to_id,
                   const std::string& rel_type, std::string* error);
  bool RemoveRelation(const std::string& from_id, const std::string& to_id,
                      const std::string& rel_type, std::string* error);
  bool ListRelationsFrom(const std::string& from_id, const std::string& rel_type,
                         std::vector<RelationRow>* out, std::string* error) const;
  bool ListRelationsTo(const std::string& to_id, const std::string& rel_type,
                       std::vector<RelationRow>* out, std::string* error) const;
  bool ListOrphanBlocks(int limit, std::vector<BlockRow>* out, std::string* error) const;
  bool CountChildBlocks(const std::string& parent_id, int64_t* out,
                        std::string* error) const;
  bool CountRelationsForBlock(const std::string& block_id, int64_t* out_from,
                              int64_t* out_to, std::string* error) const;
  bool ListDanglingRelations(int limit, std::vector<RelationIntegrityRow>* out,
                             std::string* error) const;
  bool CountDanglingRelations(int64_t* out, std::string* error) const;
  bool RemoveDanglingRelations(int64_t* out_removed, std::string* error);

  bool RunInTransaction(const std::function<bool(StoreApi&)>& fn, std::string* error);

  bool UpsertSchema(const std::string& schema_id, const std::optional<std::string>& name,
                    const std::string& schema_json, std::string* error);
  std::optional<SchemaRow> GetSchema(const std::string& schema_id,
                                     std::string* error) const;
  bool ListSchemas(std::vector<SchemaRow>* out, std::string* error) const;
  bool GetSchemaVersion(int* version, std::string* error) const;
  bool ListSchemaVersions(std::vector<SchemaVersionRow>* out,
                          std::string* error) const;

  bool UpsertView(const std::string& view_id, const std::string& schema_id,
                  const std::optional<std::string>& name, const std::string& view_type,
                  const std::string& view_json, std::string* error);
  bool ListViews(const std::string& schema_id, std::vector<ViewRow>* out,
                 std::string* error) const;
  std::optional<ViewRow> GetView(const std::string& view_id, std::string* error) const;

  bool QueryView(const std::string& view_id, const ViewQueryParams& params,
                 ViewQueryResult* out, std::string* error) const;

  bool QueryRuns(const RunQueryParams& params, RunQueryResult* out,
                 std::string* error) const;
  bool QueryLogEventsByRun(const LogEventQueryParams& params,
                           LogEventQueryResult* out, std::string* error) const;

  std::optional<LogIndexStateRow> GetLogIndexState(const std::string& source,
                                                   std::string* error) const;
  bool ListLogIndexStates(std::vector<LogIndexStateRow>* out, std::string* error) const;
  bool UpsertLogIndexState(const LogIndexStateRow& state, std::string* error);
  bool InsertLogEventIndex(const LogEventIndexRow& row, std::string* error);
  std::optional<LogEventIndexRow> GetLogEventIndex(const std::string& event_id,
                                                   std::string* error) const;
  bool CountLogEventIndexBySource(const std::string& source, int64_t* out,
                                  std::string* error) const;

 private:
  StoreDb* db_ = nullptr;
};

}  // namespace aw::store
