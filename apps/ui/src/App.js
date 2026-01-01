import { jsx as _jsx, jsxs as _jsxs } from "react/jsx-runtime";
import { useEffect, useMemo, useState } from "react";
import { nativeCall } from "./lib/nativeBridge";
import "./styles/app.css";
const tabs = ["Video", "Doc", "Web", "Notes", "Adapters", "Logs"];
export function App() {
    const [activeTab, setActiveTab] = useState("Web");
    const [url, setUrl] = useState("http://localhost:5174/?v=v1");
    const [nativeStatus, setNativeStatus] = useState("connecting…");
    const [snapshotJson, setSnapshotJson] = useState("");
    const [interactablesJson, setInteractablesJson] = useState("");
    const [adapterRunJson, setAdapterRunJson] = useState("");
    const [adapterRunObj, setAdapterRunObj] = useState(null);
    const [lastAdapterStartUrl, setLastAdapterStartUrl] = useState("");
    const [logsJson, setLogsJson] = useState("");
    const [logFilter, setLogFilter] = useState("");
    const [rebuildFilter, setRebuildFilter] = useState("");
    const [safeOverride, setSafeOverride] = useState(false);
    useEffect(() => {
        (async () => {
            try {
                const resp = await nativeCall("ping");
                setNativeStatus(resp.ok ? `connected (native ${resp.version ?? "?"})` : "not ok");
            }
            catch (e) {
                setNativeStatus(`native unavailable: ${e.message}`);
            }
        })();
    }, []);
    useEffect(() => {
        if (activeTab !== "Logs")
            return;
        let alive = true;
        const tick = async () => {
            try {
                const r = await nativeCall("tailLogs", { max_lines: 200, filter: logFilter });
                if (alive)
                    setLogsJson(JSON.stringify(r, null, 2));
            }
            catch (e) {
                if (alive)
                    setLogsJson(`tailLogs failed: ${e.message}`);
            }
        };
        const id = window.setInterval(tick, 800);
        void tick();
        return () => {
            alive = false;
            window.clearInterval(id);
        };
    }, [activeTab, logFilter]);
    const tabContent = useMemo(() => {
        switch (activeTab) {
            case "Web":
                return (_jsxs("div", { className: "card", children: [_jsx("div", { children: "WebPanel \u63A7\u5236\uFF08MVP\uFF09" }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "\u4F7F\u7528\u4E0A\u65B9\u8F93\u5165\u6846\u4E0E\u6309\u94AE\u628A URL \u6253\u5F00\u5230\u53F3\u4FA7 WebPanel\u3002" }), _jsxs("div", { style: { display: "flex", gap: 8, marginTop: 10, flexWrap: "wrap" }, children: [_jsx("button", { onClick: async () => {
                                        const r = await nativeCall("getSnapshot");
                                        setSnapshotJson(JSON.stringify(r, null, 2));
                                    }, children: "getSnapshot" }), _jsx("button", { onClick: async () => {
                                        const r = await nativeCall("listInteractables");
                                        setInteractablesJson(JSON.stringify(r, null, 2));
                                    }, children: "listInteractables" })] }), snapshotJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: snapshotJson })) : null, interactablesJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: interactablesJson })) : null] }));
            case "Logs":
                return (_jsxs("div", { className: "card", children: [_jsxs("div", { style: { display: "flex", gap: 8, alignItems: "center" }, children: [_jsx("div", { children: "ActionLog tail" }), _jsx("input", { style: { flex: 1 }, value: logFilter, onChange: (e) => setLogFilter(e.target.value), placeholder: "filter substring (optional)" })] }), logsJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: logsJson })) : (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "waiting\u2026" }))] }));
            default:
                return (_jsxs("div", { className: "card", children: [_jsxs("div", { children: [activeTab, "\uFF08\u5360\u4F4D\uFF09"] }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "MVP \u5C06\u9010\u6B65\u63A5\u5165 Adapter / REBUILD / Snapshot \u7B49\u80FD\u529B\u3002" })] }));
        }
    }, [activeTab]);
    async function openUrl(nextUrl) {
        await nativeCall("openUrl", { url: nextUrl });
    }
    async function runAdapter(startUrl) {
        const r = await nativeCall("runAdapter", { adapter_id: "demo-site", start_url: startUrl });
        setLastAdapterStartUrl(startUrl);
        setAdapterRunObj(r);
        setAdapterRunJson(JSON.stringify(r, null, 2));
    }
    const rebuild = adapterRunObj?.payload?.status === "REBUILD" ? adapterRunObj.payload.rebuild : null;
    const rebuildCandidates = rebuild?.candidates ?? [];
    return (_jsxs("div", { className: "app", children: [_jsxs("div", { className: "topbar", children: [_jsx("input", { value: url, onChange: (e) => setUrl(e.target.value), placeholder: "https://example.com" }), _jsx("button", { onClick: () => openUrl(url), children: "\u6253\u5F00 URL" }), _jsx("button", { onClick: () => openUrl("http://localhost:5174/?v=v1"), children: "Demo v1" }), _jsx("button", { onClick: () => openUrl("http://localhost:5174/?v=v2"), children: "Demo v2" }), _jsx("button", { onClick: () => runAdapter("http://localhost:5174/?v=v1"), children: "Run Adapter v1" }), _jsx("button", { onClick: () => runAdapter("http://localhost:5174/?v=v2"), children: "Run Adapter v2" }), _jsxs("button", { onClick: async () => {
                            const next = !safeOverride;
                            await nativeCall("setSafeModeOverride", { enabled: next });
                            setSafeOverride(next);
                        }, children: ["SAFE override: ", safeOverride ? "ON" : "OFF"] })] }), _jsx("div", { className: "tabs", children: tabs.map((t) => (_jsx("div", { className: `tab ${t === activeTab ? "active" : ""}`, onClick: () => setActiveTab(t), children: t }, t))) }), _jsxs("div", { className: "content", children: [_jsx("div", { className: "card", style: { marginBottom: 10 }, children: _jsxs("div", { children: ["Native: ", _jsx("span", { className: "mono", children: nativeStatus })] }) }), adapterRunJson ? (_jsxs("div", { className: "card", style: { marginBottom: 10 }, children: [_jsx("div", { children: "runAdapter result" }), _jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: adapterRunJson })] })) : null, rebuild ? (_jsxs("div", { className: "card", style: { marginBottom: 10 }, children: [_jsxs("div", { style: { display: "flex", gap: 8, alignItems: "center" }, children: [_jsx("div", { children: "REBUILD wizard" }), _jsx("input", { style: { flex: 1 }, value: rebuildFilter, onChange: (e) => setRebuildFilter(e.target.value), placeholder: "filter candidates" })] }), _jsxs("div", { className: "muted", style: { marginTop: 6 }, children: ["element: ", _jsx("span", { className: "mono", children: rebuild.element_name }), " \u00B7 reason:", " ", _jsx("span", { className: "mono", children: rebuild.reason })] }), _jsx("div", { style: { display: "flex", flexDirection: "column", gap: 6, marginTop: 10 }, children: rebuildCandidates
                                    .filter((c) => {
                                    const text = `${c.role ?? ""} ${c.name ?? ""}`.toLowerCase();
                                    return rebuildFilter ? text.includes(rebuildFilter.toLowerCase()) : true;
                                })
                                    .slice(0, 50)
                                    .map((c, idx) => (_jsxs("button", { onClick: async () => {
                                        const rr = await nativeCall("rebuildAdapter", {
                                            adapter_id: rebuild.adapter_id,
                                            element_name: rebuild.element_name,
                                            role: c.role,
                                            name: c.name,
                                            start_url: lastAdapterStartUrl || url
                                        });
                                        setAdapterRunObj(rr);
                                        setAdapterRunJson(JSON.stringify(rr, null, 2));
                                    }, children: [c.role, " \u2014 ", c.name] }, `${c.element_id ?? idx}`))) }), rebuildCandidates.length > 50 ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "showing first 50 candidates" })) : null] })) : null, tabContent] })] }));
}
