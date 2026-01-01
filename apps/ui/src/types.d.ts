export {};

declare global {
  interface Window {
    nativeBridge?: {
      call: (method: string, params?: unknown) => Promise<any>;
    };
  }
}

