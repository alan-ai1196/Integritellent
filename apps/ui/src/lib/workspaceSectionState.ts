import { useEffect, useRef, useState } from "react";
import {
  createNodeCommand,
  deleteNodeCommand,
  moveNodeCommand,
  reindexAuditCommand,
  setNodeContentCommand,
  setNodeMetaCommand,
} from "./domainCommandContracts";
import {
  getWorkspaceBlock,
  getWorkspaceIndexerStatus,
  getWorkspaceLogEventPayload,
  getWorkspaceOpStatus,
  getWorkspaceRunDetail,
  listWorkspaceChildren,
  listWorkspaceSchemas,
  listWorkspaceViews,
  queryWorkspaceView,
} from "./workspaceQueryContracts";
import {
  OpCancelledError,
  OpTimedOutError,
  waitForOp,
} from "./operationPolling";
import {
  makeTextProp,
  parseSchemaJson,
  type BlockDetailResponse,
  type BlockWithProperties,
  type IndexerStatusResponse,
  type ListSchemasResponse,
  type ListViewsResponse,
  type LogEventPayloadResponse,
  type OpStatusResponse,
  type PropertyValue,
  type QueryViewResponse,
  type QueryViewRow,
  type RunDetailResponse,
  type SchemaRow,
  type ViewCursor,
  type ViewRow,
} from "./workspaceData";

export type WorkspaceSystemBlockDetail = {
  loading: boolean;
  error?: string;
  data?: BlockWithProperties;
};

export type WorkspaceSectionState = {
  workspaceError: string;
  workspaceSchemas: SchemaRow[];
  workspaceViews: ViewRow[];
  workspaceViewId: string;
  workspaceViewName: string;
  workspaceColumns: string[];
  workspaceRows: QueryViewRow[];
  workspaceNextCursor: ViewCursor | null;
  workspacePropTypes: Record<string, string>;
  workspaceLoading: boolean;
  workspaceSchemaId: string;
  workspaceSchemaName: string;
  reindexFromBeginning: boolean;
  reindexBusy: boolean;
  reindexOp: OpStatusResponse | null;
  reindexTimedOut: boolean;
  reindexLastOpId: string;
  indexerStatus: IndexerStatusResponse | null;
  indexerStatusError: string;
  selectedPageId: string;
  pageTitle: string;
  pageChildren: BlockWithProperties[];
  pageChildrenLoading: boolean;
  pageChildrenError: string;
  systemBlockExpanded: Record<string, boolean>;
  systemBlockDetails: Record<string, WorkspaceSystemBlockDetail>;
  selectedRowId: string;
  runDetail: RunDetailResponse | null;
  runDetailLoading: boolean;
  runDetailError: string;
  selectedEventId: string;
  eventPayload: LogEventPayloadResponse | null;
  eventPayloadLoading: boolean;
  eventPayloadError: string;
};

export type WorkspaceSectionActions = {
  selectSchema: (schemaId: string) => void;
  selectView: (viewId: string) => void;
  setReindexFromBeginning: (checked: boolean) => void;
  requestReindex: () => void;
  copyReindexDiagnostics: () => void;
  refreshWorkspaceView: () => void;
  loadMoreWorkspaceRows: () => void;
  selectRow: (rowId: string, schemaId: string) => void;
  setPageTitle: (value: string) => void;
  savePageTitle: () => void;
  toggleSystemBlock: (blockId: string, nextExpanded: boolean) => void;
  copyBlockId: (blockId: string) => void;
  moveChildBlock: (blockId: string, newIndex: number) => void;
  deleteChildBlock: (blockId: string) => void;
  updateChildLocal: (blockId: string, key: string, value: string) => void;
  saveChildProp: (blockId: string, key: string, value: string) => void;
  addChildBlock: (type: "paragraph" | "code") => void;
  loadEventPayload: (eventId: string) => void;
  loadMoreEvents: () => void;
};

type UseWorkspaceSectionStateOptions = {
  activeSection: string;
  copyDiagnostics: (kind: "freeze" | "reindex" | "offline_cache", payload: any) => Promise<void>;
};

export function useWorkspaceSectionState({
  activeSection,
  copyDiagnostics,
}: UseWorkspaceSectionStateOptions) {
  const [workspaceSchemas, setWorkspaceSchemas] = useState<SchemaRow[]>([]);
  const [workspaceViews, setWorkspaceViews] = useState<ViewRow[]>([]);
  const [workspaceViewId, setWorkspaceViewId] = useState<string>("");
  const [workspaceViewName, setWorkspaceViewName] = useState<string>("Runs");
  const [workspaceColumns, setWorkspaceColumns] = useState<string[]>([]);
  const [workspaceRows, setWorkspaceRows] = useState<QueryViewRow[]>([]);
  const [workspaceNextCursor, setWorkspaceNextCursor] = useState<ViewCursor | null>(null);
  const [workspacePropTypes, setWorkspacePropTypes] = useState<Record<string, string>>({});
  const [workspaceLoading, setWorkspaceLoading] = useState<boolean>(false);
  const [workspaceError, setWorkspaceError] = useState<string>("");
  const [workspaceSchemaId, setWorkspaceSchemaId] = useState<string>("");
  const [workspaceSchemaName, setWorkspaceSchemaName] = useState<string>("");
  const [reindexFromBeginning, setReindexFromBeginning] = useState<boolean>(false);
  const [reindexBusy, setReindexBusy] = useState<boolean>(false);
  const [reindexOp, setReindexOp] = useState<OpStatusResponse | null>(null);
  const [reindexTimedOut, setReindexTimedOut] = useState<boolean>(false);
  const [reindexLastOpId, setReindexLastOpId] = useState<string>("");
  const reindexRunRef = useRef<number>(0);
  const [indexerStatus, setIndexerStatus] = useState<IndexerStatusResponse | null>(null);
  const [indexerStatusError, setIndexerStatusError] = useState<string>("");
  const [selectedPageId, setSelectedPageId] = useState<string>("");
  const [pageTitle, setPageTitle] = useState<string>("");
  const [pageChildren, setPageChildren] = useState<BlockWithProperties[]>([]);
  const [pageChildrenLoading, setPageChildrenLoading] = useState<boolean>(false);
  const [pageChildrenError, setPageChildrenError] = useState<string>("");
  const [systemBlockExpanded, setSystemBlockExpanded] = useState<Record<string, boolean>>({});
  const [systemBlockDetails, setSystemBlockDetails] = useState<
    Record<string, WorkspaceSystemBlockDetail>
  >({});
  const [selectedRowId, setSelectedRowId] = useState<string>("");
  const [runDetail, setRunDetail] = useState<RunDetailResponse | null>(null);
  const [runDetailLoading, setRunDetailLoading] = useState<boolean>(false);
  const [runDetailError, setRunDetailError] = useState<string>("");
  const [selectedEventId, setSelectedEventId] = useState<string>("");
  const [eventPayload, setEventPayload] = useState<LogEventPayloadResponse | null>(null);
  const [eventPayloadLoading, setEventPayloadLoading] = useState<boolean>(false);
  const [eventPayloadError, setEventPayloadError] = useState<string>("");

  useEffect(() => {
    if (activeSection !== "Workspace") return;
    let alive = true;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    void (async () => {
      try {
        const schemaResp = await listWorkspaceSchemas<ListSchemasResponse>();
        if (!alive) return;
        const schemas = schemaResp.rows ?? [];
        setWorkspaceSchemas(schemas);
        let nextSchemaId = workspaceSchemaId;
        if (!nextSchemaId || !schemas.find((row) => row.schema_id === nextSchemaId)) {
          const defaultSchema = schemas.find((row) => row.schema_id === "runs") ?? schemas[0];
          nextSchemaId = defaultSchema?.schema_id ?? "";
          setWorkspaceSchemaId(nextSchemaId);
        }
      } catch (error) {
        if (alive) setWorkspaceError((error as Error).message);
      } finally {
        if (alive) setWorkspaceLoading(false);
      }
    })();
    return () => {
      alive = false;
    };
  }, [activeSection, workspaceSchemaId]);

  useEffect(() => {
    if (activeSection !== "Workspace") return;
    if (!workspaceSchemaId) return;
    let alive = true;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    void (async () => {
      try {
        const schemaRow = workspaceSchemas.find((row) => row.schema_id === workspaceSchemaId);
        setWorkspaceSchemaName(schemaRow?.name ?? workspaceSchemaId);
        const parsedSchema = parseSchemaJson(schemaRow?.schema_json);
        const nextTypes: Record<string, string> = {};
        if (parsedSchema?.properties) {
          for (const [key, value] of Object.entries(parsedSchema.properties)) {
            if (value?.type) {
              nextTypes[key] = value.type;
            }
          }
        }
        setWorkspacePropTypes(nextTypes);

        const viewsResp = await listWorkspaceViews<ListViewsResponse>(workspaceSchemaId);
        if (!alive) return;
        const views = viewsResp.rows ?? [];
        setWorkspaceViews(views);
        const nextView =
          views.find((row) => row.view_id === workspaceViewId) ??
          views.find((row) => row.view_id.endsWith("_all")) ??
          views[0];
        if (!nextView) {
          throw new Error("views not found");
        }
        setWorkspaceViewId(nextView.view_id);
        setWorkspaceViewName(nextView.name ?? nextView.view_id);

        const response = await queryWorkspaceView<QueryViewResponse>({
          view_id: nextView.view_id,
        });
        if (!alive) return;
        setWorkspaceColumns(response.columns ?? []);
        setWorkspaceRows(response.rows ?? []);
        setWorkspaceNextCursor(response.next_cursor ?? null);
        setSelectedRowId("");
        setRunDetail(null);
        setSelectedEventId("");
        setEventPayload(null);
        setSelectedPageId("");
      } catch (error) {
        if (alive) setWorkspaceError((error as Error).message);
      } finally {
        if (alive) setWorkspaceLoading(false);
      }
    })();
    return () => {
      alive = false;
    };
  }, [activeSection, workspaceSchemaId, workspaceSchemas, workspaceViewId]);

  useEffect(() => {
    if (activeSection !== "Workbench" && activeSection !== "Workspace") return;
    let alive = true;
    const tick = async () => {
      try {
        const response = await getWorkspaceIndexerStatus<IndexerStatusResponse>();
        if (!alive) return;
        setIndexerStatus(response);
        setIndexerStatusError("");
      } catch (error) {
        if (!alive) return;
        setIndexerStatusError((error as Error).message);
      }
    };
    const id = window.setInterval(tick, 1000);
    void tick();
    return () => {
      alive = false;
      window.clearInterval(id);
    };
  }, [activeSection]);

  useEffect(() => {
    if (activeSection !== "Workspace") return;
    if (workspaceSchemaId !== "pages") {
      setPageChildren([]);
      setPageTitle("");
      setSelectedPageId("");
      return;
    }
    if (!selectedPageId) {
      setPageChildren([]);
      setPageTitle("");
      return;
    }
    let alive = true;
    setPageChildrenLoading(true);
    setPageChildrenError("");
    const currentRow = workspaceRows.find((row) => row.block_id === selectedPageId);
    if (currentRow) {
      setPageTitle(
        typeof currentRow.values?._title === "string" ? currentRow.values._title : ""
      );
    }
    void listWorkspaceChildren<{ ok: boolean; rows: BlockWithProperties[] }>(selectedPageId)
      .then((response) => {
        if (!alive) return;
        setPageChildren(response.rows ?? []);
      })
      .catch((error) => {
        if (alive) setPageChildrenError((error as Error).message);
      })
      .finally(() => {
        if (alive) setPageChildrenLoading(false);
      });
    return () => {
      alive = false;
    };
  }, [activeSection, workspaceSchemaId, selectedPageId, workspaceRows]);

  useEffect(() => {
    setSystemBlockExpanded({});
    setSystemBlockDetails({});
  }, [selectedPageId]);

  useEffect(() => {
    if (activeSection !== "Workspace") return;
    if (workspaceSchemaId !== "runs") return;
    if (!selectedRowId) return;
    let alive = true;
    setRunDetailLoading(true);
    setRunDetailError("");
    void getWorkspaceRunDetail<RunDetailResponse>({
      run_id: selectedRowId,
      events_limit: 100,
    })
      .then((response) => {
        if (!alive) return;
        setRunDetail(response);
        setSelectedEventId("");
        setEventPayload(null);
        setEventPayloadError("");
      })
      .catch((error) => {
        if (!alive) return;
        setRunDetail(null);
        setRunDetailError((error as Error).message);
      })
      .finally(() => {
        if (alive) setRunDetailLoading(false);
      });
    return () => {
      alive = false;
    };
  }, [activeSection, workspaceSchemaId, selectedRowId]);

  async function refreshWorkspaceView(viewId?: string) {
    const targetViewId = viewId || workspaceViewId;
    if (!targetViewId) return;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    try {
      const response = await queryWorkspaceView<QueryViewResponse>({
        view_id: targetViewId,
      });
      setWorkspaceColumns(response.columns ?? []);
      setWorkspaceRows(response.rows ?? []);
      setWorkspaceNextCursor(response.next_cursor ?? null);
      setSelectedRowId("");
      setSelectedPageId("");
      setRunDetail(null);
    } catch (error) {
      setWorkspaceError((error as Error).message);
    } finally {
      setWorkspaceLoading(false);
    }
  }

  async function loadMoreWorkspaceRows() {
    if (!workspaceViewId || !workspaceNextCursor) return;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    try {
      const response = await queryWorkspaceView<QueryViewResponse>({
        view_id: workspaceViewId,
        cursor: workspaceNextCursor,
      });
      setWorkspaceRows((prev) => [...prev, ...(response.rows ?? [])]);
      setWorkspaceNextCursor(response.next_cursor ?? null);
    } catch (error) {
      setWorkspaceError((error as Error).message);
    } finally {
      setWorkspaceLoading(false);
    }
  }

  async function requestReindex() {
    const runToken = ++reindexRunRef.current;
    setWorkspaceError("");
    setReindexOp(null);
    setReindexTimedOut(false);
    setReindexLastOpId("");
    setReindexBusy(true);
    try {
      const start = await reindexAuditCommand<{ op_id: string }>({
        from_beginning: reindexFromBeginning,
      });
      setReindexLastOpId(start.op_id);
      const final = await waitForOp(
        start.op_id,
        (status) => {
          if (reindexRunRef.current === runToken) {
            setReindexOp(status);
          }
        },
        (opId) => getWorkspaceOpStatus<OpStatusResponse>(opId),
        {
          timeoutMs: 30_000,
          pollMs: 250,
          shouldAbort: () => reindexRunRef.current !== runToken,
        }
      );
      if (final.state !== "success") {
        const message = final.error || final.message || "Reindex failed";
        throw new Error(message);
      }
    } catch (error) {
      if (error instanceof OpTimedOutError) {
        setReindexTimedOut(true);
        setWorkspaceError(
          "Reindex is taking longer than expected. You can keep using the app, retry, or copy diagnostics."
        );
      } else if (error instanceof OpCancelledError) {
        // ignore
      } else {
        setWorkspaceError((error as Error).message);
      }
    } finally {
      if (reindexRunRef.current === runToken) {
        setReindexBusy(false);
      }
    }
  }

  async function copyReindexDiagnostics() {
    try {
      await copyDiagnostics("reindex", {
        op_id: reindexLastOpId,
        from_beginning: reindexFromBeginning,
        timed_out: reindexTimedOut,
        status: reindexOp,
      });
    } catch {
      // ignore clipboard failures
    }
  }

  async function reloadPageChildren() {
    if (!selectedPageId) return;
    setPageChildrenLoading(true);
    setPageChildrenError("");
    try {
      const response = await listWorkspaceChildren<{ ok: boolean; rows: BlockWithProperties[] }>(
        selectedPageId
      );
      setPageChildren(response.rows ?? []);
    } catch (error) {
      setPageChildrenError((error as Error).message);
    } finally {
      setPageChildrenLoading(false);
    }
  }

  async function savePageTitle() {
    if (!selectedPageId) return;
    setPageChildrenError("");
    try {
      await setNodeMetaCommand({
        node_id: selectedPageId,
        meta: { _title: makeTextProp(pageTitle) },
      });
      setWorkspaceRows((prev) =>
        prev.map((row) =>
          row.block_id === selectedPageId
            ? { ...row, values: { ...row.values, _title: pageTitle } }
            : row
        )
      );
    } catch (error) {
      setPageChildrenError((error as Error).message);
    }
  }

  function updateChildLocal(blockId: string, key: string, value: string) {
    setPageChildren((prev) =>
      prev.map((child) => {
        if (child.block.id !== blockId) return child;
        return {
          ...child,
          properties: { ...child.properties, [key]: makeTextProp(value) },
        };
      })
    );
  }

  async function saveChildProp(blockId: string, key: string, value: string) {
    try {
      if (key === "text" || key === "code") {
        await setNodeContentCommand({
          node_id: blockId,
          content: { [key]: makeTextProp(value) },
        });
      } else {
        await setNodeMetaCommand({
          node_id: blockId,
          meta: { [key]: makeTextProp(value) },
        });
      }
    } catch (error) {
      setPageChildrenError((error as Error).message);
    }
  }

  async function copyBlockId(blockId: string) {
    try {
      await navigator.clipboard.writeText(blockId);
    } catch {
    }
  }

  async function loadSystemBlock(blockId: string) {
    if (systemBlockDetails[blockId]?.loading || systemBlockDetails[blockId]?.data) {
      return;
    }
    setSystemBlockDetails((prev) => ({
      ...prev,
      [blockId]: { loading: true },
    }));
    try {
      const response = await getWorkspaceBlock<BlockDetailResponse>(blockId);
      setSystemBlockDetails((prev) => ({
        ...prev,
        [blockId]: {
          loading: false,
          data: { block: response.block, properties: response.properties },
        },
      }));
    } catch (error) {
      setSystemBlockDetails((prev) => ({
        ...prev,
        [blockId]: { loading: false, error: (error as Error).message },
      }));
    }
  }

  async function addChildBlock(type: "paragraph" | "code") {
    if (!selectedPageId) return;
    const content: Record<string, PropertyValue> = {};
    const meta: Record<string, PropertyValue> = {};
    if (type === "paragraph") {
      content.text = makeTextProp("");
    } else {
      meta.language = makeTextProp("plaintext");
      content.code = makeTextProp("");
    }
    setPageChildrenError("");
    try {
      await createNodeCommand({
        parent_node_id: selectedPageId,
        node_kind: type,
        content,
        meta,
        insert_index: pageChildren.length,
      });
      await reloadPageChildren();
    } catch (error) {
      setPageChildrenError((error as Error).message);
    }
  }

  async function moveChildBlock(blockId: string, newIndex: number) {
    if (!selectedPageId) return;
    setPageChildrenError("");
    try {
      await moveNodeCommand({
        parent_node_id: selectedPageId,
        node_id: blockId,
        new_index: newIndex,
      });
      await reloadPageChildren();
    } catch (error) {
      setPageChildrenError((error as Error).message);
    }
  }

  async function deleteChildBlock(blockId: string) {
    setPageChildrenError("");
    try {
      await deleteNodeCommand({ node_id: blockId, cascade: true });
      await reloadPageChildren();
    } catch (error) {
      setPageChildrenError((error as Error).message);
    }
  }

  async function loadMoreEvents() {
    if (!selectedRowId || !runDetail?.events_next_cursor) return;
    setRunDetailLoading(true);
    setRunDetailError("");
    try {
      const response = await getWorkspaceRunDetail<RunDetailResponse>({
        run_id: selectedRowId,
        events_limit: 100,
        events_cursor: runDetail.events_next_cursor,
      });
      setRunDetail((prev) => {
        if (!prev) return response;
        return {
          ...prev,
          events: [...prev.events, ...(response.events ?? [])],
          events_next_cursor: response.events_next_cursor ?? null,
        };
      });
    } catch (error) {
      setRunDetailError((error as Error).message);
    } finally {
      setRunDetailLoading(false);
    }
  }

  async function loadEventPayload(eventId: string) {
    setSelectedEventId(eventId);
    setEventPayloadLoading(true);
    setEventPayloadError("");
    try {
      const response = await getWorkspaceLogEventPayload<LogEventPayloadResponse>(eventId);
      setEventPayload(response);
    } catch (error) {
      setEventPayload(null);
      setEventPayloadError((error as Error).message);
    } finally {
      setEventPayloadLoading(false);
    }
  }

  const state: WorkspaceSectionState = {
    workspaceError,
    workspaceSchemas,
    workspaceViews,
    workspaceViewId,
    workspaceViewName,
    workspaceColumns,
    workspaceRows,
    workspaceNextCursor,
    workspacePropTypes,
    workspaceLoading,
    workspaceSchemaId,
    workspaceSchemaName,
    reindexFromBeginning,
    reindexBusy,
    reindexOp,
    reindexTimedOut,
    reindexLastOpId,
    indexerStatus,
    indexerStatusError,
    selectedPageId,
    pageTitle,
    pageChildren,
    pageChildrenLoading,
    pageChildrenError,
    systemBlockExpanded,
    systemBlockDetails,
    selectedRowId,
    runDetail,
    runDetailLoading,
    runDetailError,
    selectedEventId,
    eventPayload,
    eventPayloadLoading,
    eventPayloadError,
  };

  const actions: WorkspaceSectionActions = {
    selectSchema: setWorkspaceSchemaId,
    selectView: setWorkspaceViewId,
    setReindexFromBeginning,
    requestReindex: () => {
      void requestReindex();
    },
    copyReindexDiagnostics: () => {
      void copyReindexDiagnostics();
    },
    refreshWorkspaceView: () => {
      void refreshWorkspaceView();
    },
    loadMoreWorkspaceRows: () => {
      void loadMoreWorkspaceRows();
    },
    selectRow: (rowId, schemaId) => {
      setSelectedRowId(rowId);
      if (schemaId === "pages") {
        setSelectedPageId(rowId);
      } else {
        setSelectedPageId("");
      }
    },
    setPageTitle,
    savePageTitle: () => {
      void savePageTitle();
    },
    toggleSystemBlock: (blockId, nextExpanded) => {
      setSystemBlockExpanded((prev) => ({
        ...prev,
        [blockId]: nextExpanded,
      }));
      if (nextExpanded) {
        void loadSystemBlock(blockId);
      }
    },
    copyBlockId: (blockId) => {
      void copyBlockId(blockId);
    },
    moveChildBlock: (blockId, newIndex) => {
      void moveChildBlock(blockId, newIndex);
    },
    deleteChildBlock: (blockId) => {
      void deleteChildBlock(blockId);
    },
    updateChildLocal,
    saveChildProp: (blockId, key, value) => {
      void saveChildProp(blockId, key, value);
    },
    addChildBlock: (type) => {
      void addChildBlock(type);
    },
    loadEventPayload: (eventId) => {
      void loadEventPayload(eventId);
    },
    loadMoreEvents: () => {
      void loadMoreEvents();
    },
  };

  return {
    state,
    actions,
  };
}
