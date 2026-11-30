<script>
  import { createEventDispatcher } from 'svelte';

  export let lang = {};
  // Shape returned by the request-purchase IPC call: status, productId,
  // storeContextUserId, timestamp, extendedError...
  export let purchaseResult = null;

  const dispatch = createEventDispatcher();

  let recheckState = 'idle'; // 'idle' | 'checking' | 'ok' | 'failed'
  let recheckMessage = '';

  function t(key, fallback) {
    return lang[key] || fallback;
  }

  $: purchaseId = purchaseResult
    ? [purchaseResult.productId, purchaseResult.status, purchaseResult.timestamp]
        .filter((part) => part !== null && part !== undefined && part !== '')
        .join(' · ')
    : '';

  $: canShowRecheck = purchaseResult
    && (purchaseResult.status === 'NotPurchased' || purchaseResult.status === 'Error' || recheckState === 'failed');

  async function recheck() {
    if (recheckState === 'checking') return;

    if (!window.api || typeof window.api.recheckStoreEntitlement !== 'function') {
      recheckState = 'failed';
      recheckMessage = t('STORE_RECHECK_FAILED', 'The Store did not return the Pro entitlement on this device.');
      return;
    }

    recheckState = 'checking';
    recheckMessage = '';

    try {
      const result = await window.api.recheckStoreEntitlement();
      if (result && result.success && result.isPro) {
        recheckState = 'ok';
        recheckMessage = t('STORE_RECHECK_OK', 'Pro confirmed. Nothing else to do.');
      } else {
        recheckState = 'failed';
        recheckMessage = t('STORE_RECHECK_FAILED', 'The Store did not return the Pro entitlement on this device.');
        await openSupport(result);
      }
    } catch (error) {
      console.warn('[StorePurchaseSuccess] recheck failed:', error);
      recheckState = 'failed';
      recheckMessage = t('STORE_RECHECK_FAILED', 'The Store did not return the Pro entitlement on this device.');
    }
  }

  async function openSupport(diagnostic) {
    if (!window.api || typeof window.api.openStoreSupportMail !== 'function') return;
    try {
      await window.api.openStoreSupportMail({
        context: 'store-pro-not-activated',
        diagnostic: diagnostic || purchaseResult || null
      });
    } catch (error) {
      console.warn('[StorePurchaseSuccess] support mail failed:', error);
    }
  }
</script>

<div class="store-panel">
  <div class="store-head">
    <i class="fas fa-check-circle"></i>
    <h3>{t('STORE_SUCCESS_TITLE', 'Purchase confirmed in the Microsoft Store')}</h3>
  </div>

  <p class="store-body">{t('STORE_SUCCESS_BODY', 'Pro is active on this device. You do not need a key.')}</p>

  {#if purchaseId}
    <div class="purchase-id">
      <span>{t('STORE_PURCHASE_ID', 'Purchase id')}</span>
      <code>{purchaseId}</code>
    </div>
  {/if}

  <p class="hint">{t('STORE_DEVICE_LIMIT', 'Pro bought in the Store works with the Microsoft account and the device where it was bought.')}</p>

  {#if recheckMessage}
    <div class="message" class:success={recheckState === 'ok'} class:error={recheckState === 'failed'}>{recheckMessage}</div>
  {/if}

  <div class="panel-actions">
    {#if canShowRecheck}
      <button class="secondary-button" type="button" on:click={recheck} disabled={recheckState === 'checking'}>
        {#if recheckState === 'checking'}
          <i class="fas fa-spinner fa-spin"></i> {t('STORE_RECHECKING', 'Checking...')}
        {:else}
          <i class="fas fa-rotate-right"></i> {t('STORE_RECHECK_CTA', 'I already bought it in the Store and Pro did not activate')}
        {/if}
      </button>
    {/if}
    <button class="secondary-button" type="button" on:click={() => openSupport(purchaseResult)}>
      <i class="fas fa-envelope"></i> {t('CONTACT_SUPPORT', 'Contact support')}
    </button>
    <button class="primary-button" type="button" on:click={() => dispatch('done')}>
      {t('CONTINUE', 'Continue')}
    </button>
  </div>
</div>

<style>
  .store-panel { display: flex; flex-direction: column; gap: 10px; }
  .store-head { display: flex; align-items: center; gap: 8px; }
  .store-head i { color: var(--success-color, #48bb78); font-size: 22px; }
  .store-head h3 { margin: 0; font-size: 15px; line-height: 1.3; }
  .store-body { margin: 0; font-size: 13px; }
  .purchase-id { display: flex; flex-direction: column; gap: 3px; font-size: 12px; }
  .purchase-id span { text-transform: uppercase; letter-spacing: 0.04em; opacity: 0.7; }
  .purchase-id code { font-family: monospace; word-break: break-all; user-select: all; opacity: 0.9; }
  .hint { margin: 0; font-size: 12px; opacity: 0.75; line-height: 1.4; }
  .message { font-size: 12px; padding: 8px 10px; border-radius: 8px; }
  .message.error { background: rgba(245, 101, 101, 0.15); color: #feb2b2; }
  .message.success { background: rgba(72, 187, 120, 0.15); color: #9ae6b4; }
  .panel-actions { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 4px; }
  .panel-actions button { flex: 1 1 auto; }
</style>
