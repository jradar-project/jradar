// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Tests the coordinate reader of the web page: node firmware/test/test_web.js
const fs = require("fs"), assert = require("assert"), path = require("path");
const html = fs.readFileSync(path.join(__dirname, "../web/index.html"), "utf8");
const code = html.split("// --- text to coordinate")[1].split("// --- end ---")[0];
const { readCenter, decimal, minutes, pushBand, readLevel, readNumber } = new Function(code.slice(code.indexOf("\n")) + "\nreturn {readCenter, decimal, minutes, pushBand, readLevel, readNumber};")();
const ok = (text, lat, lon) => {
  const c = readCenter(text);
  assert(!c.error && Math.abs(c.lat - lat) < 1e-6 && Math.abs(c.lon - lon) < 1e-6, text + " " + JSON.stringify(c));
};
ok("https://www.google.com/maps/@50.0333,8.5706,12z", 50.0333, 8.5706);
ok("https://www.google.de/maps/@-33.9,151.2,3a,75y?entry=ttu", -33.9, 151.2);
// The middle of the map is used, not the selected place.
ok("https://www.google.com/maps/place/X/@50.1,8.6,14z/data=!3m1!4b1!4m6!8m2!3d50.2!4d8.7", 50.1, 8.6);
ok("https://www.google.com/maps/data=!8m2!3d50.2!4d-8.7", 50.2, -8.7);
ok("https://maps.google.com/?q=50.2,8.7", 50.2, 8.7);
ok("https://www.google.com/maps?q=50.2%2C8.7", 50.2, 8.7);
for (const bad of ["https://maps.app.goo.gl/abc", "https://example.com/"]) assert(readCenter(bad).error, bad);
let cases = 0;
for (const line of fs.readFileSync(path.join(__dirname, "data/coordinates.txt"), "utf8").split("\n")) {
  if (!line || line[0] === "#") continue;
  const f = line.split("|"), c = readCenter(f[0]);
  if (f.length === 2) assert.strictEqual(c.code, f[1], line);
  else {
    assert(!c.error && Math.abs(c.lat - f[1]) < 2e-5 && Math.abs(c.lon - f[2]) < 2e-5, line + JSON.stringify(c));
    assert.strictEqual(c.letters ? decimal(c) : minutes(c), f[3], line);
  }
  ++cases;
}
assert(cases > 30);
for (const [low, high, upper, want] of [[150, 150, false, "150,200"], [100, 100, true, "50,100"], [400, 400, false, "400,500"],
  [0, -1, true, "-1,-1"], [0, -1, false, "0,50"], [300, 100, true, "50,100"], [300, 50, true, "0,50"], [300, 100, false, "300,350"],
  [-1, -1, true, "-1,-1"], [50, 100, true, "50,100"], [500, 250, false, "500,500"], [500, 250, true, "200,250"]])
  assert.strictEqual(String(pushBand(low, high, upper)), want);
// Same rules as for the MCDU pages, see radar/mcdu_entry.hpp.
for (const [text, upper, want] of [["240", true, 240], ["FL240", true, 240], ["fl 240", true, 240], ["24000", true, null], ["GND", false, -1],
  ["0", false, 0], ["0", true, null], ["450", true, 500], ["450", false, 500], ["601", true, null], ["FL2400", true, null], ["2x", true, null], ["", true, null]])
  assert.strictEqual(readLevel(text, upper), want, text);
for (const [text, want] of [["35", 35], ["2.5", 2.5], ["2,5 nm", 2.5], ["0.4", null], ["1e1", null], ["", null], [".", null], ["-5", null]])
  assert.strictEqual(readNumber(text, 0.5, 250), want, text);
// The page and the device have the same colors, themes and layers.
const list = (name) => JSON.parse(html.match(new RegExp(name + "=(\\[.*?\\])"))[1]);
const source = (file) => fs.readFileSync(path.join(__dirname, "../src/ui", file), "utf8");
assert.deepStrictEqual(list("THEMES"), [...source("theme.cpp").matchAll(/^    \{"(\w+)", (?:true|false)/gm)].map((m) => m[1]));
assert.deepStrictEqual(list("LAYERS"), JSON.parse("[" + source("text.hpp").match(/kLayerNames\[\] = \{([^}]*)\}/)[1] + "]"));
const colors = JSON.parse(html.match(/const COLORS=(\[\[.*?\]\]);/)[1]);
const palette = [...fs.readFileSync(path.join(__dirname, "../src/ui/palette.hpp"), "utf8")
  .matchAll(/\{"(\w+)", "(\w+)", 0x(\w{6}), 0x(\w{6})\}/g)].map((m) => m.slice(1));
assert.strictEqual(palette.length, 16);
assert.deepStrictEqual(colors, palette);
// The help texts, too.
const block = source("text.hpp").split("kHelpEntries[] = {")[1].split("};")[0];
const onDevice = [...block.matchAll(/\{(?:"\w*"|LV_SYMBOL_\w+), "([^"]+)", "([^"]+)"\}/g)].map((m) => m.slice(1));
const onPage = [...html.split('id="help2"')[1].split("</dl>")[0].matchAll(/<dt>(.*?)<\/dt><dd>(.*?)<\/dd>/g)].map((m) => m.slice(1));
assert.strictEqual(onDevice.length, 7);
assert.deepStrictEqual(onPage, onDevice);
console.log("web tests passed");
