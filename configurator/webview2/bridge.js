if (window.top === window && location.origin === 'https://beefboard-configurator.local') {
  const native = window.chrome.webview;
  const pending = new Map();
  const devices = new Map();
  const topics = new Map();
  let sequence = 0;
  let discovery;

  function call(Method, values = {}, timeout = 5000) {
    return new Promise((resolve, reject) => {
      const Id = ++sequence;
      const timer = setTimeout(() => {
        pending.delete(Id);
        reject(new Error('アプリの応答がありません。'));
      }, timeout);
      pending.set(Id, { resolve, reject, timer });
      native.postMessage({ Id, Method, ...values });
    });
  }

  native.addEventListener('message', ({ data }) => {
    if (data.topic === 'input') {
      devices.get(data.device)?.receive(data.data);
      return;
    }
    if (data.topic) {
      for (const listener of topics.get(data.topic) ?? []) listener(data.value);
      return;
    }
    const entry = pending.get(data.id);
    if (!entry) return;
    clearTimeout(entry.timer);
    pending.delete(data.id);
    if (data.error) entry.reject(new Error(data.error));
    else entry.resolve(data.result);
  });

  function subscribe(topic, callback) {
    const group = topics.get(topic) ?? new Set();
    group.add(callback);
    topics.set(topic, group);
    return () => group.delete(callback);
  }

  const bytes = encoded => Uint8Array.from(atob(encoded), value => value.charCodeAt(0));

  class Board extends EventTarget {
    constructor(info) {
      super();
      this.id = info.id;
      this.vendorId = info.vendorId;
      this.productId = info.productId;
      this.productName = info.productName;
      this.serialNumber = info.serialNumber;
      this.opened = false;
      this.connected = true;
      this.hasInput = info.inputLength > 0;
      this.collections = [{
        usagePage: info.usagePage,
        usage: info.usage,
        featureReports: Object.entries(info.features).map(([id, size]) => ({
          reportId: Number(id), items: [{ reportSize: 8, reportCount: size }]
        }))
      }];
    }

    async open() {
      if (this.opened) return;
      if (this.opening) return this.opening;
      if (!this.connected) throw new Error('基板が接続されていません。');
      this.opening = call('open', { Device: this.id }).then(() => {
        if (!this.connected) throw new Error('基板が切断されました。');
        this.opened = true;
        if (this.hasInput) void call('listen', { Device: this.id }, 0x7fffffff).catch(() => {});
      }).finally(() => { this.opening = undefined; });
      return this.opening;
    }

    async close() {
      if (!this.opened) return;
      this.opened = false;
      if (this.connected) await call('close', { Device: this.id });
    }

    async receiveFeatureReport(reportId) {
      const value = bytes(await call('read', { Device: this.id, Report: reportId }));
      return new DataView(value.buffer);
    }

    async sendFeatureReport(reportId, data) {
      const value = ArrayBuffer.isView(data)
        ? new Uint8Array(data.buffer, data.byteOffset, data.byteLength)
        : new Uint8Array(data);
      await call('write', { Device: this.id, Report: reportId, Data: btoa(String.fromCharCode(...value)) });
    }

    receive(encoded) {
      if (!this.opened) return;
      const value = bytes(encoded);
      const event = new Event('inputreport');
      Object.defineProperties(event, {
        device: { value: this },
        reportId: { value: value[0] },
        data: { value: new DataView(value.buffer, 1) }
      });
      this.dispatchEvent(event);
    }
  }

  const hid = new EventTarget();
  function dispatchDevice(type, device) {
    const event = new Event(type);
    Object.defineProperty(event, 'device', { value: device });
    hid.dispatchEvent(event);
  }

  hid.getDevices = () => {
    if (!discovery) discovery = call('devices').then(list => {
      const ids = new Set(list.map(info => info.id));
      for (const [id, board] of devices) {
        if (ids.has(id)) continue;
        devices.delete(id);
        board.connected = board.opened = false;
        queueMicrotask(() => dispatchDevice('disconnect', board));
      }
      for (const info of list) {
        if (devices.has(info.id)) continue;
        const board = new Board(info);
        devices.set(info.id, board);
        queueMicrotask(() => dispatchDevice('connect', board));
      }
      return [...devices.values()];
    }).finally(() => { discovery = null; });
    return discovery;
  };
  hid.requestDevice = async ({ filters }) => (await hid.getDevices()).filter(device =>
    filters.some(filter => ['vendorId', 'productId'].every(key => filter[key] === undefined || filter[key] === device[key])
      && device.collections.some(collection => ['usagePage', 'usage'].every(key => filter[key] === undefined || filter[key] === collection[key]))));
  Object.defineProperty(navigator, 'hid', { value: hid });
  setInterval(() => { void hid.getDevices().catch(() => {}); }, 350);

  const update = (() => {
    const module = { exports: {} };
    /*__UPDATE_CHECK__*/
    return module.exports;
  })();
  const fetchRelease = async url => {
    const content = await call('fetchRelease', { Url: url }, 21000);
    return { ok: true, json: async () => JSON.parse(content) };
  };
  const version = '__APP_VERSION__';

  window.beefNative = {
    getVersion: async () => update.formatReleaseVersion(version),
    getWindowVisibility: () => call('visible'),
    onWindowVisibility: callback => subscribe('visibility', callback),
    selectFirmware: () => call('select', {}, 0x7fffffff),
    flashFirmware: port => call('flash', { Port: port }, 140000),
    restartDfu: port => call('restart', { Port: port }, 72000),
    usbLocation: () => call('usbLocation', {}, 10000),
    authorizeUsbMode: async () => (await hid.requestDevice({ filters: [{ usagePage: 0xffeb, usage: 2 }] })).length,
    authorizeHidIdentity: async identity => (await hid.requestDevice({ filters: [{ ...identity, usagePage: 0xffeb, usage: 1 }] })).length,
    onLog: callback => subscribe('log', callback),
    checkForUpdates: async () => update.checkForUpdate(fetchRelease, version).catch(() => null),
    checkForFirmwareUpdates: async (board, current) => update.checkForFirmwareUpdate(fetchRelease, board, current).catch(() => null),
    openUpdate: Url => call('release', { Url })
  };
}
