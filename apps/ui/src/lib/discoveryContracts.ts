export type DiscoveryWarning = {
  code: string;
  severity: "info" | "warning" | "error";
  message: string;
  count: number;
  subject_refs?: string[];
  hint?: string | null;
};

export type DiscoveryReport = {
  subject_kind: string;
  total_count: number;
  returned_count: number;
  visible_count: number;
  hidden_count: number;
  policy_filtered_count: number;
  compatibility_filtered_count: number;
  provider_filtered_count: number;
  scope_filtered_count: number;
  env_filtered_count: number;
  search_filtered_count: number;
  deprecated_count: number;
  disabled_count: number;
  warnings: DiscoveryWarning[];
  summary_tags: string[];
  subject_specific?: Record<string, any>;
};

export type DiscoveryResult<TItem> = {
  items: TItem[];
  report: DiscoveryReport;
};

export function unwrapDiscoveryResult<TItem>(payload: any): DiscoveryResult<TItem> {
  if (!payload?.ok || !Array.isArray(payload.items) || !payload.report) {
    throw new Error("discovery query failed");
  }
  return {
    items: payload.items as TItem[],
    report: payload.report as DiscoveryReport,
  };
}

export function formatDiscoveryWarnings(report: DiscoveryReport | undefined): string {
  if (!report || !Array.isArray(report.warnings)) {
    return "";
  }
  return report.warnings
    .map((warning) => warning.message)
    .filter((message): message is string => Boolean(message))
    .join(" ");
}
