const { app, BrowserWindow, session, dialog, shell, net, ipcMain } = require('electron');
const path = require('node:path');
const fs = require('node:fs');
const os = require('node:os');
const { pathToFileURL } = require('node:url');
const { ORIGIN, trusted, allowedDevice } = require('./policy.cjs');
const { waitForHidDevice } = require('./hid-chooser.cjs');
const { createFlasher, matchesDfuPort } = require('./native-flash.cjs');
const { checkForUpdate, checkForFirmwareUpdate, formatReleaseVersion } = require('./update-check.cjs');

const startupLogPath = path.join(os.tmpdir(), 'Beef Board Configurator-startup.log');
let startupLogEnabled = false;
function startupLog(message) {
  if (!startupLogEnabled) return;
  try {
    fs.appendFileSync(startupLogPath, `[${new Date().toISOString()}] ${message}\n`, 'utf8');
  } catch { /* Logging must never block startup. */ }
}
process.on('uncaughtException', error => {
  startupLog(`uncaughtException: ${error?.stack || error}`);
  try { dialog.showErrorBox('起動エラー', String(error)); } catch { /* best effort */ }
  app.quit();
});
process.on('unhandledRejection', error => {
  startupLog(`unhandledRejection: ${error?.stack || error}`);
});
process.on('exit', code => startupLog(`process exit code=${code}`));

let window;
let activateWhenReady = false;
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

function activateMainWindow() {
  if (!window || window.isDestroyed()) {
    activateWhenReady = true;
    startupLog('window activation queued');
    return;
  }
  activateWhenReady = false;
  if (window.isMinimized()) window.restore();
  window.show();
  window.focus();
  startupLog('window activated');
}

if (process.env.BEEF_TEST_USER_DATA) app.setPath('userData', process.env.BEEF_TEST_USER_DATA);
const hasInstanceLock = process.env.BEEF_TEST_USER_DATA ? true : app.requestSingleInstanceLock();
if (hasInstanceLock) {
  // Only the primary process starts a new log; secondary launches must not erase it.
  try { fs.writeFileSync(startupLogPath, '', 'utf8'); } catch { /* Logging must never block startup. */ }
  startupLogEnabled = true;
  startupLog(`process start pid=${process.pid} packaged=${app.isPackaged} exec=${process.execPath}`);
}
startupLog(`single-instance lock=${hasInstanceLock}`);
if (!hasInstanceLock) {
  // The primary instance receives the second-instance event and is responsible
  // for showing its window. Exit immediately so a portable secondary process
  // never lingers while Electron is still becoming ready.
  startupLog('secondary instance exiting');
  app.quit();
} else {
  app.on('second-instance', () => {
    startupLog('second-instance received');
    activateMainWindow();
  });
  app.whenReady().then(() => {
    startupLog('app ready');
    return start();
  }).then(() => startupLog('start completed')).catch(error => {
    startupLog(`startup failure: ${error?.stack || error}`);
    dialog.showErrorBox('起動エラー', String(error));
    app.quit();
  });
}
app.on('window-all-closed', () => app.quit());

async function loadUiWithRetry(targetUrl, attempts = 3) {
  let lastError;
  for (let attempt = 1; attempt <= attempts; attempt++) {
    try {
      startupLog(`UI load attempt ${attempt}/${attempts}`);
      await window.loadURL(targetUrl);
      startupLog(`UI load attempt ${attempt} succeeded`);
      return;
    } catch (error) {
      lastError = error;
      startupLog(`UI load attempt ${attempt} failed: ${error?.stack || error}`);
      if (attempt < attempts) await sleep(500);
    }
  }
  throw lastError || new Error('UI load failed');
}

async function start() {
  startupLog('start entered');
  const noPhysicalUsb = process.env.BEEF_TEST_NO_USB === '1';
  let usbModeGrantPending = false;
  let configDiscovery = null;
  async function readUsbLocation() {
    const script = fs.readFileSync(path.join(__dirname, 'usb-location.ps1'), 'utf8');
    const powershell = path.join(process.env.SystemRoot, 'System32', 'WindowsPowerShell', 'v1.0', 'powershell.exe');
    const exec = require('node:util').promisify(require('node:child_process').execFile);
    const { stdout } = await exec(powershell, ['-NoProfile', '-NonInteractive', '-Command', script],
      { windowsHide: true, timeout: 8000 });
    return stdout;
  }
  const flasher = createFlasher(app.isPackaged ? path.join(process.resourcesPath, 'avrdude') : path.join(__dirname, '../beef-tool/avrdude'));
  const authorize = event => {
    if (event.sender !== window?.webContents || event.senderFrame !== window.webContents.mainFrame || !trusted(event.senderFrame.url)) throw new Error('Unauthorized');
  };
  ipcMain.handle('beef:select-firmware', async event => {
    authorize(event);
    if (flasher.busy) throw new Error('書き込み中です。');
    const result = await dialog.showOpenDialog(window, { title: 'BEEF BOARD用ファームウェアを選択', properties: ['openFile'], filters: [{ name: 'Intel HEX', extensions: ['hex'] }] });
    return flasher.select(result.canceled ? null : result.filePaths[0]);
  });
  ipcMain.handle('beef:flash-firmware', async (event, port) => {
    authorize(event);
    return flasher.flash(text => { if (!window.webContents.isDestroyed()) window.webContents.send('beef:flash-log', text); },
      async () => matchesDfuPort(await readUsbLocation(), port));
  });
  ipcMain.handle('beef:restart-dfu', async (event, port) => {
    authorize(event);
    return flasher.restartDfu(text => { if (!window.webContents.isDestroyed()) window.webContents.send('beef:flash-log', text); },
      async () => matchesDfuPort(await readUsbLocation(), port));
  });
  ipcMain.handle('beef:discover-hid-devices', async (event, usage) => {
    authorize(event);
    if (usage !== 1 && usage !== 2) throw new Error('Unsupported HID usage');
    if (configDiscovery) return;
    // Chromium grants one physical HID device per request. Use the first
    // enumeration as a snapshot and grant each supported board in turn.
    const discovery = { usage, remaining: null, serialNumber: '' };
    configDiscovery = discovery;
    const contents = event.sender;
    try {
      await contents.executeJavaScript('window.beefDiscoveredBoards = []');
      do {
        const found = await contents.executeJavaScript(
          'navigator.hid.requestDevice({filters:[' +
          '{vendorId:65261,productId:0,usagePage:65515,usage:' + usage + '},' +
          '{vendorId:65261,productId:3,usagePage:65515,usage:' + usage + '},' +
          '{vendorId:7375,productId:4120,usagePage:65515,usage:' + usage + '},' +
          '{vendorId:7375,productId:32840,usagePage:65515,usage:' + usage + '}' +
          ']}).then(devices=>{window.beefDiscoveryResult=devices;return devices.length>0;})', true);
        if (found) {
          await contents.executeJavaScript(
            'window.beefDiscoveredBoards.push(...window.beefDiscoveryResult.map(device=>({device,serialNumber:' +
            JSON.stringify(discovery.serialNumber) + '}))); delete window.beefDiscoveryResult;');
        } else {
          await contents.executeJavaScript('delete window.beefDiscoveryResult');
          break;
        }
      } while (discovery.remaining?.size);
    } finally {
      configDiscovery = null;
    }
  });
  ipcMain.handle('beef:authorize-hid-identity', async (event, identity) => {
    authorize(event);
    if (configDiscovery) return 0;
    const supported = [[0xfeed, 0x0000], [0xfeed, 0x0003], [0x1ccf, 0x1018], [0x1ccf, 0x8048]];
    if (!identity || !supported.some(([vendorId, productId]) =>
      identity.vendorId === vendorId && identity.productId === productId)) throw new Error('Unsupported HID identity');
    // WebHID requires a user gesture for requestDevice(). The firmware restart
    // completes after the original mode-selection gesture has expired.
    const code = `navigator.hid.requestDevice({filters:[{vendorId:${identity.vendorId},productId:${identity.productId},usagePage:65515,usage:1}]}).then(devices=>devices.length)`;
    return window.webContents.executeJavaScript(code, true);
  });
  ipcMain.handle('beef:usb-location', async event => {
    authorize(event);
    return readUsbLocation();
  });
  ipcMain.handle('beef:authorize-usb-mode', async event => {
    authorize(event);
    if (usbModeGrantPending || configDiscovery) return 0;
    usbModeGrantPending = true;
    try {
      // Fixed identity/usage allowlist. MI04 is independent of settings MI03.
      return await window.webContents.executeJavaScript(`navigator.hid.requestDevice({filters:[
        {vendorId:65261,productId:0,usagePage:65515,usage:2},
        {vendorId:65261,productId:3,usagePage:65515,usage:2},
        {vendorId:7375,productId:4120,usagePage:65515,usage:2},
        {vendorId:7375,productId:32840,usagePage:65515,usage:2}
      ]}).then(devices=>devices.length)`, true);
    } finally { usbModeGrantPending = false; }
  });
  ipcMain.handle('beef:get-version', async event => {
    authorize(event);
    return formatReleaseVersion(app.getVersion());
  });
  ipcMain.handle('beef:window-visible', event => {
    authorize(event);
    return window.isVisible() && !window.isMinimized();
  });
  ipcMain.handle('beef:check-update', async event => {
    authorize(event);
    try {
      return await checkForUpdate((url, options) => net.fetch(url, options), formatReleaseVersion(app.getVersion()));
    } catch (error) {
      console.warn('Update check failed:', error);
      return null;
    }
  });
  ipcMain.handle('beef:check-firmware-update', async (event, board, currentVersion) => {
    authorize(event);
    try {
      return await checkForFirmwareUpdate((url, options) => net.fetch(url, options), board, currentVersion);
    } catch (error) {
      console.warn('Firmware update check failed:', error);
      return null;
    }
  });
  ipcMain.handle('beef:open-update', async (event, url) => {
    authorize(event);
    if (typeof url !== 'string' || !url.startsWith('https://github.com/okapi2dx/Beef-Board-RP2354B/')) throw new Error('Invalid update URL');
    await shell.openExternal(url);
  });
  const ses = session.fromPartition('persist:beef-board');
  const root = app.isPackaged ? path.join(__dirname, 'ui') : path.join(__dirname, '../beef-config/build');
  // A local HTTPS origin preserves WebHID/WebUSB without opening a listening port.
  await ses.protocol.handle('https', request => {
    if (!trusted(request.url)) return new Response('Forbidden', { status: 403 });
    let name;
    try { name = decodeURIComponent(new URL(request.url).pathname); }
    catch { return new Response('Bad request', { status: 400 }); }
    const file = path.resolve(root, '.' + name);
    if (file !== root && !file.startsWith(root + path.sep)) return new Response('Forbidden', { status: 403 });
    const target = name === '/' ? path.join(root, fs.existsSync(path.join(root, 'index.html')) ? 'index.html' : '404.html') : file;
    if (!fs.existsSync(target) || !fs.statSync(target).isFile()) return new Response('Not found', { status: 404 });
    return net.fetch(pathToFileURL(target).href);
  });
  ses.setPermissionCheckHandler((contents, permission, origin) =>
    contents === window?.webContents && trusted(origin) && ['hid', 'usb'].includes(permission));
  ses.setPermissionRequestHandler((contents, permission, callback) =>
    callback(contents === window?.webContents && trusted(contents.getURL()) && ['hid', 'usb'].includes(permission)));
  ses.setDevicePermissionHandler(details => !noPhysicalUsb && trusted(details.origin) && allowedDevice(details.deviceType, details.device));
  for (const type of ['hid', 'usb']) {
    ses.on(`select-${type}-device`, async (event, details, callback) => {
      event.preventDefault();
      if (noPhysicalUsb) return callback('');
      if (!trusted(details.frame?.url)) return callback('');
      const devices = details.deviceList.filter(device => allowedDevice(type, device));
      if (type === 'hid' && configDiscovery) {
        const candidates = devices.filter(device => device.collections?.some(
          collection => collection.usagePage === 0xffeb && collection.usage === configDiscovery.usage));
        if (!candidates.length) return callback('');
        configDiscovery.remaining ??= new Set(candidates.map(device => device.deviceId));
        const next = candidates.find(device => configDiscovery.remaining.has(device.deviceId));
        if (!next) return callback('');
        configDiscovery.remaining.delete(next.deviceId);
        configDiscovery.serialNumber = next.serialNumber || '';
        return callback(next.deviceId);
      }
      if (!devices.length && type === 'usb') {
        callback('');
        await dialog.showMessageBox(window, { type: 'info', title: '機器が見つかりません',
          message: 'DFU機器が見つかりません。起動モードとWinUSBドライバーを確認して、再接続してください。' });
        return;
      }
      // The new VID/PID may appear after requestDevice starts. Keep this HID
      // chooser alive briefly so Electron can deliver hid-device-added.
      if (!devices.length && type === 'hid' && usbModeGrantPending) return callback('');
      if (!devices.length && type === 'hid') {
        waitForHidDevice(ses, callback, device => allowedDevice('hid', device));
        return;
      }
      if (!devices.length) return callback('');
      if (devices.length === 1) return callback(devices[0].deviceId);
      if (type === 'hid' && usbModeGrantPending) return callback('');
      try {
        const result = await dialog.showMessageBox(window, { title: '接続する機器', message: 'BEEF BOARDを選択してください。',
          buttons: [...devices.map((d, i) => `${i + 1}: ${d.name || d.productName || 'AT90USB1286 DFU'} ${d.serialNumber || (type === 'hid' ? '(シリアル番号なし)' : '')}`), 'キャンセル'],
          cancelId: devices.length, defaultId: 0 });
        callback(devices[result.response]?.deviceId || '');
      } catch { callback(''); }
    });
  }
  startupLog('creating BrowserWindow');
  window = new BrowserWindow({ width: 980, height: 740, useContentSize: true, minWidth: 720, minHeight: 560, show: false,
    title: 'Beef Board Configurator', autoHideMenuBar: true,
    webPreferences: { session: ses, preload: path.join(__dirname, 'preload.cjs'), nodeIntegration: false, contextIsolation: true, sandbox: true } });

  let rendererRecoveryCount = 0;
  let startupShowTimer = setTimeout(() => {
    if (!window || window.isDestroyed() || window.isVisible()) return;
    startupLog('startup visibility fallback fired');
    activateMainWindow();
  }, 4000);

  const clearStartupShowTimer = () => {
    if (!startupShowTimer) return;
    clearTimeout(startupShowTimer);
    startupShowTimer = null;
  };

  window.once('ready-to-show', () => {
    startupLog('window ready-to-show');
    clearStartupShowTimer();
    activateMainWindow();
  });
  window.webContents.on('did-finish-load', () => {
    startupLog('renderer did-finish-load');
    clearStartupShowTimer();
    rendererRecoveryCount = 0;
    activateMainWindow();
  });
  window.webContents.on('did-fail-load', (_event, errorCode, errorDescription, validatedURL, isMainFrame) => {
    startupLog(`did-fail-load main=${isMainFrame} code=${errorCode} url=${validatedURL} error=${errorDescription}`);
  });
  window.webContents.on('render-process-gone', (_event, details) => {
    startupLog(`render-process-gone reason=${details.reason} exitCode=${details.exitCode}`);
    if (details.reason === 'clean-exit' || !window || window.isDestroyed()) return;
    if (rendererRecoveryCount >= 2) {
      try {
        dialog.showErrorBox(
          '表示プロセスの復旧に失敗しました',
          `アプリの表示プロセスが繰り返し終了しました。\n\n起動ログ: ${startupLogPath}`
        );
      } catch { /* best effort */ }
      return;
    }
    rendererRecoveryCount++;
    setTimeout(() => {
      if (!window || window.isDestroyed()) return;
      startupLog(`renderer recovery attempt ${rendererRecoveryCount}`);
      void loadUiWithRetry(ORIGIN + '/', 2).then(() => activateMainWindow()).catch(error => {
        startupLog(`renderer recovery failed: ${error?.stack || error}`);
      });
    }, 300);
  });
  window.on('unresponsive', () => {
    startupLog('window unresponsive');
    activateMainWindow();
  });
  window.on('responsive', () => startupLog('window responsive'));
  window.on('closed', () => {
    clearStartupShowTimer();
    window = undefined;
  });
  window.on('close', event => { if (flasher.busy) event.preventDefault(); });
  app.on('before-quit', event => { if (flasher.busy) event.preventDefault(); });
  window.removeMenu();
  for (const eventName of ['show', 'hide', 'minimize', 'restore']) {
    window.on(eventName, () => {
      if (window && !window.isDestroyed()) window.webContents.send('beef:window-visibility', window.isVisible() && !window.isMinimized());
    });
  }

  const external = url => { if (url.startsWith('https://github.com/') || url.startsWith('https://zadig.akeo.ie/')) void shell.openExternal(url); };
  window.webContents.setWindowOpenHandler(({ url }) => { external(url); return { action: 'deny' }; });
  window.webContents.on('will-navigate', (event, url) => { if (!trusted(url)) { event.preventDefault(); external(url); } });
  window.webContents.on('will-prevent-unload', () => {
    // Honor the firmware screen's close guard; never force-close a flashing session.
    void dialog.showMessageBox(window, { type: 'warning', message: '書き込み中です。完了するまでアプリを閉じないでください。' });
  });

  startupLog('loading UI');
  await loadUiWithRetry(ORIGIN + '/');
  startupLog('UI loaded');
  clearStartupShowTimer();
  activateMainWindow();

}
