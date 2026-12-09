import { test, after } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import ts from 'typescript';
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'beef-usb-mode-'));
after(() => { for (const file of fs.readdirSync(dir)) fs.unlinkSync(path.join(dir, file)); fs.rmdirSync(dir); });
for (const name of ['feature-report', 'usb-mode']) {
  const source = fs.readFileSync(`src/lib/types/${name}.ts`, 'utf8');
  const code = ts.transpileModule(source, { compilerOptions: { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.ES2022 } }).outputText
    .replace("'./feature-report'", "'./feature-report.mjs'")
    .replace("import { deviceSerialNumber, discoverNativeHid } from './hid';",
      "const deviceSerialNumber = device => device.serialNumber; const discoverNativeHid = usage => window.beefNative.discoverHidDevices(usage);");
  fs.writeFileSync(path.join(dir, `${name}.mjs`), code);
}
const m = await import(pathToFileURL(path.join(dir, 'usb-mode.mjs')));
function status(current = 0, saved = 0) {
  const bytes = m.usbModeRequest(current); bytes[10] = saved; bytes[11] = 255;
  bytes[15] = bytes.slice(0, 15).reduce((a, b) => (a + b) & 255, 0);
  return new DataView(bytes.buffer);
}
function board(response = status()) {
  const writes = [];
  return { vendorId: 0x1ccf, productId: 0x8048, opened: false,
    collections: [{ usagePage: 0xffeb, usage: 2, featureReports: [{ reportId: 0, items: [{ reportSize: 8, reportCount: 16 }] }] }],
    async open() { this.opened = true; }, async receiveFeatureReport(id) { assert.equal(id, 0); return response; },
    async sendFeatureReport(id, data) { writes.push({ id, bytes: [...new Uint8Array(data)] }); }, writes };
}
test('recognize MI04 feature separately from normal config and native controller', () => {
  assert.ok(m.hasUsbModeFeature(board()));
  assert.ok(m.hasUsbModeFeature({...board(),vendorId:0xfeed,productId:3}));
  assert.equal(m.hasUsbModeFeature({ ...board(), vendorId: 0x1234 }), false);
  assert.equal(m.hasUsbModeFeature({ ...board(), collections: [{ usagePage: 0xffeb, usage: 1 }] }), false);
  assert.equal(m.hasUsbModeFeature({ ...board(), collections: [{ usagePage: 0xffeb, usage: 2 }] }), false);
});
test('parse both USB personalities and optional unnumbered report prefix', () => {
  for (const current of [0, 1]) for (const saved of [0, 1]) {
    assert.deepEqual(m.parseUsbMode(status(current, saved)), { current, saved, pending: 255, status: 0 });
    const padded = new Uint8Array(17); padded.set(new Uint8Array(status(current, saved).buffer), 1);
    assert.equal(m.parseUsbMode(new DataView(padded.buffer)).current, current);
  }
});
test('validate protocol before any write; reads do not save settings', async () => {
  const b = board(); await m.readUsbMode(b); assert.equal(b.writes.length, 0);
  await m.setUsbMode(b, 1); assert.deepEqual(b.writes[0], { id: 0, bytes: [...m.usbModeRequest(1)] });
  const bad = board(new DataView(new ArrayBuffer(16)));
  await assert.rejects(() => m.setUsbMode(bad, 1)); assert.equal(bad.writes.length, 0);
  const corrupt = status(); corrupt.setUint8(15, corrupt.getUint8(15) ^ 1); assert.throws(() => m.parseUsbMode(corrupt));
  assert.throws(() => m.usbModeRequest(2));
});

test('automatic discovery reuses the single connected board without writes or a picker', async () => {
  const b = board(); let grants = 0;
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { hid: { getDevices: async () => [b] } } });
  globalThis.window = { beefNative: { authorizeUsbMode: async () => { grants++; } } };
  const found = await m.discoverUsbMode(true); assert.equal(found.device, b); assert.equal(grants, 0); assert.equal(b.writes.length, 0);
  navigator.hid.getDevices = async () => [b, board()];
  await assert.rejects(() => m.discoverUsbMode(), /複数/);
});
test('native mode permission is requested only when needed, then validated', async () => {
  const b = board(status(1, 1)); let granted = false;
  navigator.hid.getDevices = async () => granted ? [b] : [];
  window.beefNative.authorizeUsbMode = async () => { granted = true; return 1; };
  assert.equal((await m.discoverUsbMode(true)).info.current, 1); assert.equal(b.writes.length, 0);
});
test('reconnect waits through an absent/stale identity and verifies current and saved mode', async () => {
  window.beefNative.usbLocation = async () => '1CCF8048:PORT:A';
  const next = board(status(1, 1)); let reads = 0;
  navigator.hid.getDevices = async () => ++reads < 2 ? [] : [next];
  const found = await m.waitForUsbMode(1, 'PORT:A', undefined, 1500); assert.equal(found.device, next);
  const wrongSaved = board(status(1, 0)); navigator.hid.getDevices = async () => [wrongSaved];
  const timeoutMessage = /切替先のUSBモードを確認できませんでした/;
  await assert.rejects(() => m.waitForUsbMode(1, 'PORT:A', undefined, 1), timeoutMessage);
  const abort = new AbortController(); abort.abort();
  await assert.rejects(() => m.waitForUsbMode(1, 'PORT:A', abort.signal, 100), timeoutMessage);
  assert.equal(next.writes.length, 0);
});

test('reject multiple boards, changed ports and swapped serials without timing out', async () => {
  const ready = board(status(1, 1));
  navigator.hid.getDevices = async () => [ready, board()];
  await assert.rejects(m.waitForUsbMode(1, 'PORT:A', undefined, 500), /複数/);
  navigator.hid.getDevices = async () => [ready];
  for (const value of ['OTHER:A', 'PORT:B']) {
    window.beefNative.usbLocation = async () => '1CCF8048:' + value;
    await assert.rejects(m.waitForUsbMode(1, 'PORT:A', undefined, 500), /異なる/);
  }
  window.beefNative.usbLocation = async () => '1CCF8048:PORT:A\n1CCF8048:OTHER:B';
  await assert.rejects(m.waitForUsbMode(1, 'PORT:A', undefined, 500), /複数/);
});

test('switch only the selected board while another is connected', async () => {
  const untouched = {...board(status(1, 1)), serialNumber:'B'};
  const selected = {...board(), serialNumber:'A'};
  const replacement = {...board(status(1, 1)), serialNumber:'A'};
  const otherRow = '1CCF8048:OTHER:B';
  window.beefNative.usbLocation = async () => [otherRow, '1CCF8048:PORT:A'].join('\n');
  navigator.hid.getDevices = async () => [untouched, selected];
  const found = await m.discoverUsbMode(false, false, 'A');
  assert.equal(found.device, selected);
  assert.equal(await m.usbLocation(found.device), 'PORT:A');
  await m.setUsbMode(found.device, 1);
  assert.equal(selected.writes.length, 1);
  assert.equal(untouched.writes.length, 0);

  let reads = 0;
  navigator.hid.getDevices = async () => ++reads < 2 ? [untouched] : [untouched, replacement];
  assert.equal((await m.waitForUsbMode(1, 'PORT:A', undefined, 1200, 'A')).device, replacement);
  navigator.hid.getDevices = async () => [untouched];
  await assert.rejects(m.waitForUsbMode(1, 'PORT:A', undefined, 300, 'A'), /確認できませんでした/);
  navigator.hid.getDevices = async () => [untouched, replacement];
  window.beefNative.usbLocation = async () => [otherRow, '1CCF8048:WRONG:A'].join('\n');
  await assert.rejects(m.waitForUsbMode(1, 'PORT:A', undefined, 400, 'A'), /異なる/);
  navigator.hid.getDevices = async () => [replacement, {...replacement}];
  await assert.rejects(m.discoverUsbMode(false, false, 'A'), /複数/);
});

test('list only DXOLLER devices through the USB mode interface', async () => {
  const normal = board();
  const dxoller = {...board(status(1,1)), opened:true, serialNumber:'DX'};
  const bad = board(new DataView(new ArrayBuffer(16)));
  for (const device of [normal, dxoller, bad]) device.close = async () => { device.opened = false; };
  navigator.hid.getDevices = async () => [normal,dxoller,bad];
  assert.deepEqual(await m.discoverDxollerBoards(),[dxoller]);
  assert.equal(dxoller.opened,true);
  assert.equal(normal.opened,false);
  assert.equal(bad.opened,false);
  assert.ok([normal,dxoller,bad].every(device=>device.writes.length===0));
});

test('reject a DXOLLER board unplugged after it entered the picker', async () => {
  const device = board(status(1,1));
  device.close = async () => { device.opened=false; };
  navigator.hid.getDevices = async () => [device];
  await m.confirmDxollerBoard(device);
  navigator.hid.getDevices = async () => [];
  await assert.rejects(m.confirmDxollerBoard(device),/基板が見つかりません/);
});
