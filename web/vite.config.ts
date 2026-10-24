import { defineConfig, type Plugin } from 'vite';
import { resolve } from 'node:path';

const SITE = (process.env.SITE_URL || '').replace(/\/$/, '');
const PAGES = ['/', '/how'];

// One site, two pages. __SITE_URL__ is filled from SITE_URL (canonical and og tags are dropped when it is not set);
// sitemap.xml and robots.txt are written with the build so they carry the same address.
const site: Plugin = {
  name: 'site',
  transformIndexHtml: (h) => (SITE ? h : h.replace(/<link rel="canonical"[^>]*>\n?/, '').replace(/<meta property="og:(image|url)"[^>]*>\n?/g, '').replace(/<meta name="twitter:image"[^>]*>\n?/, '')).replaceAll('__SITE_URL__', SITE),
  generateBundle() {
    this.emitFile({ type: 'asset', fileName: 'robots.txt', source: `User-agent: *\nAllow: /\n${SITE ? `Sitemap: ${SITE}/sitemap.xml\n` : ''}` });
    if (SITE) this.emitFile({ type: 'asset', fileName: 'sitemap.xml', source: `<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n${PAGES.map((p) => `  <url><loc>${SITE}${p === '/' ? '/' : p}</loc></url>`).join('\n')}\n</urlset>\n` });
  },
  // vercel's cleanUrls serve /how from how/index.html; vite's own servers need the same rewrite
  configureServer(s) { s.middlewares.use((req, _res, next) => { if (req.url === '/how' || req.url?.startsWith('/how?')) req.url = '/how/index.html'; next(); }); },
  configurePreviewServer(s) { s.middlewares.use((req, _res, next) => { if (req.url === '/how' || req.url?.startsWith('/how?')) req.url = '/how/index.html'; next(); }); },
};

export default defineConfig({
  plugins: [site],
  build: {
    target: 'es2022', cssCodeSplit: false, chunkSizeWarningLimit: 700,
    rollupOptions: { input: { main: resolve(__dirname, 'index.html'), how: resolve(__dirname, 'how/index.html') } },
  },
});
