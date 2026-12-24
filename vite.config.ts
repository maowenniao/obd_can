import fs from 'node:fs';
import path from 'node:path';
import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import tailwindcss from '@tailwindcss/vite';

function readFirmwareBaseVersion(): string {
  try {
    const v = fs.readFileSync(path.resolve(__dirname, 'firmware/version.txt'), 'utf-8').trim();
    if (v) return v.replace(/^[vV]/, '');
  } catch {
    // Fallback below if firmware/version.txt is absent
  }
  return '1.1.0';
}

export default defineConfig({
  plugins: [react(), tailwindcss()],
  define: {
    __SIM_FW_VERSION__: JSON.stringify(readFirmwareBaseVersion()),
  },
  server: {
    host: '0.0.0.0',
    port: 3000,
    allowedHosts: true,
  },
});
