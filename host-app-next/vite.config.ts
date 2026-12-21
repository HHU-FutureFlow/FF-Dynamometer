import { defineConfig } from 'vite';

export default defineConfig({
  clearScreen: false,
  base: './',
  build: {
    target: 'es2022',
    outDir: 'dist',
    emptyOutDir: true,
    minify: 'esbuild',
    assetsInlineLimit: 8192,
  },
  server: {
    port: 1420,
    strictPort: true,
  },
});
