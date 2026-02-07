export type DesktopPoint = {
  x: number;
  y: number;
};

export type DesktopCameraState = {
  x: number;
  y: number;
  zoom: number;
  minZoom: number;
  maxZoom: number;
};

const DEFAULT_MIN_ZOOM = 0.25;
const DEFAULT_MAX_ZOOM = 2.5;
const DEFAULT_ZOOM = 1;

export function createDesktopCamera(initial?: Partial<DesktopCameraState>): DesktopCameraState {
  const minZoom =
    typeof initial?.minZoom === "number" && Number.isFinite(initial.minZoom)
      ? initial.minZoom
      : DEFAULT_MIN_ZOOM;
  const maxZoom =
    typeof initial?.maxZoom === "number" && Number.isFinite(initial.maxZoom)
      ? initial.maxZoom
      : DEFAULT_MAX_ZOOM;
  const zoomInput =
    typeof initial?.zoom === "number" && Number.isFinite(initial.zoom)
      ? initial.zoom
      : DEFAULT_ZOOM;
  const zoom = Math.max(minZoom, Math.min(maxZoom, zoomInput));
  return {
    x: typeof initial?.x === "number" && Number.isFinite(initial.x) ? initial.x : 0,
    y: typeof initial?.y === "number" && Number.isFinite(initial.y) ? initial.y : 0,
    zoom,
    minZoom,
    maxZoom,
  };
}

export function clampDesktopZoom(camera: DesktopCameraState, zoom: number): number {
  if (!Number.isFinite(zoom)) {
    return camera.zoom;
  }
  return Math.max(camera.minZoom, Math.min(camera.maxZoom, zoom));
}

export function worldToScreen(point: DesktopPoint, camera: DesktopCameraState): DesktopPoint {
  return {
    x: (point.x - camera.x) * camera.zoom,
    y: (point.y - camera.y) * camera.zoom,
  };
}

export function screenToWorld(point: DesktopPoint, camera: DesktopCameraState): DesktopPoint {
  const zoom = camera.zoom || 1;
  return {
    x: point.x / zoom + camera.x,
    y: point.y / zoom + camera.y,
  };
}

export function panDesktopCamera(
  camera: DesktopCameraState,
  deltaWorldX: number,
  deltaWorldY: number
): DesktopCameraState {
  if (!Number.isFinite(deltaWorldX) || !Number.isFinite(deltaWorldY)) {
    return camera;
  }
  return {
    ...camera,
    x: camera.x + deltaWorldX,
    y: camera.y + deltaWorldY,
  };
}

export function zoomDesktopCameraAt(
  camera: DesktopCameraState,
  zoomDelta: number,
  anchorScreen: DesktopPoint
): DesktopCameraState {
  if (!Number.isFinite(zoomDelta) || zoomDelta === 0) {
    return camera;
  }
  const nextZoom = clampDesktopZoom(camera, camera.zoom * zoomDelta);
  if (nextZoom === camera.zoom) {
    return camera;
  }

  const anchorWorldBefore = screenToWorld(anchorScreen, camera);
  const nextCamera = { ...camera, zoom: nextZoom };
  const anchorWorldAfter = screenToWorld(anchorScreen, nextCamera);

  return {
    ...nextCamera,
    x: nextCamera.x + (anchorWorldBefore.x - anchorWorldAfter.x),
    y: nextCamera.y + (anchorWorldBefore.y - anchorWorldAfter.y),
  };
}
