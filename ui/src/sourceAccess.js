// Source metadata is descriptive. A website login alone is not proof of a paid account.
export function webLogin(source) {
  const raw = source?.account?.loginUrl || source?.auth?.loginUrl || source?.account?.login_url || source?.auth?.login_url || source?.loginUrl || source?.login_url
  if (typeof raw !== 'string' || !/^https:\/\//i.test(raw) || raw.length > 2048) return ''
  try {
    const url = new URL(raw)
    if (url.username || url.password || /[\s\\]/.test(raw)) return ''
    return url.href
  } catch { return '' }
}
export function manualAuth(source) {
  return !!source?.auth?.type && source.auth.type !== 'none' && Array.isArray(source.auth.fields) && source.auth.fields.some(field => field?.key)
}
export function loginHint(s) {
  if (s.hasAuthSaved) return '已授权'
  if (s.account?.device) return s.account.loginRequired ? '需要登录' : '可扫码登录'
  if (manualAuth(s)) return '需配置凭证'
  if (webLogin(s)) return s.account?.loginRequired ? '需官网登录' : '官网登录'
  return s.account?.loginRequired ? '需要登录' : ''
}
export function daily(value) {
  return Number.isSafeInteger(value) && value >= 0 && value <= 999999 ? value : null
}

