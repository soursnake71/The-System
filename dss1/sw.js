// Omega DSS-1: works offline once loaded
const C = 'omega-dss1-1';
const FILES = ['./', 'index.html', 'app.js', 'layout.js', 'loupe.js', 'help.js', 'worklet.js', 'dss1.wasm', 'faceplate.jpg', 'presets/OMEGA.img', 'manifest.webmanifest', 'icon-192.png'];
self.addEventListener('install', e => e.waitUntil(caches.open(C).then(c => c.addAll(FILES)).then(() => self.skipWaiting())));
self.addEventListener('activate', e => e.waitUntil(caches.keys().then(k => Promise.all(k.filter(x => x !== C).map(x => caches.delete(x)))).then(() => self.clients.claim())));
self.addEventListener('fetch', e => e.respondWith(fetch(e.request).then(r => { const c = r.clone(); caches.open(C).then(x => x.put(e.request, c)); return r; }).catch(() => caches.match(e.request))));
