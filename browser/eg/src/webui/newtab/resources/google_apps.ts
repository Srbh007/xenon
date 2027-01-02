// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The apps grid of the Xenon bar on chrome://eg-newtab (R1, B6-D9): the same
// Google apps Chrome's bar offers. Icons come from the local favicon database
// only (gap check A8): no Google logos are shipped and no network is used.

export interface GoogleApp {
  id: string;
  name: string;
  url: string;
  letter: string;
}

export const GOOGLE_APPS: GoogleApp[] = [
  {
    id: 'gmail',
    name: 'Gmail',
    url: 'https://mail.google.com/mail/',
    letter: 'G',
  },
  {
    id: 'drive',
    name: 'Drive',
    url: 'https://drive.google.com/',
    letter: 'D',
  },
  {
    id: 'youtube',
    name: 'YouTube',
    url: 'https://www.youtube.com/',
    letter: 'Y',
  },
  {
    id: 'maps',
    name: 'Maps',
    url: 'https://maps.google.com/',
    letter: 'M',
  },
  {
    id: 'calendar',
    name: 'Calendar',
    url: 'https://calendar.google.com/',
    letter: 'C',
  },
  {
    id: 'photos',
    name: 'Photos',
    url: 'https://photos.google.com/',
    letter: 'P',
  },
  {
    id: 'meet',
    name: 'Meet',
    url: 'https://meet.google.com/',
    letter: 'M',
  },
  {
    id: 'docs',
    name: 'Docs',
    url: 'https://docs.google.com/document/',
    letter: 'D',
  },
  {
    id: 'sheets',
    name: 'Sheets',
    url: 'https://docs.google.com/spreadsheets/',
    letter: 'S',
  },
  {
    id: 'slides',
    name: 'Slides',
    url: 'https://docs.google.com/presentation/',
    letter: 'S',
  },
  {
    id: 'translate',
    name: 'Translate',
    url: 'https://translate.google.com/',
    letter: 'T',
  },
  {
    id: 'news',
    name: 'News',
    url: 'https://news.google.com/',
    letter: 'N',
  },
];

// chrome://favicon2 (chrome::FaviconUrlFormat::kFavicon2, parsed by
// components/favicon_base/favicon_url_parser.cc in 159):
// allowGoogleServerFallback=0 keeps it local; fallbackToHost=1 matches any
// visited page on the app's host; forceEmptyDefaultFavicon=1 returns no bytes
// (the <img> fails) instead of the globe icon, so the letter tile shows.
export function getAppIconUrl(app: GoogleApp): string {
  return 'chrome://favicon2/?size=32&scaleFactor=2x&pageUrl=' +
      encodeURIComponent(app.url) +
      '&allowGoogleServerFallback=0&fallbackToHost=1' +
      '&forceEmptyDefaultFavicon=1';
}
