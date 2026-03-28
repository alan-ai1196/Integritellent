import { renderInternalPane, type InternalPaneContext } from "../routing/internalPages";
import {
  renderPluginPane,
  type PluginPaneContext,
  type PluginRenderCatalog,
  type PluginTranslate,
} from "../routing/pluginRegistry";

type WorkbenchPaneBodyProps = {
  className: string;
  isLivePane: boolean;
  showOfflinePreview: boolean;
  screenshotUrl: string;
  offlinePreviewSrc: string;
  offlinePreviewTitle: string;
  internalContext?: InternalPaneContext | null;
  pluginContext?: PluginPaneContext | null;
  pluginCatalog?: PluginRenderCatalog;
  translate?: PluginTranslate;
  onActivateOfflinePreview: () => void;
};

export function WorkbenchPaneBody({
  className,
  isLivePane,
  showOfflinePreview,
  screenshotUrl,
  offlinePreviewSrc,
  offlinePreviewTitle,
  internalContext,
  pluginContext,
  pluginCatalog,
  translate,
  onActivateOfflinePreview,
}: WorkbenchPaneBodyProps) {
  return (
    <div className={className} onClick={onActivateOfflinePreview}>
      {isLivePane ? null : internalContext ? (
        renderInternalPane(internalContext)
      ) : pluginContext ? (
        renderPluginPane(pluginContext, pluginCatalog, translate)
      ) : showOfflinePreview ? (
        <>
          <iframe
            className="pane-offline-frame"
            title={offlinePreviewTitle}
            src={offlinePreviewSrc}
          />
          <div className="pane-offline-banner">
            <span>Offline preview</span>
          </div>
        </>
      ) : (
        <>
          {screenshotUrl ? (
            <img className="pane-screenshot" src={screenshotUrl} alt="Offline screenshot" />
          ) : (
            <div className="pane-empty muted">No preview yet</div>
          )}
        </>
      )}
    </div>
  );
}
