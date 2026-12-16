// Vite = the tool that runs the React app while developing (npm run dev)
// and builds it into plain HTML/JS/CSS files (npm run build -> dist/).
import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

export default defineConfig({
  plugins: [react()],
  server: {
    // While developing, send /api/... requests to the Python server on port 8000.
    proxy: { "/api": "http://localhost:8000" },
  },
});
