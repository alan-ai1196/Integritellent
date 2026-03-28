export type ViewCursor = { updated_at: number; id: string };
export type EventCursor = { ts_ms: number; event_id: string };

export type SchemaRow = {
  schema_id: string;
  name: string | null;
  schema_json: string;
};

export type ViewRow = {
  view_id: string;
  schema_id: string;
  name: string | null;
  view_type: string;
  view_json: string;
};

export type PropertyValue = { value_type: string; value_json: string };

export type Block = {
  id: string;
  type: string;
  parent_id: string | null;
  created_at_ms: number;
  updated_at_ms: number;
};

export type BlockWithProperties = {
  block: Block;
  properties: Record<string, PropertyValue>;
};

export type BlockDetailResponse = {
  ok: boolean;
  block: Block;
  properties: Record<string, PropertyValue>;
  updated_at: number;
};

export type LogEventRow = {
  event_id: string;
  source: string;
  file_path: string;
  file_offset: number;
  byte_len: number;
  payload_hash: string;
  ts_ms: number;
  event_type: string;
  run_id: string | null;
  event_seq: number | null;
  summary: string | null;
};

export type QueryViewRow = {
  block_id: string;
  updated_at: number;
  values: Record<string, any>;
};

export type ListSchemasResponse = {
  ok: boolean;
  rows: SchemaRow[];
};

export type ListViewsResponse = {
  ok: boolean;
  rows: ViewRow[];
};

export type QueryViewResponse = {
  ok: boolean;
  schema_id: string;
  columns: string[];
  rows: QueryViewRow[];
  next_cursor?: ViewCursor | null;
};

export type RunDetailResponse = {
  ok: boolean;
  run: BlockWithProperties;
  rebuilds: BlockWithProperties[];
  events: LogEventRow[];
  events_next_cursor?: EventCursor | null;
};

export type LogEventPayloadResponse = {
  ok: boolean;
  meta: LogEventRow;
  payload: any;
};

export type IndexerStatusResponse = {
  ok: boolean;
  state: string;
  last_index_time: number;
  last_offset: number;
  last_error: string;
};

export type OpStatusResponse = {
  ok: boolean;
  op_id: string;
  kind: string;
  state: "pending" | "running" | "success" | "failed" | string;
  started_at_ms: number;
  updated_at_ms: number;
  ended_at_ms: number;
  message?: string;
  details?: any;
  error_code?: number;
  error?: string;
};

type SchemaJson = {
  schema_id?: string;
  block_type?: string;
  title_key?: string;
  properties?: Record<string, { type?: string }>;
};

function parseValueJson(valueJson?: string) {
  if (!valueJson) return null;
  try {
    return JSON.parse(valueJson);
  } catch {
    return null;
  }
}

export function propString(props: Record<string, PropertyValue>, key: string) {
  const raw = props[key]?.value_json;
  const parsed = parseValueJson(raw);
  return typeof parsed === "string" ? parsed : "";
}

export function propNumber(props: Record<string, PropertyValue>, key: string) {
  const raw = props[key]?.value_json;
  const parsed = parseValueJson(raw);
  return typeof parsed === "number" ? parsed : null;
}

export function formatTs(ms?: number | null) {
  if (!ms) return "";
  const d = new Date(ms);
  return d.toLocaleString();
}

export function shortText(value: string, max = 32) {
  if (value.length <= max) return value;
  return `${value.slice(0, max - 3)}...`;
}

export function parseSchemaJson(raw?: string): SchemaJson | null {
  if (!raw) return null;
  try {
    return JSON.parse(raw) as SchemaJson;
  } catch {
    return null;
  }
}

export function columnLabel(key: string) {
  switch (key) {
    case "_title":
      return "Title";
    case "_status":
      return "Status";
    case "_origin":
      return "Origin";
    case "_url":
      return "URL";
    case "_started_at":
      return "Started";
    case "_ended_at":
      return "Ended";
    default:
      return key.startsWith("_") ? key.slice(1) : key;
  }
}

const systemPreviewKeys = [
  "_title",
  "_status",
  "_reason",
  "_error",
  "_origin",
  "_url",
  "_started_at",
  "_ended_at",
] as const;

function formatPreviewValue(key: string, props: Record<string, PropertyValue>) {
  const raw = props[key]?.value_json;
  const parsed = parseValueJson(raw);
  if (parsed === null || parsed === undefined) return null;
  if ((key === "_started_at" || key === "_ended_at") && typeof parsed === "number") {
    return formatTs(parsed);
  }
  if (typeof parsed === "string") {
    return parsed.length ? shortText(parsed, 80) : "(empty)";
  }
  if (typeof parsed === "number" || typeof parsed === "boolean") {
    return String(parsed);
  }
  return shortText(JSON.stringify(parsed), 80);
}

export function buildPreviewEntries(props: Record<string, PropertyValue>) {
  const entries: { key: string; label: string; value: string }[] = [];
  for (const key of systemPreviewKeys) {
    const value = formatPreviewValue(key, props);
    if (value === null) continue;
    entries.push({ key, label: columnLabel(key), value });
  }
  return entries;
}

export function formatViewValue(value: any, valueType?: string) {
  if (value === null || value === undefined) return "-";
  if (valueType === "timestamp" && typeof value === "number") {
    return formatTs(value);
  }
  if (typeof value === "string") {
    return shortText(value, 36);
  }
  if (typeof value === "number") {
    return value.toString();
  }
  return shortText(JSON.stringify(value), 36);
}

export function makeTextProp(value: string): PropertyValue {
  return { value_type: "text", value_json: JSON.stringify(value ?? "") };
}
