import type { OpStatusResponse } from "./workspaceData";

export function sleep(ms: number) {
  return new Promise<void>((resolve) => window.setTimeout(resolve, ms));
}

export class OpCancelledError extends Error {
  constructor() {
    super("Operation cancelled");
    this.name = "OpCancelledError";
  }
}

export class OpTimedOutError extends Error {
  opId: string;
  lastStatus: OpStatusResponse | null;

  constructor(opId: string, lastStatus: OpStatusResponse | null, msg?: string) {
    super(msg || `Operation timed out (op_id=${opId})`);
    this.name = "OpTimedOutError";
    this.opId = opId;
    this.lastStatus = lastStatus;
  }
}

export async function waitForOp(
  opId: string,
  onUpdate: (status: OpStatusResponse) => void,
  fetchStatus: (opId: string) => Promise<OpStatusResponse>,
  opts?: {
    timeoutMs?: number;
    pollMs?: number;
    shouldAbort?: () => boolean;
  }
): Promise<OpStatusResponse> {
  const timeoutMs = opts?.timeoutMs ?? 30_000;
  const pollMs = opts?.pollMs ?? 250;
  const shouldAbort = opts?.shouldAbort;
  const deadline = Date.now() + timeoutMs;
  let last: OpStatusResponse | null = null;
  while (Date.now() < deadline) {
    if (shouldAbort?.()) {
      throw new OpCancelledError();
    }
    const status = await fetchStatus(opId);
    last = status;
    onUpdate(status);
    if (status.state === "success" || status.state === "failed") {
      return status;
    }
    await sleep(pollMs);
  }
  throw new OpTimedOutError(opId, last);
}
