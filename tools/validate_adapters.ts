import fs from "node:fs";
import path from "node:path";
import process from "node:process";
import Ajv from "ajv";
import addFormats from "ajv-formats";

function getArg(name: string): string | undefined {
  const idx = process.argv.indexOf(name);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  return undefined;
}

function resolveDefaultAdaptersDir(): string {
  const appData = process.env.APPDATA;
  if (!appData) {
    const base = path.resolve(process.cwd(), "..", "..", "appdata");
    const next = path.join(base, "Integritellent", "adapters");
    const legacy = path.join(base, "AgenticWorkspace", "adapters");
    if (fs.existsSync(next)) return next;
    if (fs.existsSync(legacy)) return legacy;
    return next;
  }
  const next = path.join(appData, "Integritellent", "adapters");
  const legacy = path.join(appData, "AgenticWorkspace", "adapters");
  if (fs.existsSync(next)) return next;
  if (fs.existsSync(legacy)) return legacy;
  return next;
}

const dir = path.resolve(getArg("--dir") ?? resolveDefaultAdaptersDir());
const schemaPath = path.resolve(
  path.join(process.cwd(), "..", "packages", "adapters", "schemas", "adapter.schema.json")
);

if (!fs.existsSync(schemaPath)) {
  console.error(`Schema not found: ${schemaPath}`);
  process.exit(2);
}

const schema = JSON.parse(fs.readFileSync(schemaPath, "utf-8"));
const ajv = new Ajv({ allErrors: true, strict: false });
addFormats(ajv);
const validate = ajv.compile(schema);

if (!fs.existsSync(dir)) {
  console.error(`Adapters dir not found: ${dir}`);
  process.exit(1);
}

const files = fs.readdirSync(dir).filter((f) => f.endsWith(".json"));
let ok = true;

for (const file of files) {
  const full = path.join(dir, file);
  let data: unknown;
  try {
    data = JSON.parse(fs.readFileSync(full, "utf-8"));
  } catch (e) {
    ok = false;
    console.error(`Invalid JSON: ${full}`);
    console.error(e);
    continue;
  }

  const valid = validate(data);
  if (!valid) {
    ok = false;
    console.error(`Schema validation failed: ${full}`);
    console.error(validate.errors);
  }
}

if (!ok) {
  process.exit(1);
}

console.log(`OK: ${files.length} adapter(s) validated in ${dir}`);
