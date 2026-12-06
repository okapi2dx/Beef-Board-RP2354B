<script lang="ts">
  import { onMount, onDestroy } from 'svelte';
  import { Button } from '$lib/components/ui/button';
  import * as Dialog from '$lib/components/ui/alert-dialog';
  import { tr } from '$lib/types/locale.svelte';
  import { usbLocation, discoverUsbMode, setUsbMode, waitForUsbMode, type UsbMode, type UsbModeStatus } from '$lib/types/usb-mode';
  let { currentMode = $bindable<UsbMode | null>(null), switching = $bindable(false), onBeforeSwitch, onBeefboardReady }:
    { currentMode?: UsbMode | null; switching?: boolean; onBeforeSwitch?: () => Promise<void>; onBeefboardReady?: (device: HIDDevice) => Promise<void> } = $props();
  let device = $state<HIDDevice | null>(null);
  let info = $state<UsbModeStatus | null>(null);
  let selected = $state('0');
  let open = $state(false);

  let scanning = $state(false);
  let checked = $state(false);
  let message = $state('');
  let alive = true;
  let nextGrant = 0;
  const abort = new AbortController();
  const label = (mode: UsbMode) => mode === 1 ? 'DXOLLER' : 'Beefboard';
  async function refresh(permission = false) {
    if (!alive || switching || scanning) return;
    scanning = true;
    try {
      const allow = permission || (!!window.beefNative?.authorizeUsbMode && Date.now() >= nextGrant);
      if (allow) nextGrant = Date.now() + 5000;
      const found = await discoverUsbMode(allow);
      if (!alive) { if (found?.device.opened) await found.device.close().catch(() => {}); return; }
      if (device && device !== found?.device && device.opened) await device.close().catch(() => {});
      device = found?.device ?? null; info = found?.info ?? null; currentMode = info?.current ?? null;
      if ((!open || !checked) && info) selected = String(info.current);
      if (info?.status === 2) message = tr('起動モードの保存に失敗しました。再試行してください。', 'Saving the boot mode failed. Please retry.');
    } catch (error) {
      if (alive) { info = null; currentMode = null; if (open) message = String(error); }
    } finally { if (alive) { scanning = false; checked = true; } }
  }
  function opened(next: boolean) {
    if (!next) return;
    message = ''; selected = String(info?.current ?? 0);
    if (!info) void refresh(true).then(() => { if (alive && open && info) selected = String(info.current); });
  }
  async function apply() {
    if (!device || !info || switching) return;
    const target = Number(selected) as UsbMode;
    const old = device;
    switching = true; message = tr('切り替えています…', 'Switching…');
    try {
      const location = await usbLocation(old);
      if (!alive) return;
      if (target !== info.current) await onBeforeSwitch?.();
      await setUsbMode(old, target);
      const found = await waitForUsbMode(target, location, abort.signal);
      if (!alive) return;
      if (old !== found.device && old.opened) await old.close().catch(() => {});
      device = found.device; info = found.info; currentMode = info.current;
      if (target === 0) await onBeefboardReady?.(found.device);
      if (alive) { message = ''; open = false; }
    } catch (error) {
      if (alive) message = String(error);
    } finally { if (alive) switching = false; }
  }
  onMount(() => {
    void refresh(!!window.beefNative?.authorizeUsbMode);
    const timer = setInterval(() => { if (!open) void refresh(); }, 1000);
    const changed = () => { if (!switching) void refresh(!!window.beefNative?.authorizeUsbMode); };
    navigator.hid.addEventListener('connect', changed);
    navigator.hid.addEventListener('disconnect', changed);
    return () => { clearInterval(timer); navigator.hid.removeEventListener('connect', changed); navigator.hid.removeEventListener('disconnect', changed); };
  });
  onDestroy(() => { alive = false; abort.abort(); if (device?.opened) void device.close().catch(() => {}); });
</script>

<Dialog.Root bind:open onOpenChange={opened}>
<div class="usb-mode-row" aria-label={tr('USBモード', 'USB mode')}>
  <div class="mode-value"><span>{tr('USBモード', 'USB mode')}</span><strong>{info ? label(info.current) : '—'}</strong></div>
  <Dialog.Trigger>{#snippet child({ props })}<Button {...props} variant="outline" size="sm" class="mode-trigger" disabled={switching}>{tr('切替', 'Switch')}</Button>{/snippet}</Dialog.Trigger>
</div>
  <Dialog.Content class="sm:max-w-[420px]" onEscapeKeydown={(event) => { if (switching) event.preventDefault(); }}>
    <Dialog.Header>
      <Dialog.Title>{tr('USBモード切替', 'USB mode switch')}</Dialog.Title>
      <Dialog.Description>{tr('選択したモードは次回接続にも引き継がれます。各モードの設定は独立しています。DXOLLERモードの設定は、DXOLLER Options V4.9から行ってください。', 'Your choice persists after reconnecting USB. Each mode keeps its own settings. Configure DXOLLER mode in DXOLLER Options V4.9.')}</Dialog.Description>
    </Dialog.Header>
    {#if info}
      <div class="text-sm">{tr('現在のモード', 'Current mode')}: <strong>{label(info.current)}</strong></div>
      <div class="mode-field">
        <label for="usb-personality">{tr('切替先', 'Switch to')}</label>
        <select id="usb-personality" class="rounded border bg-background p-2" bind:value={selected} disabled={switching}>
          <option value="0">Beefboard</option><option value="1">DXOLLER</option>
        </select>
      </div>
      <p class="text-xs text-muted-foreground">{tr('切替前にゲームとDXOLLERを閉じてください。', 'Close games and DXOLLER before switching.')}</p>
    {:else}
      <p class="text-sm">{!checked && scanning ? tr('Beefboardを確認しています…', 'Looking for Beefboard…') : tr('USBモードを確認できません。基板の接続と、USBモード切替に対応したファームウェアが書き込まれていることを確認してください。', 'Unable to check the USB mode. Check the board connection and ensure it has firmware that supports USB mode switching.')}</p>
    {/if}
    {#if message}<p class="text-sm" role="status">{message}</p>{/if}
    <Dialog.Footer>
      <Dialog.Cancel disabled={switching}>{tr('キャンセル', 'Cancel')}</Dialog.Cancel>
      <Button onclick={apply} disabled={!info || switching || scanning}>{switching ? tr('再接続中…', 'Reconnecting…') : tr('切り替える', 'Switch mode')}</Button>
    </Dialog.Footer>
  </Dialog.Content>
</Dialog.Root>

<style>
  .usb-mode-row { display:flex;align-items:center;justify-content:space-between;gap:16px;min-width:0;padding:16px 18px;border:1px solid var(--border);border-radius:8px;background:var(--card); }
  .mode-value { display:flex;flex-direction:column;gap:7px;min-width:0; }
  .mode-value span { color:var(--muted-foreground);font-size:12px; }
  .mode-value strong { font-size:14px;font-weight:700; }
  .usb-mode-row :global(.mode-trigger) { padding:0 16px;font-size:13px; }
  .mode-field { display:grid;grid-template-columns:64px minmax(0,1fr);align-items:center;gap:12px;font-size:14px; }
</style>
