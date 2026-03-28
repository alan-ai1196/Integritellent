import type { LinkOpenMode } from "../dock/commandDock";

export type UrlOpenSource = "popup" | "link-click" | "external";

export type UrlOpenAction = {
    source: UrlOpenSource;
    url: string;
    openerPaneId?: string;
    anchorText?: string;
};

export type UrlOpenPane = {
    pane_id: string;
};

export type UrlOpenCreatedResult<TPane extends UrlOpenPane, TTab = unknown> = {
    pane: TPane;
    tab: TTab;
};

export type UrlOpenActionDeps<TPane extends UrlOpenPane, TTab = unknown> = {
    linkOpenMode: LinkOpenMode;
    findPaneById: (paneId: string) => TPane | null;
    openInCurrentPane: (url: string, openerPaneId: string) => Promise<void>;
    createTab: (url: string, openerPaneId?: string) => Promise<UrlOpenCreatedResult<TPane, TTab> | null>;
    createReferenceEdge: (openerPane: TPane, childPane: TPane, url: string, anchorText: string) => Promise<void>;
    openExternalUrl: (url: string) => Promise<void>;
};

export function normalizeUrlOpenAction(action: Partial<UrlOpenAction> | null | undefined): UrlOpenAction | null {
    const url = typeof action?.url === "string" ? action.url.trim() : "";
    if (!url) {
        return null;
    }
    const source: UrlOpenSource =
        action?.source === "popup" || action?.source === "link-click" || action?.source === "external"
            ? action.source
            : "external";
    return {
        source,
        url,
        openerPaneId: typeof action?.openerPaneId === "string" ? action.openerPaneId : "",
        anchorText: typeof action?.anchorText === "string" ? action.anchorText.trim() : "",
    };
}

export async function runUrlOpenAction<TPane extends UrlOpenPane, TTab = unknown>(
    action: Partial<UrlOpenAction> | null | undefined,
    deps: UrlOpenActionDeps<TPane, TTab>
) {
    const normalized = normalizeUrlOpenAction(action);
    if (!normalized) {
        return;
    }
    if (normalized.source === "external") {
        await deps.openExternalUrl(normalized.url);
        return;
    }
    const openerPaneId = normalized.openerPaneId ?? "";
    if (deps.linkOpenMode === "here" && openerPaneId) {
        await deps.openInCurrentPane(normalized.url, openerPaneId);
        return;
    }
    const openerPane = openerPaneId ? deps.findPaneById(openerPaneId) : null;
    const created = await deps.createTab(normalized.url, openerPaneId || undefined);
    if (created && openerPane) {
        await deps.createReferenceEdge(
            openerPane,
            created.pane,
            normalized.url,
            normalized.anchorText ?? ""
        );
    }
}
