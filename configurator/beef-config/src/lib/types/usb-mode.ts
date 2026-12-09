import { deviceSerialNumber, discoverNativeHid } from './hid';
import { featureReportPayload } from './feature-report';

const MAGIC = [66, 69, 69, 70, 85, 83, 66, 49]; // BEEFUSB1
export type UsbMode = 0 | 1;
export type UsbModeStatus = { current: UsbMode; saved: UsbMode; pending: number; status: number };
const checksum = (bytes: Uint8Array) => bytes.slice(0, 15).reduce((n, v) => (n + v) & 255, 0);
export const usbModeFilters: HIDDeviceFilter[] = [
  { vendorId: 0xfeed, productId: 3, usagePage: 0xffeb, usage: 2 },
  { vendorId: 0xfeed, productId: 0, usagePage: 0xffeb, usage: 2 },
  { vendorId: 0x1ccf, productId: 0x1018, usagePage: 0xffeb, usage: 2 },
  { vendorId: 0x1ccf, productId: 0x8048, usagePage: 0xffeb, usage: 2 }
];

export function hasUsbModeFeature(device: HIDDevice): boolean {
  return usbModeFilters.some(f => device.vendorId === f.vendorId && device.productId === f.productId) &&
    device.collections.some(c => c.usagePage === 0xffeb && c.usage === 2 &&
      c.featureReports?.some(r => r.reportId === 0 && (r.items ?? []).reduce((n, i) => n + (i.reportSize ?? 0) * (i.reportCount ?? 0), 0) === 128));
}
export function parseUsbMode(data: DataView): UsbModeStatus {
  const payload = featureReportPayload(data, 0, [16]);
  const b = new Uint8Array(payload.buffer, payload.byteOffset, payload.byteLength);
  if (b.length !== 16 || !MAGIC.every((v, i) => b[i] === v) || b[8] !== 1 ||
      b[9] > 1 || b[10] > 1 || ![0, 1, 255].includes(b[11]) || b[12] > 2 ||
      b[13] || b[14] || b[15] !== checksum(b)) throw new Error('USBモードの情報を確認できません。USBモード切替に対応したファームウェアが必要です。');
  return { current: b[9] as UsbMode, saved: b[10] as UsbMode, pending: b[11], status: b[12] };
}
export function usbModeRequest(mode: UsbMode): Uint8Array {
  if (mode !== 0 && mode !== 1) throw new Error('Invalid USB mode');
  const b = new Uint8Array(16); b.set(MAGIC); b[8] = 1; b[9] = mode; b[15] = checksum(b); return b;
}
async function timed<T>(p: Promise<T>): Promise<T> {
  let timer: ReturnType<typeof setTimeout> | undefined;
  try { return await Promise.race([p, new Promise<never>((_, reject) => { timer = setTimeout(() => reject(new Error('基板の応答がありません。再接続してください。')), 2500); })]); }
  finally { clearTimeout(timer); }
}
export async function readUsbMode(device: HIDDevice): Promise<UsbModeStatus> {
  if (!hasUsbModeFeature(device)) throw new Error('この基板でUSBモード切替を利用するには、対応したファームウェアが必要です。');
  if (!device.opened) await timed(device.open());
  return parseUsbMode(await timed(device.receiveFeatureReport(0)));
}
export async function setUsbMode(device: HIDDevice, mode: UsbMode): Promise<void> {
  const state = await readUsbMode(device); // Verify our magic before sending any write.
  if (state.status === 1) throw new Error('切替処理中です。再接続を待ってください。');
  if (state.current === mode && state.saved === mode && state.status === 0) return;
  await timed(device.sendFeatureReport(0, new Uint8Array(usbModeRequest(mode)).buffer));
}

export type UsbModeConnection = { device: HIDDevice; info: UsbModeStatus };
class UsbModeError extends Error {}
const multipleBoards = 'Beefboardが複数検出されました。1台だけ接続してください。';

export async function usbLocation(device: HIDDevice): Promise<string> {
  if (!window.beefNative?.usbLocation) throw new UsbModeError('USB接続先を確認できる最新版のアプリを使用してください。');
  const output = await window.beefNative.usbLocation();
  const rows = output.trim().split(/\r?\n/).filter(row => row && !row.startsWith('03EB2FFB:'));
  const serial = deviceSerialNumber(device)?.toUpperCase();
  if (!serial && rows.length > 1) throw new UsbModeError(multipleBoards);
  const identity = [device.vendorId, device.productId].map(n => n.toString(16).padStart(4, '0')).join('').toUpperCase();
  const matches = rows.map(row => row.toUpperCase()).filter(row =>
    row.startsWith(identity + ':') && (!serial || row.endsWith(':' + serial)));
  if (matches.length > 1) throw new UsbModeError('同じシリアル番号の基板が複数あります。対象の基板だけを接続してください。');
  const row = matches[0];
  if (!row?.startsWith(identity + ':') || !row.slice(9)) throw new Error('USB接続先を確認できません。');
  return row.slice(9);
}

export async function discoverUsbMode(allowPermission = false, refreshPermission = false, targetSerial?: string): Promise<UsbModeConnection | null> {
  const matches = (devices: HIDDevice[]) => devices.filter(device =>
    hasUsbModeFeature(device) && (!targetSerial || deviceSerialNumber(device)?.toUpperCase() === targetSerial.toUpperCase()));
  let devices = matches(await navigator.hid.getDevices());
  if (allowPermission && (!devices.length || refreshPermission)) {
    if (window.beefNative?.discoverHidDevices) devices = matches(await discoverNativeHid(2));
    else {
      if (window.beefNative?.authorizeUsbMode) await window.beefNative.authorizeUsbMode();
      else await navigator.hid.requestDevice({ filters: usbModeFilters });
      devices = matches(await navigator.hid.getDevices());
    }
  }
  if (devices.length > 1) throw new UsbModeError(multipleBoards);
  if (!devices.length) return null;
  return { device: devices[0], info: await readUsbMode(devices[0]) };
}
async function probeDxollerBoard(device: HIDDevice): Promise<boolean> {
  const wasOpen = device.opened;
  try {
    return (await readUsbMode(device)).current === 1;
  } catch {
    return false;
  } finally {
    if (!wasOpen && device.opened) await timed(device.close()).catch(() => {});
  }
}

export async function discoverDxollerBoards(): Promise<HIDDevice[]> {
  const devices = window.beefNative?.discoverHidDevices
    ? await discoverNativeHid(2)
    : await navigator.hid.getDevices();
  const candidates = [...new Set(devices.filter(hasUsbModeFeature))];
  const confirmed = await Promise.all(candidates.map(probeDxollerBoard));
  return candidates.filter((_, index) => confirmed[index]);
}

export async function confirmDxollerBoard(device: HIDDevice): Promise<void> {
  const present = async () => (await timed(navigator.hid.getDevices())).includes(device);
  if (!await present() || !await probeDxollerBoard(device) || !await present()) {
    throw new Error('選択したDXOLLER基板が見つかりません。接続を確認して選び直してください。');
  }
}

export async function waitForUsbMode(target: UsbMode, expectedLocation: string, signal?: AbortSignal, timeoutMs = 15000, targetSerial?: string): Promise<UsbModeConnection> {
  const deadline = Date.now() + timeoutMs;
  let nextPermission = Date.now() + 600;
  while (Date.now() < deadline && !signal?.aborted) {
    try {
      const allow = Date.now() >= nextPermission;
      if (allow) nextPermission = Date.now() + 2000;
      const found = await discoverUsbMode(allow && !!(window.beefNative?.discoverHidDevices || window.beefNative?.authorizeUsbMode), true, targetSerial);
      if (found?.info.status === 2) throw new UsbModeError('起動モードの保存に失敗しました。');
      if (found && found.info.current === target && found.info.saved === target && found.info.status === 0) {
        if (await usbLocation(found.device) !== expectedLocation) {
          throw new UsbModeError('切替前と異なる基板またはUSBポートを検出しました。元のUSBポートを確認してください。');
        }
        if (!signal?.aborted && found.device.opened) return found;
      }
    } catch (error) {
      if (error instanceof UsbModeError) throw error;
      // A removed HID handle is expected while the firmware reboots.
    }
    await new Promise(resolve => setTimeout(resolve, 250));
  }
  throw new Error('切替先のUSBモードを確認できませんでした。USBを挿し直して現在のモードを確認してください。');
}
