export type HitPoint = {
  x: number;
  y: number;
};

export type HitRect = {
  x: number;
  y: number;
  w: number;
  h: number;
};

export type HitPane = HitRect & {
  id: string;
  zIndex: number;
};

export type HitIcon = HitRect & {
  id: string;
};

export type HitEdge = {
  id: string;
  from: HitPoint;
  to: HitPoint;
};

function distancePointToSegment(point: HitPoint, from: HitPoint, to: HitPoint): number {
  const dx = to.x - from.x;
  const dy = to.y - from.y;
  if (dx === 0 && dy === 0) {
    const ux = point.x - from.x;
    const uy = point.y - from.y;
    return Math.hypot(ux, uy);
  }

  const t = ((point.x - from.x) * dx + (point.y - from.y) * dy) / (dx * dx + dy * dy);
  const clamped = Math.max(0, Math.min(1, t));
  const projX = from.x + dx * clamped;
  const projY = from.y + dy * clamped;
  return Math.hypot(point.x - projX, point.y - projY);
}

function containsPoint(point: HitPoint, rect: HitRect): boolean {
  return (
    point.x >= rect.x &&
    point.y >= rect.y &&
    point.x <= rect.x + rect.w &&
    point.y <= rect.y + rect.h
  );
}

export function hitTestPane(point: HitPoint, panes: HitPane[]): HitPane | null {
  let topMost: HitPane | null = null;
  for (const pane of panes) {
    if (containsPoint(point, pane)) {
      if (!topMost || pane.zIndex > topMost.zIndex) {
        topMost = pane;
      }
    }
  }
  return topMost;
}

export function hitTestIcon(point: HitPoint, icons: HitIcon[]): HitIcon | null {
  for (const icon of icons) {
    if (containsPoint(point, icon)) {
      return icon;
    }
  }
  return null;
}

export function hitTestEdge(point: HitPoint, edges: HitEdge[], thresholdPx = 8): HitEdge | null {
  for (const edge of edges) {
    const distance = distancePointToSegment(point, edge.from, edge.to);
    if (distance <= thresholdPx) {
      return edge;
    }
  }
  return null;
}

export function isBlankDesktopPress(args: {
  point: HitPoint;
  panes: HitPane[];
  icons: HitIcon[];
  edges: HitEdge[];
  edgeThresholdPx?: number;
}): boolean {
  if (hitTestPane(args.point, args.panes)) {
    return false;
  }
  if (hitTestIcon(args.point, args.icons)) {
    return false;
  }
  if (hitTestEdge(args.point, args.edges, args.edgeThresholdPx ?? 8)) {
    return false;
  }
  return true;
}
