import React from "react";
import {
    DEFAULT_MAX_QUERY_CHARS,
    DEFAULT_SEARCH_ENGINE_URL_TEMPLATE,
    type LinkOpenMode,
} from "../dock/commandDock";
import {
    DEFAULT_LOCALE,
    normalizeLocale,
    SUPPORTED_LOCALES,
    type AppLocale,
} from "../i18n";
import { invokeCapability, queryCapability } from "./capabilityContracts";
import { nativeCall } from "./nativeBridge";

export type RenderBackend = "auto" | "gl" | "d3d11" | "d3d11on12";

export type ShareDefaults = {
    include_urls: boolean;
    include_scroll: boolean;
    include_screenshot: boolean;
    include_mhtml: boolean;
};

export type StorageGovernanceSettings = {
    global_limit_bytes?: number;
    gc_interval_hours?: number;
    silent_gc?: boolean;
    degraded_mode?: boolean;
    limits?: Record<string, number>;
    scopes?: Record<string, number>;
};

export type StorageUsageState = {
    total_bytes?: number;
    categories?: Record<string, number>;
};

export type StorageGcCandidate = {
    category: string;
    path: string;
    bytes: number;
};

type UiSettingsResponse = {
    ok: boolean;
    settings_schema_version?: number;
    locale?: string;
    supported_locales?: string[];
    developer_mode?: boolean;
    dev_ui_forced?: boolean;
    offline_cache_max_mhtml_mb?: number;
    share_defaults?: ShareDefaults;
    share_sensitive_prompt_ack?: boolean;
    search_engine_url_template?: string;
    max_query_chars?: number;
    link_open_mode?: LinkOpenMode;
    dock_mru?: string[];
    render_backend?: RenderBackend;
    render_auto_fallback?: boolean;
    render_effective?: string;
    render_recommended?: string;
    render_dx12_available?: boolean;
    render_fallback_applied?: boolean;
    render_fallback_reason?: string;
    storage_governance?: StorageGovernanceSettings;
    storage_usage?: StorageUsageState;
};

type StorageGovernanceResponse = {
    ok: boolean;
    storage_governance?: StorageGovernanceSettings;
    usage?: StorageUsageState;
    over_quota?: boolean;
    bytes_to_free?: number;
    degraded_mode?: boolean;
    candidates?: StorageGcCandidate[];
    applied?: boolean;
    ignored?: boolean;
    deleted_entries?: number;
    freed_bytes?: number;
};

type PendingShareToggle = {
    key: keyof ShareDefaults;
    value: boolean;
};

function isRenderBackend(value: any): value is RenderBackend {
    return (
        value === "auto" ||
        value === "gl" ||
        value === "d3d11" ||
        value === "d3d11on12"
    );
}

export function useUiSettingsState() {
    const [developerMode, setDeveloperMode] = React.useState<boolean>(false);
    const [developerModeForced, setDeveloperModeForced] = React.useState<boolean>(false);
    const [offlineCacheMaxMb, setOfflineCacheMaxMb] = React.useState<number>(50);
    const [offlineCacheMaxMbDraft, setOfflineCacheMaxMbDraft] = React.useState<string>("50");
    const [renderBackend, setRenderBackend] = React.useState<RenderBackend>("auto");
    const [renderAutoFallback, setRenderAutoFallback] = React.useState<boolean>(true);
    const [renderEffective, setRenderEffective] = React.useState<string>("");
    const [renderRecommended, setRenderRecommended] = React.useState<string>("");
    const [renderDx12Available, setRenderDx12Available] = React.useState<boolean | null>(null);
    const [renderFallbackApplied, setRenderFallbackApplied] = React.useState<boolean>(false);
    const [renderFallbackReason, setRenderFallbackReason] = React.useState<string>("");
    const [renderRestartNeeded, setRenderRestartNeeded] = React.useState<boolean>(false);
    const [settingsSchemaVersion, setSettingsSchemaVersion] = React.useState<number>(0);
    const [uiLocale, setUiLocale] = React.useState<AppLocale>(DEFAULT_LOCALE);
    const [supportedLocales, setSupportedLocales] = React.useState<AppLocale[]>([...SUPPORTED_LOCALES]);
    const [localeRestartNeeded, setLocaleRestartNeeded] = React.useState<boolean>(false);
    const [searchEngineUrlTemplate, setSearchEngineUrlTemplate] = React.useState<string>(
        DEFAULT_SEARCH_ENGINE_URL_TEMPLATE
    );
    const [maxQueryChars, setMaxQueryChars] = React.useState<number>(DEFAULT_MAX_QUERY_CHARS);
    const [linkOpenMode, setLinkOpenMode] = React.useState<LinkOpenMode>("child");
    const [dockMru, setDockMru] = React.useState<string[]>([]);
    const [storageGovernance, setStorageGovernance] = React.useState<StorageGovernanceSettings | null>(null);
    const [storageUsage, setStorageUsage] = React.useState<StorageUsageState | null>(null);
    const [storageCandidates, setStorageCandidates] = React.useState<StorageGcCandidate[]>([]);
    const [storageOverQuota, setStorageOverQuota] = React.useState<boolean>(false);
    const [storageBusy, setStorageBusy] = React.useState<boolean>(false);
    const [storageError, setStorageError] = React.useState<string>("");
    const [storageGlobalLimitMbDraft, setStorageGlobalLimitMbDraft] = React.useState<string>("2048");
    const [storageGcIntervalHoursDraft, setStorageGcIntervalHoursDraft] = React.useState<string>("24");
    const [shareIncludeUrls, setShareIncludeUrls] = React.useState<boolean>(false);
    const [shareIncludeScroll, setShareIncludeScroll] = React.useState<boolean>(false);
    const [shareIncludeScreenshot, setShareIncludeScreenshot] = React.useState<boolean>(false);
    const [shareIncludeMhtml, setShareIncludeMhtml] = React.useState<boolean>(false);
    const [shareSensitivePromptAck, setShareSensitivePromptAck] = React.useState<boolean>(false);
    const [shareSensitivePromptOpen, setShareSensitivePromptOpen] = React.useState<boolean>(false);
    const [shareSensitivePromptDontAsk, setShareSensitivePromptDontAsk] = React.useState<boolean>(false);
    const [sharePendingToggle, setSharePendingToggle] = React.useState<PendingShareToggle | null>(null);

    const currentShareDefaults = React.useCallback((): ShareDefaults => ({
        include_urls: shareIncludeUrls,
        include_scroll: shareIncludeScroll,
        include_screenshot: shareIncludeScreenshot,
        include_mhtml: shareIncludeMhtml,
    }), [shareIncludeMhtml, shareIncludeScreenshot, shareIncludeScroll, shareIncludeUrls]);

    const loadUiSettings = React.useCallback(async () => {
        try {
            const resp = await queryCapability<UiSettingsResponse>("builtin.ui.settings.query");
            const forced = Boolean(resp.dev_ui_forced);
            setDeveloperMode(Boolean(resp.developer_mode) || forced);
            setDeveloperModeForced(forced);
            if (typeof resp.settings_schema_version === "number") {
                setSettingsSchemaVersion(Math.max(0, Math.floor(resp.settings_schema_version)));
            } else {
                setSettingsSchemaVersion(0);
            }
            if (Array.isArray(resp.supported_locales)) {
                const normalized = Array.from(
                    new Set(
                        resp.supported_locales
                            .filter((item): item is string => typeof item === "string")
                            .map((item) => normalizeLocale(item))
                    )
                );
                setSupportedLocales(normalized.length ? normalized : [...SUPPORTED_LOCALES]);
            } else {
                setSupportedLocales([...SUPPORTED_LOCALES]);
            }
            setUiLocale(normalizeLocale(resp.locale));
            setLocaleRestartNeeded(false);
            if (typeof resp.offline_cache_max_mhtml_mb === "number") {
                setOfflineCacheMaxMb(resp.offline_cache_max_mhtml_mb);
                setOfflineCacheMaxMbDraft(String(resp.offline_cache_max_mhtml_mb));
            }
            if (resp.share_defaults) {
                setShareIncludeUrls(Boolean(resp.share_defaults.include_urls));
                setShareIncludeScroll(Boolean(resp.share_defaults.include_scroll));
                setShareIncludeScreenshot(Boolean(resp.share_defaults.include_screenshot));
                setShareIncludeMhtml(Boolean(resp.share_defaults.include_mhtml));
            }
            setShareSensitivePromptAck(Boolean(resp.share_sensitive_prompt_ack));
            if (typeof resp.search_engine_url_template === "string" && resp.search_engine_url_template.trim()) {
                setSearchEngineUrlTemplate(resp.search_engine_url_template);
            } else {
                setSearchEngineUrlTemplate(DEFAULT_SEARCH_ENGINE_URL_TEMPLATE);
            }
            if (typeof resp.max_query_chars === "number") {
                const nextCap = Math.max(64, Math.min(4096, Math.floor(resp.max_query_chars)));
                setMaxQueryChars(nextCap);
            } else {
                setMaxQueryChars(DEFAULT_MAX_QUERY_CHARS);
            }
            if (resp.link_open_mode === "here" || resp.link_open_mode === "child") {
                setLinkOpenMode(resp.link_open_mode);
            } else {
                setLinkOpenMode("child");
            }
            if (Array.isArray(resp.dock_mru)) {
                setDockMru(resp.dock_mru.filter((item): item is string => typeof item === "string"));
            } else {
                setDockMru([]);
            }
            if (isRenderBackend(resp.render_backend)) {
                setRenderBackend(resp.render_backend);
            }
            if (typeof resp.render_auto_fallback === "boolean") {
                setRenderAutoFallback(resp.render_auto_fallback);
            }
            if (typeof resp.render_effective === "string") {
                setRenderEffective(resp.render_effective);
            }
            if (typeof resp.render_recommended === "string") {
                setRenderRecommended(resp.render_recommended);
            }
            if (typeof resp.render_dx12_available === "boolean") {
                setRenderDx12Available(resp.render_dx12_available);
            } else {
                setRenderDx12Available(null);
            }
            if (typeof resp.render_fallback_applied === "boolean") {
                setRenderFallbackApplied(resp.render_fallback_applied);
            } else {
                setRenderFallbackApplied(false);
            }
            if (typeof resp.render_fallback_reason === "string") {
                setRenderFallbackReason(resp.render_fallback_reason);
            } else {
                setRenderFallbackReason("");
            }
            if (resp.storage_governance && typeof resp.storage_governance === "object") {
                setStorageGovernance(resp.storage_governance);
                if (typeof resp.storage_governance.global_limit_bytes === "number") {
                    setStorageGlobalLimitMbDraft(
                        String(Math.max(1, Math.floor(resp.storage_governance.global_limit_bytes / (1024 * 1024))))
                    );
                }
                if (typeof resp.storage_governance.gc_interval_hours === "number") {
                    setStorageGcIntervalHoursDraft(String(resp.storage_governance.gc_interval_hours));
                }
            } else {
                setStorageGovernance(null);
            }
            if (resp.storage_usage && typeof resp.storage_usage === "object") {
                setStorageUsage(resp.storage_usage);
            } else {
                setStorageUsage(null);
            }
            setRenderRestartNeeded(false);
        } catch {
            setDeveloperMode(false);
            setDeveloperModeForced(false);
            setSettingsSchemaVersion(0);
            setUiLocale(DEFAULT_LOCALE);
            setSupportedLocales([...SUPPORTED_LOCALES]);
            setLocaleRestartNeeded(false);
            setSearchEngineUrlTemplate(DEFAULT_SEARCH_ENGINE_URL_TEMPLATE);
            setMaxQueryChars(DEFAULT_MAX_QUERY_CHARS);
            setLinkOpenMode("child");
            setDockMru([]);
            setStorageGovernance(null);
            setStorageUsage(null);
            setStorageCandidates([]);
            setStorageOverQuota(false);
            setStorageError("");
        }
    }, []);

    const updateDeveloperMode = React.useCallback(async (nextEnabled: boolean) => {
        const prev = developerMode;
        setDeveloperMode(nextEnabled);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                developer_mode: nextEnabled,
            });
        } catch {
            setDeveloperMode(prev);
        }
    }, [developerMode]);

    const updateLocaleSetting = React.useCallback(async (nextLocaleValue: string) => {
        const nextLocale = normalizeLocale(nextLocaleValue);
        if (nextLocale === uiLocale) return;
        const prevLocale = uiLocale;
        const prevSchemaVersion = settingsSchemaVersion;
        setUiLocale(nextLocale);
        setLocaleRestartNeeded(true);
        try {
            const resp = await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                locale: nextLocale,
            });
            const normalized = normalizeLocale(typeof resp.locale === "string" ? resp.locale : nextLocale);
            setUiLocale(normalized);
            if (typeof resp.settings_schema_version === "number") {
                setSettingsSchemaVersion(Math.max(0, Math.floor(resp.settings_schema_version)));
            }
        } catch {
            setUiLocale(prevLocale);
            setSettingsSchemaVersion(prevSchemaVersion);
            setLocaleRestartNeeded(false);
        }
    }, [settingsSchemaVersion, uiLocale]);

    const updateSearchEngineUrlTemplate = React.useCallback(async (nextTemplate: string) => {
        const sanitized = nextTemplate.trim() || DEFAULT_SEARCH_ENGINE_URL_TEMPLATE;
        const prev = searchEngineUrlTemplate;
        setSearchEngineUrlTemplate(sanitized);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                search_engine_url_template: sanitized,
            });
        } catch {
            setSearchEngineUrlTemplate(prev);
        }
    }, [searchEngineUrlTemplate]);

    const updateMaxQueryCharsSetting = React.useCallback(async (nextCap: number) => {
        const prev = maxQueryChars;
        const sanitized = Math.max(64, Math.min(4096, Math.floor(nextCap)));
        setMaxQueryChars(sanitized);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                max_query_chars: sanitized,
            });
        } catch {
            setMaxQueryChars(prev);
        }
    }, [maxQueryChars]);

    const updateLinkOpenModeSetting = React.useCallback(async (nextMode: LinkOpenMode) => {
        const mode: LinkOpenMode = nextMode === "here" ? "here" : "child";
        const prev = linkOpenMode;
        setLinkOpenMode(mode);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                link_open_mode: mode,
            });
        } catch {
            setLinkOpenMode(prev);
        }
    }, [linkOpenMode]);

    const persistDockMru = React.useCallback(async (next: string[]) => {
        const normalized = Array.from(new Set(next.filter((item) => item && item.trim().length > 0))).slice(0, 40);
        setDockMru(normalized);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                dock_mru: normalized,
            });
        } catch {
        }
    }, []);

    const refreshStorageGovernance = React.useCallback(async () => {
        try {
            const resp = await queryCapability<StorageGovernanceResponse>("builtin.storage.governance.query");
            if (resp.storage_governance) {
                setStorageGovernance(resp.storage_governance);
            }
            if (resp.usage) {
                setStorageUsage(resp.usage);
            }
            setStorageOverQuota(Boolean(resp.over_quota));
            setStorageCandidates(Array.isArray(resp.candidates) ? resp.candidates : []);
        } catch (e) {
            setStorageError((e as Error).message);
        }
    }, []);

    const applyStorageGovernanceSettings = React.useCallback(async () => {
        setStorageBusy(true);
        setStorageError("");
        try {
            const globalLimitMb = Math.max(1, parseInt(storageGlobalLimitMbDraft || "0", 10) || 2048);
            const gcIntervalHours = Math.max(1, parseInt(storageGcIntervalHoursDraft || "0", 10) || 24);
            const next: StorageGovernanceSettings = {
                ...(storageGovernance ?? {}),
                global_limit_bytes: globalLimitMb * 1024 * 1024,
                gc_interval_hours: gcIntervalHours,
            };
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                storage_governance: next,
            });
            await refreshStorageGovernance();
        } catch (e) {
            setStorageError((e as Error).message);
        } finally {
            setStorageBusy(false);
        }
    }, [refreshStorageGovernance, storageGcIntervalHoursDraft, storageGlobalLimitMbDraft, storageGovernance]);

    const runStorageGc = React.useCallback(async (approve: boolean, ignore: boolean) => {
        setStorageBusy(true);
        setStorageError("");
        try {
            await invokeCapability<StorageGovernanceResponse>("builtin.storage.gc.run", { approve, ignore });
            await refreshStorageGovernance();
            await loadUiSettings();
        } catch (e) {
            setStorageError((e as Error).message);
        } finally {
            setStorageBusy(false);
        }
    }, [loadUiSettings, refreshStorageGovernance]);

    const updateOfflineCacheMaxMb = React.useCallback(async (nextValue: number) => {
        const prev = offlineCacheMaxMb;
        const sanitized = Math.max(1, nextValue);
        setOfflineCacheMaxMb(sanitized);
        setOfflineCacheMaxMbDraft(String(sanitized));
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                offline_cache_max_mhtml_mb: sanitized,
            });
        } catch {
            setOfflineCacheMaxMb(prev);
            setOfflineCacheMaxMbDraft(String(prev));
        }
    }, [offlineCacheMaxMb]);

    const updateRenderBackend = React.useCallback(async (next: RenderBackend) => {
        const prev = renderBackend;
        setRenderBackend(next);
        setRenderRestartNeeded(true);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                render_backend: next,
            });
        } catch {
            setRenderBackend(prev);
            setRenderRestartNeeded(false);
        }
    }, [renderBackend]);

    const updateRenderAutoFallback = React.useCallback(async (next: boolean) => {
        const prev = renderAutoFallback;
        setRenderAutoFallback(next);
        setRenderRestartNeeded(true);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                render_auto_fallback: next,
            });
        } catch {
            setRenderAutoFallback(prev);
            setRenderRestartNeeded(false);
        }
    }, [renderAutoFallback]);

    const applyShareDefaults = React.useCallback(async (next: ShareDefaults) => {
        const prev = currentShareDefaults();
        setShareIncludeUrls(next.include_urls);
        setShareIncludeScroll(next.include_scroll);
        setShareIncludeScreenshot(next.include_screenshot);
        setShareIncludeMhtml(next.include_mhtml);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                share_defaults: next,
            });
        } catch {
            setShareIncludeUrls(prev.include_urls);
            setShareIncludeScroll(prev.include_scroll);
            setShareIncludeScreenshot(prev.include_screenshot);
            setShareIncludeMhtml(prev.include_mhtml);
        }
    }, [currentShareDefaults]);

    const updateShareSensitiveAck = React.useCallback(async (next: boolean) => {
        const prev = shareSensitivePromptAck;
        setShareSensitivePromptAck(next);
        try {
            await invokeCapability<UiSettingsResponse>("builtin.ui.settings.update", {
                share_sensitive_prompt_ack: next,
            });
        } catch {
            setShareSensitivePromptAck(prev);
        }
    }, [shareSensitivePromptAck]);

    const requestShareToggle = React.useCallback((key: keyof ShareDefaults, value: boolean) => {
        if (value && !shareSensitivePromptAck) {
            setSharePendingToggle({ key, value });
            setShareSensitivePromptOpen(true);
            return;
        }
        const next = { ...currentShareDefaults(), [key]: value };
        void applyShareDefaults(next as ShareDefaults);
    }, [applyShareDefaults, currentShareDefaults, shareSensitivePromptAck]);

    const confirmShareSensitivePrompt = React.useCallback(async (confirmed: boolean) => {
        const pending = sharePendingToggle;
        setSharePendingToggle(null);
        setShareSensitivePromptOpen(false);
        if (!confirmed || !pending) {
            setShareSensitivePromptDontAsk(false);
            return;
        }
        const next = { ...currentShareDefaults(), [pending.key]: pending.value };
        await applyShareDefaults(next as ShareDefaults);
        if (shareSensitivePromptDontAsk) {
            await updateShareSensitiveAck(true);
        }
        setShareSensitivePromptDontAsk(false);
    }, [applyShareDefaults, currentShareDefaults, sharePendingToggle, shareSensitivePromptDontAsk, updateShareSensitiveAck]);

    return {
        developerMode,
        developerModeForced,
        offlineCacheMaxMb,
        offlineCacheMaxMbDraft,
        setOfflineCacheMaxMbDraft,
        renderBackend,
        renderAutoFallback,
        renderEffective,
        renderRecommended,
        renderDx12Available,
        renderFallbackApplied,
        renderFallbackReason,
        renderRestartNeeded,
        settingsSchemaVersion,
        uiLocale,
        supportedLocales,
        localeRestartNeeded,
        searchEngineUrlTemplate,
        maxQueryChars,
        linkOpenMode,
        dockMru,
        storageGovernance,
        storageUsage,
        storageCandidates,
        storageOverQuota,
        storageBusy,
        storageError,
        storageGlobalLimitMbDraft,
        setStorageGlobalLimitMbDraft,
        storageGcIntervalHoursDraft,
        setStorageGcIntervalHoursDraft,
        shareIncludeUrls,
        shareIncludeScroll,
        shareIncludeScreenshot,
        shareIncludeMhtml,
        shareSensitivePromptAck,
        shareSensitivePromptOpen,
        shareSensitivePromptDontAsk,
        setShareSensitivePromptDontAsk,
        loadUiSettings,
        updateDeveloperMode,
        updateLocaleSetting,
        updateSearchEngineUrlTemplate,
        updateMaxQueryCharsSetting,
        updateLinkOpenModeSetting,
        persistDockMru,
        refreshStorageGovernance,
        applyStorageGovernanceSettings,
        runStorageGc,
        updateOfflineCacheMaxMb,
        updateRenderBackend,
        updateRenderAutoFallback,
        requestShareToggle,
        confirmShareSensitivePrompt,
    };
}
