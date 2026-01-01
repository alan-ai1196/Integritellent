import React, { useEffect, useMemo, useState } from "react";
import { nativeCall } from "./lib/nativeBridge";
import "./styles/app.css";

type TabKey = "Video" | "Doc" | "Web" | "Notes" | "Adapters" | "Logs";

const tabs: TabKey[] = ["Video", "Doc", "Web", "Notes", "Adapters", "Logs"];

export function App() {
  const [activeTab, setActiveTab] = useState<TabKey>("Web");
  const [url, setUrl] = useState("http://localhost:5174/?v=v1");
  const [nativeStatus, setNativeStatus] = useState<string>("connecting…");
  const [snapshotJson, setSnapshotJson] = useState<string>("");
  const [interactablesJson, setInteractablesJson] = useState<string>("");
  const [adapterRunJson, setAdapterRunJson] = useState<string>("");
  const [adapterRunObj, setAdapterRunObj] = useState<any>(null);
  const [lastAdapterStartUrl, setLastAdapterStartUrl] = useState<string>("");
  const [logsJson, setLogsJson] = useState<string>("");
  const [logFilter, setLogFilter] = useState<string>("");
  const [rebuildFilter, setRebuildFilter] = useState<string>("");
  const [safeOverride, setSafeOverride] = useState<boolean>(false);

  useEffect(() => {
    (async () => {
      try {
        const resp = await nativeCall<{ ok: boolean; version?: string }>("ping");
        setNativeStatus(resp.ok ? `connected (native ${resp.version ?? "?"})` : "not ok");
      } catch (e) {
        setNativeStatus(`native unavailable: ${(e as Error).message}`);
      }
    })();
  }, []);

  useEffect(() => {
    if (activeTab !== "Logs") return;
    let alive = true;
    const tick = async () => {
      try {
        const r = await nativeCall("tailLogs", { max_lines: 200, filter: logFilter });
        if (alive) setLogsJson(JSON.stringify(r, null, 2));
      } catch (e) {
        if (alive) setLogsJson(`tailLogs failed: ${(e as Error).message}`);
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
        return (
          <div className="card">
            <div>WebPanel 控制（MVP）</div>
            <div className="muted" style={{ marginTop: 6 }}>
              使用上方输入框与按钮把 URL 打开到右侧 WebPanel。
            </div>
            <div style={{ display: "flex", gap: 8, marginTop: 10, flexWrap: "wrap" }}>
              <button
                onClick={async () => {
                  const r = await nativeCall("getSnapshot");
                  setSnapshotJson(JSON.stringify(r, null, 2));
                }}
              >
                getSnapshot
              </button>
              <button
                onClick={async () => {
                  const r = await nativeCall("listInteractables");
                  setInteractablesJson(JSON.stringify(r, null, 2));
                }}
              >
                listInteractables
              </button>
            </div>
            {snapshotJson ? (
              <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                {snapshotJson}
              </pre>
            ) : null}
            {interactablesJson ? (
              <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                {interactablesJson}
              </pre>
            ) : null}
          </div>
        );
      case "Logs":
        return (
          <div className="card">
            <div style={{ display: "flex", gap: 8, alignItems: "center" }}>
              <div>ActionLog tail</div>
              <input
                style={{ flex: 1 }}
                value={logFilter}
                onChange={(e) => setLogFilter(e.target.value)}
                placeholder="filter substring (optional)"
              />
            </div>
            {logsJson ? (
              <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                {logsJson}
              </pre>
            ) : (
              <div className="muted" style={{ marginTop: 6 }}>
                waiting…
              </div>
            )}
          </div>
        );
      default:
        return (
          <div className="card">
            <div>{activeTab}（占位）</div>
            <div className="muted" style={{ marginTop: 6 }}>
              MVP 将逐步接入 Adapter / REBUILD / Snapshot 等能力。
            </div>
          </div>
        );
    }
  }, [activeTab]);

  async function openUrl(nextUrl: string) {
    await nativeCall("openUrl", { url: nextUrl });
  }

  async function runAdapter(startUrl: string) {
    const r = await nativeCall("runAdapter", { adapter_id: "demo-site", start_url: startUrl });
    setLastAdapterStartUrl(startUrl);
    setAdapterRunObj(r);
    setAdapterRunJson(JSON.stringify(r, null, 2));
  }

  const rebuild = adapterRunObj?.payload?.status === "REBUILD" ? adapterRunObj.payload.rebuild : null;
  const rebuildCandidates: any[] = rebuild?.candidates ?? [];
  const rebuildRecommendations: any[] = rebuild?.recommendations ?? [];
  const reasonDetail = rebuild?.reason_detail ?? null;
  const partsMismatched: string[] = reasonDetail?.parts_mismatched ?? [];
  const partsMissing: string[] = reasonDetail?.parts_missing ?? [];
  const missingElements: string[] = reasonDetail?.missing_elements ?? [];
  const assertionsFailed: string[] = reasonDetail?.assertions_failed ?? [];

  async function applyRebuildChoice(c: any) {
    const rr = await nativeCall("rebuildAdapter", {
      adapter_id: rebuild.adapter_id,
      element_name: rebuild.element_name,
      role: c.role,
      name: c.name,
      start_url: lastAdapterStartUrl || url
    });
    setAdapterRunObj(rr);
    setAdapterRunJson(JSON.stringify(rr, null, 2));
  }

  return (
    <div className="app">
      <div className="topbar">
        <input
          value={url}
          onChange={(e) => setUrl(e.target.value)}
          placeholder="https://example.com"
        />
        <button onClick={() => openUrl(url)}>打开 URL</button>
        <button onClick={() => openUrl("http://localhost:5174/?v=v1")}>Demo v1</button>
        <button onClick={() => openUrl("http://localhost:5174/?v=v2")}>Demo v2</button>
        <button onClick={() => runAdapter("http://localhost:5174/?v=v1")}>Run Adapter v1</button>
        <button onClick={() => runAdapter("http://localhost:5174/?v=v2")}>Run Adapter v2</button>
        <button
          onClick={async () => {
            const next = !safeOverride;
            await nativeCall("setSafeModeOverride", { enabled: next });
            setSafeOverride(next);
          }}
        >
          SAFE override: {safeOverride ? "ON" : "OFF"}
        </button>
      </div>
      <div className="tabs">
        {tabs.map((t) => (
          <div
            key={t}
            className={`tab ${t === activeTab ? "active" : ""}`}
            onClick={() => setActiveTab(t)}
          >
            {t}
          </div>
        ))}
      </div>
      <div className="content">
        <div className="card" style={{ marginBottom: 10 }}>
          <div>
            Native: <span className="mono">{nativeStatus}</span>
          </div>
        </div>
        {adapterRunJson ? (
          <div className="card" style={{ marginBottom: 10 }}>
            <div>runAdapter result</div>
            <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
              {adapterRunJson}
            </pre>
          </div>
        ) : null}
        {rebuild ? (
          <div className="card" style={{ marginBottom: 10 }}>
            <div style={{ display: "flex", gap: 8, alignItems: "center" }}>
              <div>REBUILD wizard</div>
              <input
                style={{ flex: 1 }}
                value={rebuildFilter}
                onChange={(e) => setRebuildFilter(e.target.value)}
                placeholder="filter candidates"
              />
            </div>
            <div className="muted" style={{ marginTop: 6 }}>
              element: <span className="mono">{rebuild.element_name}</span> · reason:{" "}
              <span className="mono">{rebuild.reason}</span>
            </div>
            {reasonDetail ? (
              <div className="muted" style={{ marginTop: 6, display: "flex", flexDirection: "column", gap: 4 }}>
                {partsMismatched.length ? (
                  <div>
                    fingerprint mismatch:{" "}
                    <span className="mono">{partsMismatched.join(", ")}</span>
                  </div>
                ) : null}
                {partsMissing.length ? (
                  <div>
                    fingerprint parts missing:{" "}
                    <span className="mono">{partsMissing.join(", ")}</span>
                  </div>
                ) : null}
                {missingElements.length ? (
                  <div>
                    missing elements:{" "}
                    <span className="mono">{missingElements.join(", ")}</span>
                  </div>
                ) : null}
                {assertionsFailed.length ? (
                  <div>
                    assertions failed:{" "}
                    <span className="mono">{assertionsFailed.join(", ")}</span>
                  </div>
                ) : null}
              </div>
            ) : null}
            {rebuildRecommendations.length ? (
              <div style={{ display: "flex", flexDirection: "column", gap: 6, marginTop: 10 }}>
                <div className="muted">top recommendations</div>
                {rebuildRecommendations.slice(0, 10).map((c, idx) => (
                  <button key={`rec-${c.element_id ?? idx}`} onClick={() => applyRebuildChoice(c)}>
                    {c.role} — {c.name} (score {c.score_total?.toFixed?.(2) ?? c.score_total})
                  </button>
                ))}
              </div>
            ) : null}
            <div style={{ display: "flex", flexDirection: "column", gap: 6, marginTop: 10 }}>
              {rebuildCandidates
                .filter((c) => {
                  const text = `${c.role ?? ""} ${c.name ?? ""}`.toLowerCase();
                  return rebuildFilter ? text.includes(rebuildFilter.toLowerCase()) : true;
                })
                .slice(0, 50)
                .map((c, idx) => (
                  <button
                    key={`${c.element_id ?? idx}`}
                    onClick={() => applyRebuildChoice(c)}
                  >
                    {c.role} — {c.name}
                  </button>
                ))}
            </div>
            {rebuildCandidates.length > 50 ? (
              <div className="muted" style={{ marginTop: 8 }}>
                showing first 50 candidates
              </div>
            ) : null}
          </div>
        ) : null}
        {tabContent}
      </div>
    </div>
  );
}
