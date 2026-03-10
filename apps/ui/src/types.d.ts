export {};

import type { NativeUiMessage } from "./lib/nativeBridge";

declare global {
  interface Window {
    nativeBridge?: {
      call: (method: string, params?: unknown) => Promise<any>;
      subscribe?: (listener: (message: NativeUiMessage) => void) => () => void;
    };
  }
}

