# Zeal-Engine Documentation

Official **Manual** and **C++ Scripting API Reference** for **Zeal-Engine v1.3** (`Runtime API v8`), available in **English** and **Spanish**.

**Online:** https://explosivo30.github.io/Zeal-Engine/ ([Manual EN](https://explosivo30.github.io/Zeal-Engine/#/en/manual/overview) · [Manual ES](https://explosivo30.github.io/Zeal-Engine/#/es/manual/overview) · [Scripting API](https://explosivo30.github.io/Zeal-Engine/#/en/api/index))

This folder is a zero-build static web application (`index.html`, `assets/`, `content/`). All paths are relative and require no bundler or external CDN.

## Viewing Offline (Local Preview)

> **Why double-clicking `index.html` does not work:** Modern browsers (Chrome, Edge, Firefox) block `fetch()` requests over the `file://` protocol due to CORS security policies, so the Markdown pages (`content/**/*.md`) and search index cannot load if you open `docs/index.html` directly from your file explorer. Serve the folder over local HTTP instead:

### Windows (No Node.js or Python Required)

Windows includes PowerShell out of the box, so you do **not** need to install Node.js, Python, or any extra tools. From the repository root, run:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/ServeDocs.ps1
```

This starts a local HTTP server and opens the documentation in your browser at `http://localhost:8080/` (pass `-Port 8081` to use a different port, or `-NoBrowser` to skip auto-opening).

### Linux / macOS

From the `docs/` directory (or repository root with `-d docs`):

```bash
python3 -m http.server 8080 --directory docs
```

Then open `http://localhost:8080/` in your browser.

## Publishing Online

- **GitHub Pages:** `.github/workflows/docs.yml` automatically deploys `docs/` when changes are pushed to `main` (enable **Settings → Pages → Source: GitHub Actions** in GitHub).
- **Any Static Hosting:** Upload the contents of `docs/` directly to Netlify, Cloudflare Pages, Vercel, Amazon S3, or any standard web server (Apache/Nginx/cPanel).

## Editing & Updating the Search Index

1. Add or edit Markdown pages under `docs/content/en/` and `docs/content/es/`.
2. If you add a new page, register it in `docs/assets/manifest.json`.
3. Regenerate the client-side search index (`docs/assets/search-index.json`):

```powershell
powershell -ExecutionPolicy Bypass -File scripts/BuildDocsIndex.ps1
```
