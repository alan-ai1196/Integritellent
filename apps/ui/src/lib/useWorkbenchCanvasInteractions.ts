import React from "react";

import { isBlankDesktopPress, type HitEdge, type HitIcon, type HitPane } from "../desktop/hitTest";
import { zoomDesktopCameraAt, type DesktopCameraState } from "../desktop/camera";

type UseWorkbenchCanvasInteractionsOptions = {
  canvasRef: React.RefObject<HTMLDivElement | null>;
  desktopCameraRef: React.MutableRefObject<DesktopCameraState>;
  hitTestPanes: HitPane[];
  hitTestIcons: HitIcon[];
  hitTestEdges: HitEdge[];
  setPaneIconMenu: (value: { paneId: string; state: "minimized" | "closed"; x: number; y: number } | null) => void;
  setDesktopPanActive: (value: boolean) => void;
  desktopPanRef: React.MutableRefObject<{
    startMouseX: number;
    startMouseY: number;
    startCameraX: number;
    startCameraY: number;
  } | null>;
  queueDesktopCameraUpdate: (updater: (prev: DesktopCameraState) => DesktopCameraState) => void;
  getDraggedTabId: (event: React.DragEvent) => string;
  clearTabDragState: () => void;
  createPaneForTab: (tabId: string, x: number, y: number) => Promise<unknown>;
  defaultPaneWidth: number;
  defaultPaneHeight: number;
};

export function useWorkbenchCanvasInteractions({
  canvasRef,
  desktopCameraRef,
  hitTestPanes,
  hitTestIcons,
  hitTestEdges,
  setPaneIconMenu,
  setDesktopPanActive,
  desktopPanRef,
  queueDesktopCameraUpdate,
  getDraggedTabId,
  clearTabDragState,
  createPaneForTab,
  defaultPaneWidth,
  defaultPaneHeight,
}: UseWorkbenchCanvasInteractionsOptions) {
  const toCanvasLocalPoint = React.useCallback(
    (clientX: number, clientY: number) => {
      if (!canvasRef.current) return null;
      const bounds = canvasRef.current.getBoundingClientRect();
      return {
        x: clientX - bounds.left,
        y: clientY - bounds.top,
      };
    },
    [canvasRef]
  );

  const handleCanvasDragOver = React.useCallback(
    (event: React.DragEvent) => {
      const tabId = getDraggedTabId(event);
      if (!tabId) return;
      event.preventDefault();
      event.dataTransfer.dropEffect = "copy";
    },
    [getDraggedTabId]
  );

  const handleCanvasDrop = React.useCallback(
    async (event: React.DragEvent) => {
      event.preventDefault();
      const tabId = getDraggedTabId(event);
      clearTabDragState();
      if (!tabId || !canvasRef.current) return;
      const bounds = canvasRef.current.getBoundingClientRect();
      let x = event.clientX - bounds.left - defaultPaneWidth / 2;
      let y = event.clientY - bounds.top - defaultPaneHeight / 2;
      x = Math.max(0, Math.min(x, bounds.width - defaultPaneWidth));
      y = Math.max(0, Math.min(y, bounds.height - defaultPaneHeight));
      const zoom = Math.max(0.0001, desktopCameraRef.current.zoom || 1);
      const worldX = x / zoom + desktopCameraRef.current.x;
      const worldY = y / zoom + desktopCameraRef.current.y;
      await createPaneForTab(tabId, worldX, worldY);
    },
    [
      canvasRef,
      clearTabDragState,
      createPaneForTab,
      defaultPaneHeight,
      defaultPaneWidth,
      desktopCameraRef,
      getDraggedTabId,
    ]
  );

  const handleCanvasMouseDown = React.useCallback(
    (event: React.MouseEvent<HTMLDivElement>) => {
      if (event.button !== 0) return;
      setPaneIconMenu(null);
      const point = toCanvasLocalPoint(event.clientX, event.clientY);
      if (!point) return;

      const shouldPan = isBlankDesktopPress({
        point,
        panes: hitTestPanes,
        icons: hitTestIcons,
        edges: hitTestEdges,
        edgeThresholdPx: 10,
      });
      if (!shouldPan) {
        return;
      }

      desktopPanRef.current = {
        startMouseX: event.clientX,
        startMouseY: event.clientY,
        startCameraX: desktopCameraRef.current.x,
        startCameraY: desktopCameraRef.current.y,
      };
      setDesktopPanActive(true);
      document.body.style.cursor = "grabbing";
      event.preventDefault();
    },
    [
      desktopCameraRef,
      desktopPanRef,
      hitTestEdges,
      hitTestIcons,
      hitTestPanes,
      setDesktopPanActive,
      setPaneIconMenu,
      toCanvasLocalPoint,
    ]
  );

  const handleCanvasWheel = React.useCallback(
    (event: React.WheelEvent<HTMLDivElement>) => {
      const point = toCanvasLocalPoint(event.clientX, event.clientY);
      if (!point) return;
      const zoomDelta = event.deltaY < 0 ? 1.08 : 0.92;
      queueDesktopCameraUpdate((prev) => zoomDesktopCameraAt(prev, zoomDelta, point));
      event.preventDefault();
    },
    [queueDesktopCameraUpdate, toCanvasLocalPoint]
  );

  return {
    handleCanvasDragOver,
    handleCanvasDrop,
    handleCanvasMouseDown,
    handleCanvasWheel,
  };
}
