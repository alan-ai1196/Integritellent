/**
 * Prebuild guard: ensures no shadow .js entry files exist alongside .tsx sources.
 * This prevents bundler ambiguity where App.js could be loaded instead of App.tsx.
 *
 * Usage: node scripts/check-no-shadow-entry.js
 * Exit code 1 if shadow files detected, 0 otherwise.
 */
import { existsSync } from "node:fs";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";

const __dirname = dirname(fileURLToPath(import.meta.url));
const srcDir = join(__dirname, "..", "src");

const shadowFiles = [
    { js: "App.js", tsx: "App.tsx" },
    { js: "main.js", tsx: "main.tsx" },
];

let hasShadow = false;

for (const { js, tsx } of shadowFiles) {
    const jsPath = join(srcDir, js);
    const tsxPath = join(srcDir, tsx);
    if (existsSync(jsPath) && existsSync(tsxPath)) {
        console.error(
            `\n❌ ERROR: Shadow entry file detected!\n` +
            `   Found: src/${js} alongside src/${tsx}\n` +
            `   This causes bundler ambiguity and must be removed.\n` +
            `   Delete src/${js} to fix.\n`
        );
        hasShadow = true;
    }
}

if (hasShadow) {
    process.exit(1);
}

console.log("✓ No shadow entry files detected.");
