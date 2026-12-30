// The languages a website can be offered in, and what each calls itself.
export const LANGUAGES = ['ar', 'bg', 'bs', 'ca', 'cs', 'da', 'de', 'el', 'en', 'es', 'et', 'eu', 'fa', 'fi', 'fr', 'ga', 'gl', 'he', 'hi', 'hr', 'hu', 'id', 'is', 'it', 'ja', 'ko', 'lb', 'lt', 'lv', 'mt', 'nb', 'nl', 'pl', 'pt', 'pt_BR', 'ro', 'ru', 'sk', 'sl', 'sq', 'sr', 'sv', 'th', 'tr', 'uk', 'ur', 'vi', 'zh_CN', 'zh_TW']

// "pt_BR" as browsers write it, "pt-BR".
export const tagOf = (code) => code.replace('_', '-')

// "Français", "Deutsch": the name a reader of it looks for. The code itself where the browser knows none.
export function languageNamed(code) {
  const tag = tagOf(code)
  const name = new Intl.DisplayNames([tag], { type: 'language', fallback: 'none' }).of(tag) || code
  return name.charAt(0).toLocaleUpperCase(tag) + name.slice(1)
}
