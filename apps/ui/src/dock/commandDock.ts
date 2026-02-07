export type LinkOpenMode = "child" | "here";

export type DockMatchCandidate = {
  id: string;
  label: string;
  matchText?: string;
};

export const DEFAULT_SEARCH_ENGINE_URL_TEMPLATE =
  "https://www.bing.com/search?q={query}";
export const DEFAULT_MAX_QUERY_CHARS = 512;

export const SEARCH_ENGINE_PRESETS = [
  "https://www.bing.com/search?q={query}",
  "https://www.google.com/search?q={query}",
  "https://duckduckgo.com/?q={query}",
  "https://search.brave.com/search?q={query}",
] as const;

function safeTrim(value: string): string {
  return (value ?? "").trim();
}

export function isLikelyUrlInput(rawInput: string): boolean {
  const raw = safeTrim(rawInput);
  if (!raw) return false;
  if (/\s/.test(raw)) return false;
  if (/^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(raw)) {
    return true;
  }
  // Domain-like host/path (example.com, foo.bar/baz).
  return /^[a-z0-9.-]+\.[a-z]{2,}(?:[/:?#]|$)/i.test(raw);
}

export function normalizeDockPrefix(rawInput: string): string {
  return safeTrim(rawInput).toLowerCase();
}

export function buildNavigationQuery(rawInput: string, maxCharsInput: number): {
  rawQuery: string;
  queryForNav: string;
  truncated: boolean;
  maxChars: number;
} {
  const rawQuery = rawInput ?? "";
  const cleaned = safeTrim(rawQuery);
  const maxChars = Number.isFinite(maxCharsInput)
    ? Math.max(64, Math.min(4096, Math.floor(maxCharsInput)))
    : DEFAULT_MAX_QUERY_CHARS;
  const truncated = cleaned.length > maxChars;
  const queryForNav = truncated ? cleaned.slice(0, maxChars) : cleaned;
  return {
    rawQuery,
    queryForNav,
    truncated,
    maxChars,
  };
}

export function applySearchEngineTemplate(templateInput: string, queryForNav: string): string {
  const template = safeTrim(templateInput) || DEFAULT_SEARCH_ENGINE_URL_TEMPLATE;
  const encoded = encodeURIComponent(queryForNav);
  if (template.includes("{query}")) {
    return template.split("{query}").join(encoded);
  }
  const separator = template.includes("?") ? "&" : "?";
  return `${template}${separator}q=${encoded}`;
}

export function rankDockMatches<T extends DockMatchCandidate>(
  candidates: T[],
  query: string,
  mruIds: string[]
): T[] {
  const normalizedQuery = normalizeDockPrefix(query);
  const mruRank = new Map<string, number>();
  for (let i = 0; i < mruIds.length; i += 1) {
    const id = mruIds[i];
    if (!mruRank.has(id)) {
      mruRank.set(id, i);
    }
  }

  return candidates
    .filter((item) => {
      if (!normalizedQuery) return true;
      const hay = normalizeDockPrefix(item.matchText || item.label);
      return hay.startsWith(normalizedQuery);
    })
    .sort((a, b) => {
      const rankA = mruRank.has(a.id) ? (mruRank.get(a.id) as number) : Number.MAX_SAFE_INTEGER;
      const rankB = mruRank.has(b.id) ? (mruRank.get(b.id) as number) : Number.MAX_SAFE_INTEGER;
      if (rankA !== rankB) {
        return rankA - rankB;
      }
      return a.label.localeCompare(b.label, undefined, { sensitivity: "base" });
    });
}
