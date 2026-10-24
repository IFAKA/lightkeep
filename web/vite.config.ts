import { defineConfig } from 'vite';
export default defineConfig({
  plugins: [{ name: 'site-url', transformIndexHtml: (h: string) => (process.env.SITE_URL ? h : h.replace(/<link rel="canonical"[^>]*>\n?/, '')).replaceAll('__SITE_URL__', (process.env.SITE_URL || '').replace(/\/$/, '')) }],
  build: { target: 'es2022', cssCodeSplit: false, chunkSizeWarningLimit: 700 },
});
