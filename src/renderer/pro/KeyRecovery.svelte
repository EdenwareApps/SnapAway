<script>
  import { createEventDispatcher } from 'svelte';

  export let lang = {};

  const dispatch = createEventDispatcher();

  let opening = false;

  function t(key, fallback) {
    return lang[key] || fallback;
  }

  async function openAccount() {
    opening = true;
    try {
      if (window.api && typeof window.api.openAccountPortal === 'function') {
        await window.api.openAccountPortal();
      }
    } catch (error) {
      console.warn('[KeyRecovery] open account portal failed:', error);
    } finally {
      opening = false;
    }
  }
</script>

<div class="recovery-panel">
  <h3><i class="fas fa-key"></i> {t('LOST_KEY_TITLE', 'I lost my key')}</h3>
  <p class="hint">{t('LOST_KEY_HELP', 'Sign in to your Edenware account with the e-mail used at purchase to see the keys linked to it.')}</p>

  <div class="panel-actions">
    <button class="secondary-button" type="button" on:click={() => dispatch('back')}>
      {lang.BACK || 'Back'}
    </button>
    <button class="primary-button" type="button" on:click={openAccount} disabled={opening}>
      {#if opening}
        <i class="fas fa-spinner fa-spin"></i>
      {:else}
        <i class="fas fa-user"></i>
      {/if}
      {t('OPEN_MY_ACCOUNT', 'Open my account')}
    </button>
  </div>
</div>

<style>
  .recovery-panel { display: flex; flex-direction: column; gap: 10px; }
  .recovery-panel h3 { margin: 0; font-size: 15px; display: flex; align-items: center; gap: 8px; }
  .hint { margin: 0; font-size: 12px; opacity: 0.8; line-height: 1.45; }
  .panel-actions { display: flex; gap: 8px; margin-top: 4px; }
  .panel-actions button { flex: 1 1 auto; }
</style>
