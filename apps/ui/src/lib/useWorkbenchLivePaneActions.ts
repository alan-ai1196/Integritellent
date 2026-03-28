import React from "react";

import {
  attachRuntimePane,
  detachRuntimePane,
  navigateRuntimePane,
  setRuntimePaneBounds,
} from "./liveRuntimeContracts";
import {
  getOfflineArtifacts,
  hasOfflineMhtml,
  type LivePaneState,
  type LiveStateResponse,
  type WorkbenchPane,
  type WorkbenchTab,
} from "./workbenchShell";
import { isWebPaneRoute, type PaneRoute } from "../routing/paneUrl";

type SetState<T> = React.Dispatch<React.SetStateAction<T>>;

type UseWorkbenchLivePaneActionsOptions = {
  activeTabId: string;
  workbenchTabs: WorkbenchTab[];
  liveStates: Record<string, LivePaneState>;
  liveStatesRef: React.MutableRefObject<Record<string, LivePaneState>>;
  closingPanesRef: React.MutableRefObject<Set<string>>;
  closingTabsRef: React.MutableRefObject<Set<string>>;
  liveAttachPendingRef: React.MutableRefObject<Set<string>>;
  liveBoundsPendingRef: React.MutableRefObject<Set<string>>;
  liveBoundsInFlightRef: React.MutableRefObject<Set<string>>;
  liveBoundsLastSentKeyRef: React.MutableRefObject<Record<string, string>>;
  liveBoundsRafRef: React.MutableRefObject<number | null>;
  panesRef: React.MutableRefObject<WorkbenchPane[]>;
  setLiveError: (message: string) => void;
  setPanePreviewModes: SetState<Record<string, "screenshot" | "offline">>;
  setPaneAutoLiveDisabled: SetState<Record<string, boolean>>;
  updateTabResumeState: (tabId: string, resumeState: string) => Promise<void>;
  setActiveTabRaw: (tabId: string) => Promise<void>;
  upsertLiveStateLocal: (state: LivePaneState) => void;
  clearLiveStateLocal: (paneId: string) => void;
  parseNavigablePaneRoute: (raw: string) => PaneRoute;
  startOfflineCache: (
    tab: WorkbenchTab,
    reason: string,
    opts?: { timeoutMs?: number; paneId?: string }
  ) => Promise<unknown>;
  isPaneQuickResumeEnabledById: (paneId: string) => boolean;
};

const LIVE_INSET_PX = 8;

export function useWorkbenchLivePaneActions({
  activeTabId,
  workbenchTabs,
  liveStates,
  liveStatesRef,
  closingPanesRef,
  closingTabsRef,
  liveAttachPendingRef,
  liveBoundsPendingRef,
  liveBoundsInFlightRef,
  liveBoundsLastSentKeyRef,
  liveBoundsRafRef,
  panesRef,
  setLiveError,
  setPanePreviewModes,
  setPaneAutoLiveDisabled,
  updateTabResumeState,
  setActiveTabRaw,
  upsertLiveStateLocal,
  clearLiveStateLocal,
  parseNavigablePaneRoute,
  startOfflineCache,
  isPaneQuickResumeEnabledById,
}: UseWorkbenchLivePaneActionsOptions) {
  const runLiveCommand = React.useCallback(
    async <T extends Record<string, any>>(promise: Promise<T>, opts?: { silent?: boolean }) => {
      try {
        const resp = await promise;
        if (!opts?.silent) {
          setLiveError("");
        }
        return resp;
      } catch (error) {
        if (!opts?.silent) {
          setLiveError((error as Error).message);
        }
        return null;
      }
    },
    [setLiveError]
  );

  const getPaneBounds = React.useCallback((paneId: string) => {
    const element = document.querySelector(`[data-pane-id="${paneId}"]`) as HTMLElement | null;
    if (!element) return null;
    const body = element.querySelector(".pane-body") as HTMLElement | null;
    if (!body) return null;
    const rect = body.getBoundingClientRect();
    const inset = LIVE_INSET_PX;
    const x = rect.left + inset;
    const y = rect.top + inset;
    const w = Math.max(1, rect.width - inset * 2);
    const h = Math.max(1, rect.height - inset * 2);
    const scale = window.devicePixelRatio || 1;
    return {
      x: Math.round(x * scale),
      y: Math.round(y * scale),
      w: Math.round(w * scale),
      h: Math.round(h * scale),
    };
  }, []);

  const syncLiveBounds = React.useCallback(
    async (paneId: string) => {
      if (!paneId) return;
      if (closingPanesRef.current.has(paneId)) return;

      const state = liveStatesRef.current[paneId];
      if (!state?.attached) return;

      const bounds = getPaneBounds(paneId);
      if (!bounds) return;

      const key = `${bounds.x},${bounds.y},${bounds.w},${bounds.h}`;
      if (liveBoundsLastSentKeyRef.current[paneId] === key) return;
      if (liveBoundsInFlightRef.current.has(paneId)) return;

      liveBoundsInFlightRef.current.add(paneId);
      try {
        const resp = await runLiveCommand(
          setRuntimePaneBounds({ pane_id: paneId, bounds }, { timeoutMs: 2000 }),
          { silent: true }
        );
        if (resp) {
          liveBoundsLastSentKeyRef.current[paneId] = key;
        }
      } finally {
        liveBoundsInFlightRef.current.delete(paneId);
      }
    },
    [
      closingPanesRef,
      getPaneBounds,
      liveBoundsInFlightRef,
      liveBoundsLastSentKeyRef,
      liveStatesRef,
      runLiveCommand,
    ]
  );

  const queueLiveBoundsSync = React.useCallback(
    (paneId: string) => {
      liveBoundsPendingRef.current.add(paneId);
      if (liveBoundsRafRef.current !== null) return;
      liveBoundsRafRef.current = window.requestAnimationFrame(() => {
        const pending = Array.from(liveBoundsPendingRef.current);
        liveBoundsPendingRef.current.clear();
        liveBoundsRafRef.current = null;
        for (const id of pending) {
          void syncLiveBounds(id);
        }
      });
    },
    [liveBoundsPendingRef, liveBoundsRafRef, syncLiveBounds]
  );

  const queueAllLiveBoundsSync = React.useCallback(() => {
    for (const [paneId, state] of Object.entries(liveStatesRef.current)) {
      if (state?.attached) {
        if (closingPanesRef.current.has(paneId)) continue;
        queueLiveBoundsSync(paneId);
      }
    }
  }, [closingPanesRef, liveStatesRef, queueLiveBoundsSync]);

  const waitForPaneBounds = React.useCallback(
    async (paneId: string, timeoutMs = 1000) => {
      const started = Date.now();
      while (Date.now() - started < timeoutMs) {
        const bounds = getPaneBounds(paneId);
        if (bounds) return bounds;
        await new Promise<void>((resolve) => window.setTimeout(resolve, 50));
      }
      return null;
    },
    [getPaneBounds]
  );

  const detachLive = React.useCallback(
    async (paneId: string, opts?: { skipCache?: boolean }) => {
      setLiveError("");
      if (!paneId) return;
      const prevState = liveStates[paneId];
      const quickResumeEnabled = isPaneQuickResumeEnabledById(paneId);
      if (!opts?.skipCache && quickResumeEnabled && prevState?.attached && prevState.tab_id) {
        const tab = workbenchTabs.find((row) => row.tab_id === prevState.tab_id) || null;
        if (tab) {
          await startOfflineCache(tab, "live_detach", { paneId });
        }
      }
      const detached = await runLiveCommand(detachRuntimePane(paneId));
      if (!detached) {
        return;
      }
      clearLiveStateLocal(paneId);
      if (prevState?.tab_id) {
        const tab = workbenchTabs.find((row) => row.tab_id === prevState.tab_id) || null;
        const artifacts = getOfflineArtifacts(tab);
        let nextState = "unloaded";
        if (quickResumeEnabled) {
          if (hasOfflineMhtml(tab)) {
            nextState = "offline_ready";
          } else if (artifacts) {
            nextState = "offline_unavailable";
          }
        }
        await updateTabResumeState(prevState.tab_id, nextState);
      }
    },
    [
      clearLiveStateLocal,
      isPaneQuickResumeEnabledById,
      liveStates,
      runLiveCommand,
      setLiveError,
      startOfflineCache,
      updateTabResumeState,
      workbenchTabs,
    ]
  );

  const attachLive = React.useCallback(
    async (pane: WorkbenchPane, opts?: { url?: string; silent?: boolean }) => {
      if (!pane?.pane_id || !pane?.tab_id) return;
      if (closingPanesRef.current.has(pane.pane_id)) return;
      if (closingTabsRef.current.has(pane.tab_id)) return;
      if (!opts?.silent) {
        setLiveError("");
      }
      const bounds = await waitForPaneBounds(pane.pane_id);
      if (closingPanesRef.current.has(pane.pane_id)) return;
      if (closingTabsRef.current.has(pane.tab_id)) return;
      if (!bounds) {
        if (!opts?.silent) {
          setLiveError("Live attach failed: pane bounds unavailable.");
        }
        return;
      }
      const resp = await runLiveCommand<LiveStateResponse>(
        attachRuntimePane<LiveStateResponse>(
          {
            pane_id: pane.pane_id,
            tab_id: pane.tab_id,
            bounds,
          },
          { timeoutMs: 5000 }
        )
      );
      if (!resp) return;
      if (resp.state?.pane_id) {
        upsertLiveStateLocal(resp.state);
      }
      setPanePreviewModes((prev) => ({ ...prev, [pane.pane_id]: "screenshot" }));
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
      await updateTabResumeState(pane.tab_id, "live_loading");
      if (activeTabId !== pane.tab_id) {
        await setActiveTabRaw(pane.tab_id);
      }

      const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id);
      const targetUrl = opts?.url ?? tab?.url_last ?? "";
      const route = parseNavigablePaneRoute(targetUrl);
      if (targetUrl && !isWebPaneRoute(route)) {
        if (!opts?.silent) {
          setLiveError("Live attach is only available for http(s) URLs.");
        }
        await detachLive(pane.pane_id, { skipCache: true });
        return;
      }
      if (targetUrl && isWebPaneRoute(route)) {
        const navigateResp = await runLiveCommand(
          navigateRuntimePane(pane.pane_id, route.normalized, { timeoutMs: 5000 }),
          { silent: true }
        );
        if (navigateResp) {
          upsertLiveStateLocal({
            ...(liveStatesRef.current[pane.pane_id] ?? resp.state ?? null),
            attached: true,
            pane_id: pane.pane_id,
            tab_id: pane.tab_id,
            url: route.normalized,
            loading: true,
          } as LivePaneState);
        }
      }
    },
    [
      activeTabId,
      closingPanesRef,
      closingTabsRef,
      detachLive,
      liveStatesRef,
      parseNavigablePaneRoute,
      runLiveCommand,
      setActiveTabRaw,
      setLiveError,
      setPaneAutoLiveDisabled,
      setPanePreviewModes,
      updateTabResumeState,
      upsertLiveStateLocal,
      waitForPaneBounds,
      workbenchTabs,
    ]
  );

  const ensureLiveForPane = React.useCallback(
    async (pane: WorkbenchPane, opts?: { url?: string }) => {
      if (!pane?.pane_id) return;
      if (liveStates[pane.pane_id]?.attached) return;
      const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id);
      const targetUrl = opts?.url ?? tab?.url_last ?? "";
      const route = parseNavigablePaneRoute(targetUrl);
      if (!isWebPaneRoute(route)) return;
      if (liveAttachPendingRef.current.has(pane.pane_id)) return;
      liveAttachPendingRef.current.add(pane.pane_id);
      try {
        await attachLive(pane, { url: route.normalized, silent: true });
      } finally {
        liveAttachPendingRef.current.delete(pane.pane_id);
      }
    },
    [attachLive, liveAttachPendingRef, liveStates, parseNavigablePaneRoute, workbenchTabs]
  );

  const detachAllLive = React.useCallback(
    async (opts?: { skipCache?: boolean }) => {
      const paneIds = Object.keys(liveStates);
      for (const paneId of paneIds) {
        await detachLive(paneId, opts);
      }
    },
    [detachLive, liveStates]
  );

  const navigateLive = React.useCallback(
    async (paneId: string, url: string) => {
      const route = parseNavigablePaneRoute(url);
      if (!isWebPaneRoute(route)) {
        await detachLive(paneId, { skipCache: true });
        return;
      }
      const state = liveStates[paneId];
      if (!state?.attached) {
        setLiveError("Live pane is not attached for this pane.");
        return;
      }
      const resp = await runLiveCommand<{ ok: boolean }>(
        navigateRuntimePane(paneId, route.normalized)
      );
      if (!resp) return;
      upsertLiveStateLocal({
        ...(state ?? null),
        pane_id: paneId,
        tab_id: state.tab_id,
        attached: true,
        url: route.normalized,
        loading: true,
      } as LivePaneState);
    },
    [detachLive, liveStates, parseNavigablePaneRoute, runLiveCommand, setLiveError, upsertLiveStateLocal]
  );

  return {
    runLiveCommand,
    queueLiveBoundsSync,
    queueAllLiveBoundsSync,
    attachLive,
    ensureLiveForPane,
    detachLive,
    detachAllLive,
    navigateLive,
    syncLiveBounds,
  };
}
