import { defineConfig } from 'vite';
export default defineConfig({
  plugins: [{ name: 'site-url', transformIndexHtml: (h: string) => h.replaceAll('__SITE_URL__', (process.env.SITE_URL || '').replace(/\/$/, '')) }],
  build: { target: 'es2022', cssCodeSplit: false, chunkSizeWarningLimit: 700, rollupOptions: { output: { manualChunks: (id) => (id.includes('node_modules/three') ? 'three' : undefined) } } },
});
