import express from "express";

function getArg(name, fallback) {
  const idx = process.argv.indexOf(name);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  return fallback;
}

const defaultVersion = getArg("--default", "v1");
const port = Number(getArg("--port", "5174"));

const app = express();

function html(strings, ...values) {
  let out = "";
  for (let i = 0; i < strings.length; i++) out += strings[i] + (values[i] ?? "");
  return out;
}

function renderIndex(version) {
  const isV2 = version === "v2";
  const label = isV2 ? "Proceed" : "Continue";
  const buttonId = isV2 ? "primary-action-v2" : "primary-action";

  // v2 intentionally changes button text + DOM nesting + id to break v1 locators.
  return html`<!doctype html>
<html>
  <head>
    <meta charset="utf-8" />
    <meta name="viewport" content="width=device-width, initial-scale=1" />
    <title>demo-site ${version}</title>
    <style>
      body { font-family: Segoe UI, system-ui, sans-serif; padding: 24px; }
      .card { border: 1px solid #ddd; border-radius: 12px; padding: 16px; max-width: 720px; }
      button { padding: 10px 14px; border-radius: 10px; border: 1px solid #999; cursor: pointer; }
      .hint { color: #555; margin-top: 8px; }
      code { background: #f2f2f2; padding: 2px 6px; border-radius: 6px; }
    </style>
  </head>
  <body>
    <div class="card">
    <h2>demo-site ${version}</h2>
      <div class="hint">Step 1. Primary action button text is <code>${label}</code>.</div>
      ${
        isV2
          ? html`<div class="layerA"><div class="layerB">
              <button id="${buttonId}" aria-label="${label}">${label}</button>
            </div></div>`
          : html`<button id="${buttonId}" aria-label="${label}">${label}</button>`
      }
      <div class="hint">Click navigates to <code>/step2</code>.</div>
    </div>
    <script>
      document.getElementById(${JSON.stringify(buttonId)}).addEventListener("click", () => {
        window.location.href = "/step2?v=" + encodeURIComponent(${JSON.stringify(version)});
      });
    </script>
  </body>
</html>`;
}

function renderStep2(version) {
  return html`<!doctype html>
<html>
  <head>
    <meta charset="utf-8" />
    <meta name="viewport" content="width=device-width, initial-scale=1" />
    <title>demo-site ${version} — step2</title>
    <style>
      body { font-family: Segoe UI, system-ui, sans-serif; padding: 24px; }
      .card { border: 1px solid #ddd; border-radius: 12px; padding: 16px; max-width: 720px; }
      a { color: #3366cc; }
    </style>
  </head>
  <body>
    <div class="card">
      <h2>Step 2</h2>
      <p>Reached step2 for <strong>${version}</strong>.</p>
      <p><a href="/?v=${encodeURIComponent(version)}">Back</a></p>
    </div>
  </body>
</html>`;
}

app.get("/", (req, res) => {
  const version = req.query.v === "v2" ? "v2" : req.query.v === "v1" ? "v1" : defaultVersion;
  res.type("html").send(renderIndex(version));
});
app.get("/health", (_req, res) => {
  res.json({ ok: true, default: defaultVersion });
});
app.get("/step2", (req, res) => {
  const version = req.query.v === "v2" ? "v2" : req.query.v === "v1" ? "v1" : defaultVersion;
  res.type("html").send(renderStep2(version));
});

app.listen(port, () => {
  console.log(
    `[demo-site] default=${defaultVersion} listening on http://localhost:${port}/ (use ?v=v1|v2)`
  );
});
