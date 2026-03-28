import type {
  NativeAppExitCacheMessage,
  NativeExternalOpenUrlMessage,
  NativeLinkClickOpenUrlMessage,
  NativeLiveStateChangedMessage,
  NativePopupOpenUrlMessage,
  NativeUiMessage,
} from "./nativeBridge";

export type NativeUiMessageHandlers = {
  onAppExitCache?: (message: NativeAppExitCacheMessage) => void;
  onPopupOpenUrl?: (message: NativePopupOpenUrlMessage) => void;
  onLinkClickOpenUrl?: (message: NativeLinkClickOpenUrlMessage) => void;
  onExternalOpenUrl?: (message: NativeExternalOpenUrlMessage) => void;
  onLiveStateChanged?: (message: NativeLiveStateChangedMessage) => void;
  onUnknownMessage?: (message: NativeUiMessage) => void;
};

export function dispatchNativeUiMessage(
  message: NativeUiMessage,
  handlers: NativeUiMessageHandlers
) {
  switch (message.type) {
    case "app-exit-cache":
      handlers.onAppExitCache?.(message as NativeAppExitCacheMessage);
      return;
    case "popup-open-url":
      handlers.onPopupOpenUrl?.(message as NativePopupOpenUrlMessage);
      return;
    case "link-click-open-url":
      handlers.onLinkClickOpenUrl?.(message as NativeLinkClickOpenUrlMessage);
      return;
    case "external-open-url":
      handlers.onExternalOpenUrl?.(message as NativeExternalOpenUrlMessage);
      return;
    case "live-state-changed":
      handlers.onLiveStateChanged?.(message as NativeLiveStateChangedMessage);
      return;
    default:
      handlers.onUnknownMessage?.(message);
  }
}
