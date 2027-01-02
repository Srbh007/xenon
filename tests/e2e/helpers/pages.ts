// Purpose: the EG pages of docs/architecture.md section 5.1 and the names their main controls are
// found by (docs/design.md section 4). The page lanes are built in parallel with these specs, so a
// changed label is fixed here, in one place.
export const EG_PAGES = [
  'chrome://eg-profiles',
  'chrome://eg-memory',
  'chrome://eg-shields',
  'chrome://eg-welcome',
  'chrome://eg-account',
  'chrome://settings/eg',
] as const;

export const pageName = (url: string): string => url.replace('chrome://', '').replace('/', '-');

export const NAMES = {
  welcomeImport: /import from chrome/i,
  accent: /accent/i,
  mode: /light, dark|colou?r mode|^mode$|^theme$/i,
  email: /e-?mail/i,
  passphrase: /^passphrase/i,
  confirmPassphrase: /(confirm|repeat).*passphrase/i,
  invite: /invite/i,
  createAccount: /create account|sign up/i,
  login: /^log ?in$/i,
};
