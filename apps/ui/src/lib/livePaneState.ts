import React from "react";

export type LivePaneStateLike = {
    attached?: boolean;
    pane_id?: string | null;
    tab_id?: string | null;
    url?: string | null;
    title?: string | null;
    can_back?: boolean;
    can_forward?: boolean;
    loading?: boolean;
    attached_count?: number;
    attach_generation?: number;
};

export type LiveStateChangedMessageLike = {
    payload?: {
        pane_id?: string;
        removed?: boolean;
        state?: LivePaneStateLike | null;
    };
};

export function normalizeLiveState<T extends LivePaneStateLike>(state?: T | null) {
    return {
        attached: Boolean(state?.attached),
        pane_id: state?.pane_id ?? null,
        tab_id: state?.tab_id ?? null,
        url: state?.url ?? "",
        title: state?.title ?? "",
        can_back: Boolean(state?.can_back),
        can_forward: Boolean(state?.can_forward),
        loading: Boolean(state?.loading),
        attached_count: state?.attached_count ?? 0,
        attach_generation: state?.attach_generation ?? 0,
    };
}

export function normalizeLiveStates<T extends LivePaneStateLike>(states?: T[] | null) {
    const next: Record<string, ReturnType<typeof normalizeLiveState<T>>> = {};
    if (!states) return next;
    for (const entry of states) {
        const normalized = normalizeLiveState(entry);
        if (!normalized.pane_id) continue;
        next[normalized.pane_id] = normalized;
    }
    return next;
}

export function useLivePaneState<T extends LivePaneStateLike>() {
    const [liveStates, setLiveStates] = React.useState<
        Record<string, ReturnType<typeof normalizeLiveState<T>>>
    >({});
    const liveStatesRef = React.useRef<Record<string, ReturnType<typeof normalizeLiveState<T>>>>({});
    const liveScrollRestoreRef = React.useRef<Record<string, number>>({});
    const liveAttachPendingRef = React.useRef<Set<string>>(new Set());
    const liveBoundsPendingRef = React.useRef<Set<string>>(new Set());
    const liveBoundsInFlightRef = React.useRef<Set<string>>(new Set());
    const liveBoundsLastSentKeyRef = React.useRef<Record<string, string>>({});
    const liveBoundsRafRef = React.useRef<number | null>(null);

    const upsertLiveStateLocal = React.useCallback((state?: T | null) => {
        const normalized = normalizeLiveState(state);
        if (!normalized.pane_id) {
            return;
        }
        setLiveStates((prev) => ({
            ...prev,
            [normalized.pane_id as string]: normalized,
        }));
    }, []);

    const clearLiveStateLocal = React.useCallback((paneId: string) => {
        if (!paneId) {
            return;
        }
        liveAttachPendingRef.current.delete(paneId);
        liveBoundsPendingRef.current.delete(paneId);
        liveBoundsInFlightRef.current.delete(paneId);
        delete liveBoundsLastSentKeyRef.current[paneId];
        delete liveScrollRestoreRef.current[paneId];
        setLiveStates((prev) => {
            if (!(paneId in prev)) {
                return prev;
            }
            const next = { ...prev };
            delete next[paneId];
            return next;
        });
    }, []);

    const applyLiveStateMessage = React.useCallback((message: LiveStateChangedMessageLike) => {
        const payload = message.payload;
        const paneId = typeof payload?.pane_id === "string" ? payload.pane_id : "";
        if (!paneId) {
            return;
        }
        if (payload?.removed) {
            clearLiveStateLocal(paneId);
            return;
        }
        if (payload?.state && typeof payload.state === "object") {
            upsertLiveStateLocal({
                ...payload.state,
                pane_id: payload.state.pane_id ?? paneId,
            } as T);
        }
    }, [clearLiveStateLocal, upsertLiveStateLocal]);

    return {
        liveStates,
        setLiveStates,
        liveStatesRef,
        liveScrollRestoreRef,
        liveAttachPendingRef,
        liveBoundsPendingRef,
        liveBoundsInFlightRef,
        liveBoundsLastSentKeyRef,
        liveBoundsRafRef,
        normalizeLiveStates,
        upsertLiveStateLocal,
        clearLiveStateLocal,
        applyLiveStateMessage,
    };
}
