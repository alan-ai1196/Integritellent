export type AppLocale = "en-US";

export const DEFAULT_LOCALE: AppLocale = "en-US";
export const SUPPORTED_LOCALES: AppLocale[] = ["en-US"];

type Dictionary = Record<string, string>;

const EN_US: Dictionary = {
  "settings.locale.label": "Language",
  "settings.locale.description": "UI language (requires restart)",
  "settings.locale.restart_required": "Saved. Restart to apply.",
  "settings.locale.restart_hint": "Restart required",
  "plugin.pane.default_title": "Plugin Pane",
  "plugin.pane.route_label": "plugin:// route",
  "plugin.pane.plugin_label": "Plugin",
  "plugin.pane.settings_label": "Settings",
  "plugin.not_found.title": "Plugin Not Found",
  "plugin.not_found.body": "No pane renderer registered for:",
  "plugin.none_loaded": "No plugins loaded. Place plugin manifests under",
};

const LOCALE_TABLE: Record<AppLocale, Dictionary> = {
  "en-US": EN_US,
};

export function normalizeLocale(input: string | undefined | null): AppLocale {
  if (!input) return DEFAULT_LOCALE;
  const lower = input.toLowerCase();
  if (lower === "en-us" || lower === "en_us" || lower === "en") {
    return "en-US";
  }
  return DEFAULT_LOCALE;
}

export function createTranslator(locale: string | undefined | null) {
  const normalized = normalizeLocale(locale);
  const dict = LOCALE_TABLE[normalized] ?? LOCALE_TABLE[DEFAULT_LOCALE];
  return (key: string, fallback?: string): string => {
    return dict[key] ?? fallback ?? key;
  };
}

