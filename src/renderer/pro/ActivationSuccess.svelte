<script>
  import { createEventDispatcher } from 'svelte';

  export let lang = {};
  export let licenseKey = '';

  const dispatch = createEventDispatcher();

  let copyState = 'idle'; // 'idle' | 'copied' | 'failed'
  let receiptState = 'idle'; // 'idle' | 'loading' | 'ready' | 'saved' | 'unavailable'
  let receipt = null;
  let receiptError = '';

  function t(key, fallback) {
    return lang[key] || fallback;
  }

  async function copyKey() {
    try {
      await navigator.clipboard.writeText(licenseKey);
      copyState = 'copied';
      setTimeout(() => { copyState = 'idle'; }, 2500);
    } catch (error) {
      console.warn('[ActivationSuccess] clipboard write failed:', error);
      copyState = 'failed';
    }
  }

  function formatDate(value) {
    if (!value) return '—';
    const date = new Date(value);
    if (Number.isNaN(date.getTime())) return String(value);
    try {
      return date.toLocaleString();
    } catch {
      return date.toISOString();
    }
  }

  function formatAmount(payment) {
    if (!payment || payment.amount === null || payment.amount === undefined) return '—';
    const currency = payment.currency ? ` ${payment.currency}` : '';
    return `${payment.amount}${currency}`;
  }

  // The receipt is built only from what the server returns; nothing is invented
  // locally, so a missing record shows an honest "unavailable" state instead of
  // a made-up document.
  async function saveReceipt() {
    if (receiptState === 'loading') return;

    if (!receipt) {
      if (!window.api || typeof window.api.getPaymentReceipt !== 'function') {
        receiptError = t('RECEIPT_UNAVAILABLE', 'Could not load the receipt now. Try again in a moment.');
        receiptState = 'unavailable';
        return;
      }

      receiptState = 'loading';
      receiptError = '';

      try {
        const result = await window.api.getPaymentReceipt(licenseKey);
        if (result && result.success && result.payment) {
          receipt = result.payment;
        } else {
          receiptError = (result && result.message) || t('RECEIPT_UNAVAILABLE', 'Could not load the receipt now. Try again in a moment.');
          receiptState = 'unavailable';
          return;
        }
      } catch (error) {
        console.warn('[ActivationSuccess] receipt fetch failed:', error);
        receiptError = t('RECEIPT_UNAVAILABLE', 'Could not load the receipt now. Try again in a moment.');
        receiptState = 'unavailable';
        return;
      }
    }

    const lines = [
      `SnapAway Pro — ${t('RECEIPT_TITLE', 'Receipt')}`,
      '',
      `${t('RECEIPT_PRODUCT', 'Product')}: ${receipt.app && receipt.app.name ? receipt.app.name : 'SnapAway Pro'}`,
      `${t('YOUR_LICENSE_KEY', 'Your license key')}: ${licenseKey}`,
      `${t('RECEIPT_DATE', 'Date')}: ${formatDate(receipt.completed_at || receipt.created_at)}`,
      `${t('RECEIPT_AMOUNT', 'Amount')}: ${formatAmount(receipt)}`,
      `${t('RECEIPT_STATUS', 'Status')}: ${receipt.status || '—'}`,
      `Provider: ${receipt.provider || '—'}`,
      receipt.payment_id ? `Payment id: ${receipt.payment_id}` : ''
    ].filter(Boolean);

    try {
      const blob = new Blob([lines.join('\n')], { type: 'text/plain;charset=utf-8' });
      const url = URL.createObjectURL(blob);
      const link = document.createElement('a');
      link.href = url;
      link.download = `snapaway-receipt-${licenseKey}.txt`;
      document.body.appendChild(link);
      link.click();
      document.body.removeChild(link);
      setTimeout(() => URL.revokeObjectURL(url), 4000);
      receiptState = 'saved';
    } catch (error) {
      console.warn('[ActivationSuccess] receipt save failed:', error);
      receiptError = t('RECEIPT_UNAVAILABLE', 'Could not load the receipt now. Try again in a moment.');
      receiptState = 'unavailable';
    }
  }

  async function openAccount() {
    if (window.api && typeof window.api.openAccountPortal === 'function') {
      await window.api.openAccountPortal();
    }
  }
</script>

<div class="success-panel">
  <div class="success-head">
    <i class="fas fa-check-circle"></i>
    <h3>{t('PURCHASE_SUCCESS_TITLE', 'Purchase confirmed')}</h3>
  </div>

  <p class="license-activated">{lang.LICENSE_ACTIVATED || 'License activated successfully!'}</p>

  <div class="key-block">
    <label for="snapaway-license-key">{t('YOUR_LICENSE_KEY', 'Your license key')}</label>
    <div class="key-row">
      <input id="snapaway-license-key" class="key-value" type="text" readonly value={licenseKey} on:focus={(e) => e.target.select()} />
      <button class="copy-button" type="button" on:click={copyKey}>
        {#if copyState === 'copied'}
          <i class="fas fa-check"></i> {t('KEY_COPIED', 'Key copied')}
        {:else}
          <i class="fas fa-copy"></i> {t('COPY_KEY', 'Copy')}
        {/if}
      </button>
    </div>
    {#if copyState === 'failed'}
      <p class="hint">{t('KEY_COPY_FAILED', 'Could not copy automatically: select the key above and copy it.')}</p>
    {/if}
  </div>

  <p class="hint">{t('KEY_SAVE_HINT', 'Save this key: it is your proof of purchase and it was also sent to the e-mail used at checkout.')}</p>

  {#if receiptState === 'unavailable'}
    <div class="message error">{receiptError}</div>
  {:else if receiptState === 'saved'}
    <div class="message success">{t('RECEIPT_SAVED', 'Receipt saved.')}</div>
  {/if}

  <div class="panel-actions">
    <button class="secondary-button" type="button" on:click={saveReceipt} disabled={receiptState === 'loading'}>
      {#if receiptState === 'loading'}
        <i class="fas fa-spinner fa-spin"></i> {lang.ACTIVATING || 'Loading...'}
      {:else}
        <i class="fas fa-file-download"></i> {t('SAVE_RECEIPT', 'Save receipt')}
      {/if}
    </button>
    <button class="secondary-button" type="button" on:click={openAccount}>
      <i class="fas fa-user"></i> {t('OPEN_MY_ACCOUNT', 'Open my account')}
    </button>
    <button class="primary-button" type="button" on:click={() => dispatch('done')}>
      {t('CONTINUE', 'Continue')}
    </button>
  </div>
</div>

<style>
  .success-panel { display: flex; flex-direction: column; gap: 10px; }
  .success-head { display: flex; align-items: center; gap: 8px; }
  .success-head i { color: var(--success-color, #48bb78); font-size: 22px; }
  .success-head h3 { margin: 0; font-size: 16px; }
  .license-activated { margin: 0; font-size: 13px; opacity: 0.85; }
  .key-block { display: flex; flex-direction: column; gap: 6px; }
  .key-block label { font-size: 12px; text-transform: uppercase; letter-spacing: 0.04em; opacity: 0.7; }
  .key-row { display: flex; gap: 8px; }
  .key-value {
    flex: 1; min-width: 0; padding: 8px 10px; border-radius: 8px; font-family: monospace;
    background: var(--input-background, #1a202c); color: var(--text-color, #e2e8f0);
    border: 1px solid var(--border-color, #4a5568); font-size: 13px; user-select: all;
  }
  .copy-button {
    white-space: nowrap; padding: 8px 12px; border-radius: 8px; cursor: pointer; font-size: 12px;
    background: var(--secondary-color, #4a5568); color: #fff; border: none;
  }
  .hint { margin: 0; font-size: 12px; opacity: 0.75; line-height: 1.4; }
  .message { font-size: 12px; padding: 8px 10px; border-radius: 8px; }
  .message.error { background: rgba(245, 101, 101, 0.15); color: #feb2b2; }
  .message.success { background: rgba(72, 187, 120, 0.15); color: #9ae6b4; }
  .panel-actions { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 4px; }
  .panel-actions button { flex: 1 1 auto; }
</style>
