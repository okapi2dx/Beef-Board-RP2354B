import { DfuDevice } from "$lib/types/dfu";
import { at90ReconnectIdentities, captureReconnectTarget, detectDevice, isBeefDevice, prepareSettingsDisconnect, type ChooseBoard, type ReconnectTarget, readBoardInfo, waitForReconnection } from "$lib/types/hid";
import type { BoardInfo } from "$lib/types/board";

class AppState {
  disableConfigTab = $state(false);
  device = $state<HIDDevice | null>(null);
  boardInfo = $state<BoardInfo | null>(null);
  error = $state<string | undefined>();
  connecting = $state(false);
  dfuReconnectAvailable = $state(false);
  dfuTarget = $state.raw<ReconnectTarget | null>(null);
}

export const appState = new AppState();

async function closeDeviceBestEffort(device: HIDDevice | null, timeoutMs = 750): Promise<void> {
  if (!device) return;
  await Promise.race([
    device.close().catch(() => {}),
    new Promise<void>((resolve) => setTimeout(resolve, timeoutMs))
  ]);
}

export async function onDisconnect(event?: HIDConnectionEvent): Promise<void> {
  // Ignore a late disconnect event from the old USB instance after a restart.
  // Otherwise it can tear down the newly re-enumerated/reconnected device.
  if (event?.device && appState.device && event.device !== appState.device) return;

  navigator.hid.removeEventListener('disconnect', onDisconnect);
  const device = appState.device;
  appState.device = null;
  appState.boardInfo = null;
  await closeDeviceBestEffort(device);
  appState.disableConfigTab = false;
  appState.error = undefined;
}

async function finishConnection(device: HIDDevice | null): Promise<void> {
  appState.device = device;
  appState.boardInfo = null;
  if (!device) return;
  // Watch removal before awaiting USB reports; a late result must not restore
  // the board information after disconnect or overwrite a new connection.
  navigator.hid.addEventListener('disconnect', onDisconnect);
  const boardInfo = await readBoardInfo(device);
  if (appState.device !== device) return;
  appState.boardInfo = boardInfo;
  appState.dfuReconnectAvailable = false;
  appState.dfuTarget = null;
  appState.error = undefined;
}

export async function connectDevice(
  chooseBoard?: ChooseBoard,
  expectedSerial?: string,
  modeSelection?: { discover: () => Promise<HIDDevice[]>; verify: (device: HIDDevice) => Promise<void>; select: (device: HIDDevice) => void }
): Promise<void> {
  if (appState.connecting) return;
  appState.connecting = true;
  appState.error = undefined;
  const previous = appState.device;
  let selected: HIDDevice | null = null;
  try {
    selected = await detectDevice(chooseBoard, expectedSerial, modeSelection?.discover);
    if (!selected) return;
    const modeOnly = modeSelection && !isBeefDevice(selected);
    if (previous && appState.device === previous) await prepareSettingsDisconnect();
    if (modeOnly) await modeSelection.verify(selected);
    if (previous && appState.device === previous) {
      await onDisconnect();
      if (selected === previous) await selected.open();
      if (modeOnly) await modeSelection.verify(selected);
    }
    if (modeOnly) {
      modeSelection.select(selected);
    } else {
      await finishConnection(selected);
    }
  } catch (err) {
    if (selected && appState.device === selected) await onDisconnect();
    else if (selected && selected !== previous) await closeDeviceBestEffort(selected);
    appState.error = `Error communicating with device: ${err}`;
  } finally {
    appState.connecting = false;
  }
}

export async function getDfuReconnectTarget(requireUniqueBootloader = false): Promise<ReconnectTarget> {
  const bootloader = await captureReconnectTarget(null);
  const saved = appState.dfuTarget;
  if (window.beefNative?.usbLocation && requireUniqueBootloader && !bootloader.port) {
    throw new Error('書き込みモードの基板を1台だけ接続してください。');
  }
  if (saved?.port && bootloader.port && saved.port !== bootloader.port) {
    throw new Error('書き込みモードの基板が選択したUSBポートと一致しません。');
  }
  return { serial: saved?.serial ?? null, port: saved?.port ?? bootloader.port };
}

export async function reconnectDfuDevice(): Promise<void> {
  if (appState.connecting) return;

  appState.connecting = true;
  appState.error = undefined;
  let webUsbError: unknown;
  let nativeExitCode: number | null = null;

  try {
    const target = await getDfuReconnectTarget(true);
    // Prefer WebUSB while the reconnect click still carries a user gesture.
    // This works when the Atmel DFU interface is bound to WinUSB.
    let startedWithWebUsb = false;
    try {
      const dfu = await DfuDevice.connect();
      if (dfu) {
        await dfu.startApplication();
        startedWithWebUsb = true;
      }
    } catch (err) {
      webUsbError = err;
    }

    if (startedWithWebUsb) {
      appState.dfuReconnectAvailable = false;
      await waitForReconnection(20000, at90ReconnectIdentities, null, target);
      appState.dfuTarget = null;
      return;
    }

    // Fall back to the bundled patched AVRDUDE. This covers the legacy
    // beef-tool/libusb driver path that Chromium cannot claim through WebUSB.
    if (window.beefNative) {
      const result = await window.beefNative.restartDfu(target.port);
      nativeExitCode = result.exitCode;
      await waitForReconnection(20000, at90ReconnectIdentities, null, target);
      appState.dfuReconnectAvailable = false;
      appState.dfuTarget = null;
      return;
    }

    const webUsbDetail = webUsbError ? `; WebUSB: ${webUsbError}` : '';
    const nativeDetail = window.beefNative
      ? `; AVRDUDE終了コード: ${nativeExitCode ?? 'unknown'}`
      : '';
    throw new Error(`DFUデバイスを通常モードへ切り替えられませんでした${webUsbDetail}${nativeDetail}`);
  } catch (err) {
    await onDisconnect();
    appState.error = `Error communicating with device: ${err}`;
  } finally {
    appState.connecting = false;
  }
}
