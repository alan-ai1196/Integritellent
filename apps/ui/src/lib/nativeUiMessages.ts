import React from "react";
import { subscribeNativeMessages } from "./nativeBridge";
import {
  dispatchNativeUiMessage,
  type NativeUiMessageHandlers,
} from "./nativeUiMessageDispatch";

export function useNativeUiMessages(handlers: NativeUiMessageHandlers) {
  const handlersRef = React.useRef<NativeUiMessageHandlers>(handlers);

  React.useEffect(() => {
    handlersRef.current = handlers;
  }, [handlers]);

  React.useEffect(() => {
    return subscribeNativeMessages((message) => {
      dispatchNativeUiMessage(message, handlersRef.current);
    });
  }, []);
}
