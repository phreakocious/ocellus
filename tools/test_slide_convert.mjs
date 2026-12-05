// Golden: config.html's packRgb565 must match tools/test_slide_convert.py. Run: node tools/test_slide_convert.mjs
// Read from config.html itself -- a copy here could never fail when the page's function changed.
import { readFileSync } from "fs";
const html = readFileSync(new URL("../config.html", import.meta.url), "utf8");
const src = html.match(/^function packRgb565\(rgba\) \{[\s\S]*?^\}$/m);
if (!src) throw new Error("packRgb565 not found in config.html");
const packRgb565 = new Function(src[0] + "\nreturn packRgb565;")();
const rgba = new Uint8ClampedArray(240 * 240 * 4);
const set = (x, y, r, g, b) => { const i = (y * 240 + x) * 4; rgba[i] = r; rgba[i+1] = g; rgba[i+2] = b; rgba[i+3] = 255; };
set(120, 120, 248, 0, 0); set(10, 120, 0, 252, 0);
const out = packRgb565(rgba), off = (x, y) => (y * 240 + x) * 2;
const eq = (o, a, b) => { if (out[o] !== a || out[o+1] !== b) throw new Error(`fail @${o}: ${out[o]},${out[o+1]} != ${a},${b}`); };
eq(off(120,120), 0x00, 0xF8); eq(off(10,120), 0xE0, 0x07); eq(off(0,0), 0x00, 0x00);
console.log("OK: packRgb565 golden");
