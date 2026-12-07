// Garante que nenhuma string traduzida caia silenciosamente no fallback do inglês
// (src/language/language.js faz merge de texts.en com o idioma escolhido).
//
// Run: npm run test:languages   (ou: node scripts/test-languages.js)
const assert = require('assert')
const path = require('path')
const texts = require('../src/language/texts.json')

let passed = 0
let failed = 0

function check(name, condition, detail) {
  if (condition) {
    passed += 1
    console.log(`PASS  ${name}`)
    return
  }
  failed += 1
  console.log(`FAIL  ${name}${detail ? ` — ${detail}` : ''}`)
}

const en = texts.en
const pt = texts.pt
const languages = Object.keys(texts)
const requiredKeys = [...new Set([...Object.keys(en), ...Object.keys(pt || {})])]

check('existe o idioma base "en"', !!en)
check('existe o idioma base "pt"', !!pt)

for (const lang of languages) {
  if (lang === 'en') continue

  const dict = texts[lang]
  const missing = requiredKeys.filter((key) => !(key in dict))
  check(`${lang}: ${requiredKeys.length} chaves`, missing.length === 0, `faltam ${missing.slice(0, 5).join(', ')}`)

  const empty = requiredKeys.filter((key) => key in dict && !String(dict[key]).trim())
  check(`${lang}: nenhum valor vazio`, empty.length === 0, empty.slice(0, 5).join(', '))

  // {0} / {1} são trocados por String.replace no main; se a tradução perder o
  // marcador a mensagem sai sem o nome do recurso.
  const placeholderBreaks = requiredKeys.filter((key) => {
    if (!(key in dict)) return false
    const count = (s) => (String(s).match(/\{\d+\}/g) || []).length
    const source = lang === 'pt' ? pt : en
    return count(source[key] || '') !== count(dict[key])
  })
  check(`${lang}: marcadores {n} preservados`, placeholderBreaks.length === 0, placeholderBreaks.slice(0, 5).join(', '))
}

// As ofertas de Lifetime Unlock e o pedido de avaliação aparecem no momento
// em que o usuário decide comprar; não podem ficar vazios.
for (const key of ['PRO_UPSELL_TITLE', 'PRO_UPSELL_CTA', 'PRO_UPSELL_DISMISS', 'REVIEW_TITLE', 'REVIEW_RATE_NOW']) {
  for (const lang of languages) {
    check(`${lang}: ${key} presente`, !!texts[lang][key])
  }
}

// Lifetime Unlock is the product name and must remain consistent in every locale.
const lifetimeUnlockKeys = [
  'ENTER_LICENSE_KEY', 'LIFETIME_LICENSE', 'LIFETIME_UNLOCK', 'PRO_BENEFITS', 'PRO_FEATURES',
  'REACHED_LIMIT_MESSAGE', 'UPGRADE_FOR_UNLIMITED', 'UPGRADE_PRO', 'AUDIO_CONTROL_PRO',
  'COMPLEX_SHORTCUTS', 'CONFIRM_DEACTIVATE_LICENSE', 'HIGH_PRIORITY_PRO',
  'PASSWORD_PROTECTION_PRO', 'PRO_FEATURE', 'PRO_REQUIRED', 'PRO_ACTIVE', 'PRO_UPSELL_TITLE',
  'PRO_FEATURE_SPECIFIC_MESSAGE', 'TRAY_GUIDE_SNAPAWAY_NOTE'
]
for (const key of lifetimeUnlockKeys) {
  for (const lang of languages) {
    check(`${lang}: ${key} usa Lifetime Unlock`, String(texts[lang][key] || '').includes('Lifetime Unlock'))
  }
}

const hindiAppsUsed = String(texts.hi?.APPS_USED_MESSAGE || '')
check(
  'hi: APPS_USED_MESSAGE mantém a ordem de {0} e {1}',
  hindiAppsUsed.indexOf('{1}') >= 0 && hindiAppsUsed.indexOf('{0}') > hindiAppsUsed.indexOf('{1}')
)

console.log(`\n${passed} passed, ${failed} failed`)
assert.strictEqual(failed, 0)
