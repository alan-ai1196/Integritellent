import { isWebPaneRoute, parsePaneUrl, type PaneRoute } from "../routing/paneUrl";
import {
  getOfflineArtifacts,
  hasOfflineMhtml,
  offlineAssetUrl,
  type LivePaneState,
  type WorkbenchPane,
  type WorkbenchTab,
} from "./workbenchShell";

type BuildWorkbenchPaneViewModelOptions = {
  pane: WorkbenchPane;
  tab: WorkbenchTab | null;
  liveState: LivePaneState | null;
  liveTabIds: Set<string>;
  activeWorkspaceId: string;
  previewMode: string;
  quickResumeEnabled: boolean;
  isMaximized: boolean;
  headerEditKind: "none" | "address" | "note";
  headerEditPaneId?: string;
};

export type WorkbenchPaneViewModel = {
  resumeState: string;
  route: PaneRoute;
  isLivePane: boolean;
  isMaximized: boolean;
  canBack: boolean;
  canForward: boolean;
  canReload: boolean;
  backTitle: string;
  forwardTitle: string;
  reloadTitle: string;
  artifacts: Record<string, any> | null;
  isWebRoute: boolean;
  isInternalRoute: boolean;
  isPluginRoute: boolean;
  screenshotUrl: string;
  canOfflinePreview: boolean;
  showOfflinePreview: boolean;
  paneDisplayName: string;
  isAddressEditing: boolean;
  isNoteEditing: boolean;
  isHeaderEditing: boolean;
  quickResumeTitle: string;
  showLiveAttach: boolean;
  showPreviewToggle: boolean;
  previewToggleTitle: string;
};

function getEffectiveResumeState(tab: WorkbenchTab | null, liveTabIds: Set<string>) {
  if (!tab) return "unloaded";
  const state = tab.resume_state || "unloaded";
  if (state.startsWith("live_") && !liveTabIds.has(tab.tab_id)) {
    return hasOfflineMhtml(tab) ? "offline_ready" : "unloaded";
  }
  return state;
}

export function buildWorkbenchPaneViewModel({
  pane,
  tab,
  liveState,
  liveTabIds,
  activeWorkspaceId,
  previewMode,
  quickResumeEnabled,
  isMaximized,
  headerEditKind,
  headerEditPaneId,
}: BuildWorkbenchPaneViewModelOptions): WorkbenchPaneViewModel {
  const resumeState = getEffectiveResumeState(tab, liveTabIds);
  const isLivePane = Boolean(liveState?.attached);
  const canBack = Boolean(liveState?.attached && liveState.can_back);
  const canForward = Boolean(liveState?.attached && liveState.can_forward);
  const canReload = Boolean(liveState?.attached);
  const backTitle = !liveState?.attached
    ? "Back disabled: pane is not live."
    : canBack
      ? "Back"
      : "No back history.";
  const forwardTitle = !liveState?.attached
    ? "Forward disabled: pane is not live."
    : canForward
      ? "Forward"
      : "No forward history.";
  const reloadTitle = !liveState?.attached ? "Reload disabled: pane is not live." : "Reload";
  const artifacts = getOfflineArtifacts(tab);
  const route = parsePaneUrl(tab?.url_last || "");
  const isWebRoute = isWebPaneRoute(route);
  const isInternalRoute = route.kind === "internal";
  const isPluginRoute = route.kind === "plugin";
  const screenshotRel =
    artifacts && typeof artifacts.screenshot_relpath === "string"
      ? artifacts.screenshot_relpath
      : "";
  const screenshotUrl =
    screenshotRel && activeWorkspaceId ? offlineAssetUrl(activeWorkspaceId, screenshotRel) : "";
  const canOfflinePreview =
    isWebRoute &&
    resumeState === "offline_ready" &&
    Boolean(artifacts && typeof artifacts.mhtml_relpath === "string");
  const showOfflinePreview =
    Boolean(canOfflinePreview) &&
    previewMode === "offline" &&
    !isLivePane &&
    Boolean(activeWorkspaceId);
  const paneNote = typeof pane.note === "string" ? pane.note : "";
  const routeTitle =
    route.kind === "internal"
      ? `app://${route.page}`
      : route.kind === "plugin"
        ? `plugin://${route.pluginId}`
        : "Untitled tab";
  const paneTitleText = tab?.title_last || routeTitle;
  const paneDisplayName = paneNote.trim().length > 0 ? paneNote : paneTitleText;
  const isAddressEditing = headerEditKind === "address" && headerEditPaneId === pane.pane_id;
  const isNoteEditing = headerEditKind === "note" && headerEditPaneId === pane.pane_id;
  const isHeaderEditing = isAddressEditing || isNoteEditing;
  const quickResumeTitle = quickResumeEnabled
    ? "Quick Resume enabled (click to disable)"
    : "Quick Resume disabled (click to enable)";
  const showLiveAttach = isWebRoute && !isLivePane;
  const showPreviewToggle = Boolean(canOfflinePreview) && !isLivePane;
  const previewToggleTitle = showOfflinePreview ? "Show screenshot" : "Offline preview";

  return {
    resumeState,
    route,
    isLivePane,
    isMaximized,
    canBack,
    canForward,
    canReload,
    backTitle,
    forwardTitle,
    reloadTitle,
    artifacts,
    isWebRoute,
    isInternalRoute,
    isPluginRoute,
    screenshotUrl,
    canOfflinePreview,
    showOfflinePreview,
    paneDisplayName,
    isAddressEditing,
    isNoteEditing,
    isHeaderEditing,
    quickResumeTitle,
    showLiveAttach,
    showPreviewToggle,
    previewToggleTitle,
  };
}
