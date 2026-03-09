export {};

declare global {
  interface Window {
    nativeBridge?: {
      call: (method: string, params?: unknown) => Promise<any>;
      subscribe?: (listener: (message: { type: string; payload?: any }) => void) => () => void;
    };
  }
}

