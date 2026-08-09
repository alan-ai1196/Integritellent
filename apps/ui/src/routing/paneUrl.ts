export type PaneRoute =
  | { kind: "empty"; raw: string }
  | {
      kind: "web";
      raw: string;
      normalized: string;
      scheme: "http" | "https";
      host: string;
    }
  | {
      kind: "internal";
      raw: string;
      normalized: string;
      page: string;
      path: string[];
      query: URLSearchParams;
      hash: string;
    }
  | {
      kind: "plugin";
      raw: string;
      normalized: string;
      pluginId: string;
      route: string[];
      query: URLSearchParams;
      hash: string;
    }
  | { kind: "invalid"; raw: string; reason: string };

const SEGMENT_RE = /^[a-z0-9-]+$/;
const PAGE_RE = /^[a-z0-9-]+$/;
const PLUGIN_ID_RE = /^[a-z0-9.-]+$/;

function splitPath(pathname: string): string[] {
  if (!pathname) return [];
  return pathname
    .split("/")
    .map((part) => part.trim())
    .filter((part) => part.length > 0)
    .map((part) => decodeURIComponent(part));
}

function normalizePath(parts: string[]): string {
  if (!parts.length) return "";
  return `/${parts.map((part) => encodeURIComponent(part)).join("/")}`;
}

function normalizeUrl(
  scheme: "app" | "plugin",
  host: string,
  pathParts: string[],
  query: URLSearchParams,
  hash: string
): string {
  const queryString = query.toString();
  const hashPart = hash ? `#${hash}` : "";
  const queryPart = queryString ? `?${queryString}` : "";
  return `${scheme}://${host}${normalizePath(pathParts)}${queryPart}${hashPart}`;
}

export function parsePaneUrl(rawInput: string): PaneRoute {
  const raw = (rawInput ?? "").trim();
  if (!raw) {
    return { kind: "empty", raw: rawInput ?? "" };
  }

  let parsed: URL;
  try {
    parsed = new URL(raw);
  } catch {
    return { kind: "invalid", raw, reason: "not a valid URL" };
  }

  const scheme = parsed.protocol.replace(/:$/, "").toLowerCase();
  if (scheme === "http" || scheme === "https") {
    return {
      kind: "web",
      raw,
      normalized: parsed.toString(),
      scheme,
      host: parsed.host.toLowerCase(),
    };
  }

  if (scheme === "app") {
    const page = parsed.hostname.toLowerCase();
    if (!PAGE_RE.test(page)) {
      return { kind: "invalid", raw, reason: "invalid app page segment" };
    }
    const path = splitPath(parsed.pathname);
    if (path.some((segment) => !SEGMENT_RE.test(segment))) {
      return { kind: "invalid", raw, reason: "invalid app path segment" };
    }
    const query = new URLSearchParams(parsed.search);
    const hash = parsed.hash ? parsed.hash.replace(/^#/, "") : "";
    return {
      kind: "internal",
      raw,
      normalized: normalizeUrl("app", page, path, query, hash),
      page,
      path,
      query,
      hash,
    };
  }

  if (scheme === "plugin") {
    const pluginId = parsed.hostname.toLowerCase();
    if (!PLUGIN_ID_RE.test(pluginId)) {
      return { kind: "invalid", raw, reason: "invalid plugin id" };
    }
    const route = splitPath(parsed.pathname);
    if (route.some((segment) => !SEGMENT_RE.test(segment))) {
      return { kind: "invalid", raw, reason: "invalid plugin route segment" };
    }
    const query = new URLSearchParams(parsed.search);
    const hash = parsed.hash ? parsed.hash.replace(/^#/, "") : "";
    return {
      kind: "plugin",
      raw,
      normalized: normalizeUrl("plugin", pluginId, route, query, hash),
      pluginId,
      route,
      query,
      hash,
    };
  }

  return { kind: "invalid", raw, reason: `unsupported scheme: ${scheme}` };
}

export function isWebPaneRoute(route: PaneRoute): route is Extract<PaneRoute, { kind: "web" }> {
  return route.kind === "web";
}

export function initialPaneTitle(rawInput: string): string {
  const route = parsePaneUrl(rawInput);
  if (route.kind === "plugin") {
    return `plugin://${route.pluginId}`;
  }
  if (route.kind !== "internal") {
    return "New Pane";
  }
  if (route.page === "newtab") return "New Pane";
  if (route.page === "workspace-manager") return "Workspace Manager";
  if (route.page === "settings") return "Settings";
  if (route.page === "env" && route.path[0] === "select") return "Environment Picker";
  if (route.page === "env" && route.path[0] === "manager") return "Environment Manager";
  return `app://${route.page}`;
}

