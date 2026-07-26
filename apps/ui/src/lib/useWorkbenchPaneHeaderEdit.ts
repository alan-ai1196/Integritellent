import React from "react";
import { type WorkbenchPane, type WorkbenchTab, type LivePaneState } from "./workbenchShell";

export type PaneHeaderEdit =
  | { kind: "none" }
  | { kind: "address"; pane_id: string; value: string }
  | { kind: "note"; pane_id: string; value: string };

type UseWorkbenchPaneHeaderEditOptions = {
  panesRef: React.MutableRefObject<WorkbenchPane[]>;
  liveStatesRef: React.MutableRefObject<Record<string, LivePaneState>>;
  workbenchTabs: WorkbenchTab[];
  setWorkbenchPanes: React.Dispatch<React.SetStateAction<WorkbenchPane[]>>;
  setWorkspaceActionError: (message: string) => void;
  focusPane: (paneId: string) => Promise<void>;
  updateTabUrl: (tabId: string, nextUrl: string) => Promise<void>;
  navigateLive: (paneId: string, url: string) => Promise<void>;
  updateDesktopNode: (nodeId: string, patch: Record<string, any>) => Promise<unknown>;
  normalizeUrlInput: (raw: string) => string;
};

export function useWorkbenchPaneHeaderEdit({
  panesRef,
  liveStatesRef,
  workbenchTabs,
  setWorkbenchPanes,
  setWorkspaceActionError,
  focusPane,
  updateTabUrl,
  navigateLive,
  updateDesktopNode,
  normalizeUrlInput,
}: UseWorkbenchPaneHeaderEditOptions) {
  const [paneHeaderEdit, setPaneHeaderEdit] = React.useState<PaneHeaderEdit>({ kind: "none" });
  const paneHeaderEditRef = React.useRef<PaneHeaderEdit>({ kind: "none" });
  const paneHeaderEditInputRef = React.useRef<HTMLInputElement | null>(null);
  const paneHeaderClickTimerRef = React.useRef<number | null>(null);

  React.useEffect(() => {
    paneHeaderEditRef.current = paneHeaderEdit;
  }, [paneHeaderEdit]);

  // Depend on the edit-session identity only (kind + pane), not the whole
  // object: updatePaneHeaderEditValue returns a new object per keystroke, and
  // re-running select() would make each character replace the previous value.
  React.useEffect(() => {
    if (paneHeaderEdit.kind === "none") return;
    const input = paneHeaderEditInputRef.current;
    if (input) {
      input.focus();
      input.select();
    }
  }, [paneHeaderEdit.kind, paneHeaderEdit.kind === "none" ? "" : paneHeaderEdit.pane_id]);

  function clearPaneHeaderClickTimer() {
    if (paneHeaderClickTimerRef.current !== null) {
      window.clearTimeout(paneHeaderClickTimerRef.current);
      paneHeaderClickTimerRef.current = null;
    }
  }

  function clearPaneHeaderEdit() {
    clearPaneHeaderClickTimer();
    paneHeaderEditRef.current = { kind: "none" };
    setPaneHeaderEdit({ kind: "none" });
  }

  function isPaneHeaderEditing(paneId: string) {
    const edit = paneHeaderEditRef.current;
    return edit.kind !== "none" && edit.pane_id === paneId;
  }

  function beginPaneAddressEdit(pane: WorkbenchPane, tab: WorkbenchTab | null) {
    if (!pane?.pane_id) return;
    const initial = tab?.url_last || "";
    const next: PaneHeaderEdit = {
      kind: "address",
      pane_id: pane.pane_id,
      value: initial,
    };
    paneHeaderEditRef.current = next;
    setPaneHeaderEdit(next);
    void focusPane(pane.pane_id);
  }

  function beginPaneNoteEdit(pane: WorkbenchPane) {
    if (!pane?.pane_id) return;
    const initial = typeof pane.note === "string" ? pane.note : "";
    const next: PaneHeaderEdit = {
      kind: "note",
      pane_id: pane.pane_id,
      value: initial,
    };
    paneHeaderEditRef.current = next;
    setPaneHeaderEdit(next);
    void focusPane(pane.pane_id);
  }

  function updatePaneHeaderEditValue(value: string) {
    setPaneHeaderEdit((prev) => {
      if (prev.kind === "none") return prev;
      const next = { ...prev, value };
      paneHeaderEditRef.current = next;
      return next;
    });
  }

  async function commitAddressForPane(paneId: string, rawValue: string) {
    if (!paneId) return;
    const normalized = normalizeUrlInput(rawValue);
    if (!normalized) return;
    const pane = panesRef.current.find((item) => item.pane_id === paneId);
    if (!pane?.tab_id) return;
    const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id);
    if (tab?.url_last === normalized) return;
    await updateTabUrl(pane.tab_id, normalized);
    const paneLive = liveStatesRef.current[paneId];
    if (paneLive?.attached && paneLive.tab_id === pane.tab_id) {
      await navigateLive(paneId, normalized);
    }
  }

  async function commitPaneAddressEdit() {
    const edit = paneHeaderEditRef.current;
    if (edit.kind !== "address") return;
    clearPaneHeaderEdit();
    await commitAddressForPane(edit.pane_id, edit.value);
  }

  async function updatePaneNote(paneId: string, note: string) {
    if (!paneId) return;
    setWorkbenchPanes((prev) =>
      prev.map((pane) => (pane.pane_id === paneId ? { ...pane, note } : pane))
    );
    try {
      await updateDesktopNode(paneId, { note });
    } catch (error) {
      setWorkspaceActionError((error as Error).message);
    }
  }

  async function commitPaneNoteEdit() {
    const edit = paneHeaderEditRef.current;
    if (edit.kind !== "note") return;
    const paneId = edit.pane_id;
    const currentNote = panesRef.current.find((pane) => pane.pane_id === paneId)?.note ?? "";
    clearPaneHeaderEdit();
    if (currentNote === edit.value) return;
    await updatePaneNote(paneId, edit.value);
  }

  function handlePaneTitleClick(
    event: React.MouseEvent,
    pane: WorkbenchPane,
    tab: WorkbenchTab | null
  ) {
    event.stopPropagation();
    if (paneHeaderEditRef.current.kind !== "none") return;
    clearPaneHeaderClickTimer();
    void focusPane(pane.pane_id);
    paneHeaderClickTimerRef.current = window.setTimeout(() => {
      paneHeaderClickTimerRef.current = null;
      if (paneHeaderEditRef.current.kind !== "none") return;
      beginPaneAddressEdit(pane, tab);
    }, 200);
  }

  function handlePaneTitleDoubleClick(event: React.MouseEvent, pane: WorkbenchPane) {
    event.stopPropagation();
    clearPaneHeaderClickTimer();
    beginPaneNoteEdit(pane);
  }

  return {
    paneHeaderEdit,
    paneHeaderEditInputRef,
    clearPaneHeaderEdit,
    isPaneHeaderEditing,
    updatePaneHeaderEditValue,
    commitAddressForPane,
    commitPaneAddressEdit,
    commitPaneNoteEdit,
    handlePaneTitleClick,
    handlePaneTitleDoubleClick,
  };
}
