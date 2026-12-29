/* Zeal Engine Static Documentation Viewer — Zero-Build Portable SPA */
(function () {
  "use strict";

  const UI_STRINGS = {
    en: {
      manual: "Manual",
      api: "Scripting API",
      searchPlaceholder: "Search manual and scripting API...",
      searchTrigger: "Search docs...",
      all: "All",
      onThisPage: "On this page",
      previous: "Previous",
      next: "Next",
      copy: "Copy",
      copied: "Copied",
      noResults: "No matching documentation pages found.",
      searchHint: "Navigate with ↑ ↓ · Open with Enter · Close with Esc",
      loading: "Loading documentation...",
      notFoundTitle: "Page not found",
      notFoundBody: "The requested documentation page does not exist.",
      serverErrorTitle: "Unable to load documentation",
      serverErrorBody: "Could not reach the documentation server. If you are previewing locally, make sure scripts/ServeDocs.ps1 is running.",
      backToOverview: "Go to Manual Overview",
      sourceOnGithub: "View source on GitHub",
      note: "Note",
      tip: "Tip",
      important: "Important",
      warning: "Warning"
    },
    es: {
      manual: "Manual",
      api: "Scripting API",
      searchPlaceholder: "Buscar en el manual y la Scripting API...",
      searchTrigger: "Buscar...",
      all: "Todo",
      onThisPage: "En esta página",
      previous: "Anterior",
      next: "Siguiente",
      copy: "Copiar",
      copied: "Copiado",
      noResults: "No se encontraron páginas que coincidan con tu búsqueda.",
      searchHint: "Navega con ↑ ↓ · Abre con Enter · Cierra con Esc",
      loading: "Cargando documentación...",
      notFoundTitle: "Página no encontrada",
      notFoundBody: "La página solicitada no existe.",
      serverErrorTitle: "No se pudo conectar con el servidor",
      serverErrorBody: "No se ha podido cargar el archivo Markdown. Si estás previsualizando en local, asegúrate de que scripts/ServeDocs.ps1 esté ejecutándose.",
      backToOverview: "Ir al inicio del Manual",
      sourceOnGithub: "Ver código en GitHub",
      note: "Nota",
      tip: "Consejo",
      important: "Importante",
      warning: "Advertencia"
    }
  };

  const state = {
    manifest: null,
    searchIndex: null,
    lang: "en",
    section: "manual",
    slug: "overview",
    searchScope: "all",
    searchSelectedIdx: 0,
    searchMatches: [],
    cache: new Map(),
    svgCache: new Map(),
    observer: null
  };

  const el = {
    brandLink: document.getElementById("brand-link"),
    tabManual: document.getElementById("tab-manual"),
    tabApi: document.getElementById("tab-api"),
    mobileTabManual: document.getElementById("mobile-tab-manual"),
    mobileTabApi: document.getElementById("mobile-tab-api"),
    langEn: document.getElementById("lang-en"),
    langEs: document.getElementById("lang-es"),
    themeToggle: document.getElementById("theme-toggle"),
    mobileMenuBtn: document.getElementById("mobile-menu-btn"),
    sidebar: document.getElementById("sidebar"),
    sidebarNav: document.getElementById("sidebar-nav"),
    sidebarBackdrop: document.getElementById("sidebar-backdrop"),
    breadcrumbs: document.getElementById("breadcrumbs"),
    article: document.getElementById("article"),
    pager: document.getElementById("pager"),
    tocTitle: document.getElementById("toc-title"),
    tocList: document.getElementById("toc-list"),
    editSourceLink: document.getElementById("edit-source-link"),
    searchTrigger: document.getElementById("search-trigger"),
    searchTriggerLabel: document.getElementById("search-trigger-label"),
    searchModal: document.getElementById("search-modal"),
    searchBackdrop: document.getElementById("search-backdrop"),
    searchInput: document.getElementById("search-input"),
    searchClose: document.getElementById("search-close"),
    searchResults: document.getElementById("search-results"),
    searchHint: document.getElementById("search-hint"),
    filterAll: document.getElementById("filter-all"),
    filterManual: document.getElementById("filter-manual"),
    filterApi: document.getElementById("filter-api")
  };

  function t(key) {
    return (UI_STRINGS[state.lang] && UI_STRINGS[state.lang][key]) || UI_STRINGS.en[key] || key;
  }

  function escapeHtml(str) {
    return str
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;");
  }

  function slugify(text) {
    return text
      .toLowerCase()
      .normalize("NFD")
      .replace(/[\u0300-\u036f]/g, "")
      .replace(/<[^>]+>/g, "")
      .replace(/[^a-z0-9\s_-]/g, "")
      .trim()
      .replace(/[\s_]+/g, "-");
  }

  /* Theme Handling */

  function initTheme() {
    const saved = localStorage.getItem("zeal-docs-theme");
    const theme = saved === "light" || saved === "dark" ? saved : "dark";
    document.documentElement.setAttribute("data-theme", theme);
  }

  function toggleTheme() {
    const current = document.documentElement.getAttribute("data-theme") || "dark";
    const next = current === "dark" ? "light" : "dark";
    document.documentElement.setAttribute("data-theme", next);
    localStorage.setItem("zeal-docs-theme", next);
  }

  /* Syntax Highlighter (C++, GLSL, JSON, PowerShell, Bash, CMake) */

  function highlightCode(code, lang) {
    const normalized = (lang || "").toLowerCase();
    const isCppLike = ["cpp", "c++", "c", "h", "hpp", "glsl", "hlsl"].includes(normalized);
    const isJson = normalized === "json";
    const isShell = ["bash", "sh", "powershell", "ps1", "cmake"].includes(normalized);

    const cppKeywords = new Set([
      "alignas", "auto", "bool", "break", "case", "catch", "char", "class", "const", "constexpr",
      "continue", "default", "delete", "do", "double", "else", "enum", "explicit", "extern",
      "false", "final", "float", "for", "friend", "if", "inline", "int", "long", "mutable",
      "namespace", "new", "noexcept", "nullptr", "operator", "override", "private", "protected",
      "public", "return", "short", "signed", "sizeof", "static", "static_cast", "dynamic_cast",
      "struct", "switch", "template", "this", "throw", "true", "try", "typename", "unsigned",
      "using", "virtual", "void", "while", "in", "out", "inout", "uniform", "layout", "buffer",
      "shared", "discard", "flat"
    ]);

    const cppTypes = new Set([
      "Component", "ScriptGameObject", "ScriptTransform", "FieldVisual", "GameObjectReference",
      "AssetReference", "AssetRefKind", "Color", "Vector2", "Vector3", "Quaternion", "Polar2",
      "Spherical3", "Input", "Key", "MouseButton", "GamepadButton", "GamepadStick",
      "GamepadTrigger", "InputButton", "Time", "TimeChannelId", "TimeChannels", "Debug",
      "LogSeverity", "Scene", "GameObject", "Transform", "SceneManager", "PrefabSystem",
      "PrefabAsset", "Physics", "PhysicsWorld", "RaycastHit", "CollisionContact", "BodyType",
      "ColliderType", "JointType", "Destruction", "DestructionWorld", "DestructionFractureEvent",
      "DestructionChunkDetachedEvent", "Cloth", "ClothWorld", "ClothTearEvent", "Animator",
      "AnimatorInstance", "AnimationEventPayload", "NavMesh", "NavMeshWorld", "Audio",
      "AudioEngine", "AudioBus", "AudioRolloff", "SoundCueAsset", "GameUI", "UISystem",
      "SaveSystem", "SaveData", "GameSettings", "PlayerPrefs", "Loc", "LocalizationTable",
      "PlatformServices", "IPlatformServices", "PlatformBackendKind", "GamepadGlyphStyle",
      "MaterialAsset", "MaterialShader", "RenderQueue", "JobSystem", "SphericalHarmonicsL2",
      "uint32_t", "uint64_t", "int64_t", "size_t", "string", "vector", "optional", "unique_ptr",
      "vec2", "vec3", "vec4", "mat3", "mat4", "quat", "uvec4", "ivec3"
    ]);

    if (!isCppLike && !isJson && !isShell) {
      return escapeHtml(code);
    }

    let out = "";
    let i = 0;
    const n = code.length;

    while (i < n) {
      const ch = code[i];
      const next = i + 1 < n ? code[i + 1] : "";

      // Comments
      if (isCppLike && ch === "/" && next === "/") {
        const end = code.indexOf("\n", i);
        const slice = end === -1 ? code.slice(i) : code.slice(i, end);
        out += '<span class="tok-com">' + escapeHtml(slice) + "</span>";
        i += slice.length;
        continue;
      }
      if (isCppLike && ch === "/" && next === "*") {
        const end = code.indexOf("*/", i + 2);
        const slice = end === -1 ? code.slice(i) : code.slice(i, end + 2);
        out += '<span class="tok-com">' + escapeHtml(slice) + "</span>";
        i += slice.length;
        continue;
      }
      if (isShell && ch === "#") {
        const end = code.indexOf("\n", i);
        const slice = end === -1 ? code.slice(i) : code.slice(i, end);
        out += '<span class="tok-com">' + escapeHtml(slice) + "</span>";
        i += slice.length;
        continue;
      }

      // Preprocessor directives
      if (isCppLike && ch === "#" && (i === 0 || code[i - 1] === "\n")) {
        const end = code.indexOf("\n", i);
        const slice = end === -1 ? code.slice(i) : code.slice(i, end);
        out += '<span class="tok-pre">' + escapeHtml(slice) + "</span>";
        i += slice.length;
        continue;
      }

      // Strings
      if (ch === '"' || (isCppLike && ch === "'")) {
        const quote = ch;
        let j = i + 1;
        while (j < n) {
          if (code[j] === "\\") {
            j += 2;
            continue;
          }
          if (code[j] === quote) {
            j += 1;
            break;
          }
          j += 1;
        }
        const slice = code.slice(i, j);
        if (isJson && code.slice(j).match(/^\s*:/)) {
          out += '<span class="tok-type">' + escapeHtml(slice) + "</span>";
        } else {
          out += '<span class="tok-str">' + escapeHtml(slice) + "</span>";
        }
        i = j;
        continue;
      }

      // Numbers
      if (/[0-9]/.test(ch) && (i === 0 || !/[A-Za-z0-9_]/.test(code[i - 1]))) {
        let j = i;
        while (j < n && /[0-9a-fA-FxXuUlLfF.]/.test(code[j])) j++;
        out += '<span class="tok-num">' + escapeHtml(code.slice(i, j)) + "</span>";
        i = j;
        continue;
      }

      // Identifiers
      if (/[A-Za-z_]/.test(ch)) {
        let j = i;
        while (j < n && /[A-Za-z0-9_]/.test(code[j])) j++;
        const word = code.slice(i, j);
        if (isCppLike) {
          if (cppKeywords.has(word)) {
            out += '<span class="tok-kw">' + escapeHtml(word) + "</span>";
          } else if (cppTypes.has(word)) {
            out += '<span class="tok-type">' + escapeHtml(word) + "</span>";
          } else if (code[j] === "(") {
            out += '<span class="tok-fn">' + escapeHtml(word) + "</span>";
          } else {
            out += escapeHtml(word);
          }
        } else if (isJson && (word === "true" || word === "false" || word === "null")) {
          out += '<span class="tok-kw">' + escapeHtml(word) + "</span>";
        } else {
          out += escapeHtml(word);
        }
        i = j;
        continue;
      }

      out += escapeHtml(ch);
      i++;
    }
    return out;
  }

  /* Markdown Renderer */

  function renderInline(text) {
    const codeSlots = [];
    let working = text.replace(/`([^`]+)`/g, function (_, code) {
      const idx = codeSlots.length;
      codeSlots.push("<code>" + escapeHtml(code) + "</code>");
      return "\u0000CODE" + idx + "\u0000";
    });

    working = escapeHtml(working);

    // Images / inline diagrams
    working = working.replace(/!\[([^\]]*)\]\(([^)]+)\)/g, function (_, alt, src) {
      if (/^assets\/diagrams\/[a-z0-9_-]+\.svg$/i.test(src)) {
        return '<figure class="diagram-figure" data-svg-src="' + src + '"><div class="diagram-slot"></div><figcaption>' + alt + "</figcaption></figure>";
      }
      return '<figure class="diagram-figure"><img src="' + src + '" alt="' + alt + '"><figcaption>' + alt + "</figcaption></figure>";
    });

    // Links
    working = working.replace(/\[([^\]]+)\]\(([^)]+)\)/g, function (_, label, href) {
      const isExternal = /^https?:\/\//i.test(href);
      const attrs = isExternal ? ' target="_blank" rel="noopener noreferrer"' : "";
      return '<a href="' + href + '"' + attrs + ">" + label + "</a>";
    });

    // Bold & Italic
    working = working.replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>");
    working = working.replace(/\*([^*]+)\*/g, "<em>$1</em>");
    working = working.replace(/~~([^~]+)~~/g, "<del>$1</del>");

    working = working.replace(/\u0000CODE(\d+)\u0000/g, function (_, idx) {
      return codeSlots[Number(idx)];
    });

    return working;
  }

  function parseTableRow(line) {
    const trimmed = line.trim().replace(/^\|/, "").replace(/\|$/, "");
    const cells = [];
    let cur = "";
    let escaped = false;
    for (let i = 0; i < trimmed.length; i++) {
      const ch = trimmed[i];
      if (escaped) {
        cur += ch;
        escaped = false;
        continue;
      }
      if (ch === "\\") {
        escaped = true;
        continue;
      }
      if (ch === "|") {
        cells.push(cur.trim());
        cur = "";
      } else {
        cur += ch;
      }
    }
    cells.push(cur.trim());
    return cells;
  }

  function renderMarkdown(md) {
    const lines = md.replace(/\r\n/g, "\n").split("\n");
    const headings = [];
    const usedIds = new Map();
    const out = [];
    let i = 0;

    function uniqueId(raw) {
      const base = slugify(raw) || "section";
      const count = usedIds.get(base) || 0;
      usedIds.set(base, count + 1);
      return count === 0 ? base : base + "-" + count;
    }

    while (i < lines.length) {
      const line = lines[i];

      // Blank line
      if (/^\s*$/.test(line)) {
        i++;
        continue;
      }

      // Fenced code block
      const fenceMatch = line.match(/^```([a-zA-Z0-9_+-]*)\s*$/);
      if (fenceMatch) {
        const lang = fenceMatch[1] || "text";
        const codeLines = [];
        i++;
        while (i < lines.length && !/^```\s*$/.test(lines[i])) {
          codeLines.push(lines[i]);
          i++;
        }
        if (i < lines.length) i++;
        const rawCode = codeLines.join("\n");
        const highlighted = highlightCode(rawCode, lang);
        const label = lang === "cpp" ? "C++" : lang.toUpperCase();
        out.push(
          '<div class="code-block">' +
            '<div class="code-header"><span>' + escapeHtml(label) + '</span><button class="copy-btn" type="button">' + t("copy") + "</button></div>" +
            "<pre><code>" + highlighted + "</code></pre>" +
          "</div>"
        );
        continue;
      }

      // Headings
      const headingMatch = line.match(/^(#{1,4})\s+(.+)$/);
      if (headingMatch) {
        const level = headingMatch[1].length;
        const rawText = headingMatch[2].trim();
        const id = uniqueId(rawText);
        if (level === 2 || level === 3) {
          headings.push({ level: level, id: id, text: rawText.replace(/`([^`]+)`/g, "$1") });
        }
        out.push("<h" + level + ' id="' + id + '">' + renderInline(rawText) + "</h" + level + ">");
        i++;
        continue;
      }

      // Horizontal rule
      if (/^---+\s*$/.test(line)) {
        out.push("<hr>");
        i++;
        continue;
      }

      // Standalone diagram/image line
      const imgMatch = line.trim().match(/^!\[([^\]]*)\]\(([^)]+)\)$/);
      if (imgMatch) {
        const alt = escapeHtml(imgMatch[1]);
        const src = imgMatch[2];
        if (/^assets\/diagrams\/[a-z0-9_-]+\.svg$/i.test(src)) {
          out.push('<figure class="diagram-figure" data-svg-src="' + src + '"><div class="diagram-slot"></div><figcaption>' + alt + "</figcaption></figure>");
        } else {
          out.push('<figure class="diagram-figure"><img src="' + src + '" alt="' + alt + '"><figcaption>' + alt + "</figcaption></figure>");
        }
        i++;
        continue;
      }

      // Callouts & Blockquotes
      if (/^>\s?/.test(line)) {
        const quoteLines = [];
        while (i < lines.length && /^>\s?/.test(lines[i])) {
          quoteLines.push(lines[i].replace(/^>\s?/, ""));
          i++;
        }
        const first = quoteLines[0] || "";
        const calloutMatch = first.match(/^\[!(NOTE|TIP|IMPORTANT|WARNING)\]\s*(.*)$/i);
        if (calloutMatch) {
          const kind = calloutMatch[1].toLowerCase();
          const restFirst = calloutMatch[2] ? [calloutMatch[2]] : [];
          const bodyLines = restFirst.concat(quoteLines.slice(1));
          const bodyHtml = bodyLines
            .join("\n")
            .split(/\n{2,}/)
            .map(function (p) { return p.trim() ? "<p>" + renderInline(p.trim()) + "</p>" : ""; })
            .join("");
          out.push(
            '<div class="callout callout-' + kind + '">' +
              '<div class="callout-title">' + escapeHtml(t(kind)) + "</div>" +
              bodyHtml +
            "</div>"
          );
        } else {
          out.push("<blockquote><p>" + renderInline(quoteLines.join(" ")) + "</p></blockquote>");
        }
        continue;
      }

      // Tables
      if (
        line.includes("|") &&
        i + 1 < lines.length &&
        /^\s*\|?(\s*:?-{3,}:?\s*\|)+\s*:?-{3,}:?\s*\|?\s*$/.test(lines[i + 1])
      ) {
        const headers = parseTableRow(line);
        i += 2;
        const rows = [];
        while (i < lines.length && lines[i].includes("|") && !/^\s*$/.test(lines[i])) {
          rows.push(parseTableRow(lines[i]));
          i++;
        }
        let tbl = '<div class="table-wrap"><table><thead><tr>';
        headers.forEach(function (h) { tbl += "<th>" + renderInline(h) + "</th>"; });
        tbl += "</tr></thead><tbody>";
        rows.forEach(function (row) {
          tbl += "<tr>";
          for (let c = 0; c < headers.length; c++) {
            tbl += "<td>" + renderInline(row[c] || "") + "</td>";
          }
          tbl += "</tr>";
        });
        tbl += "</tbody></table></div>";
        out.push(tbl);
        continue;
      }

      // Unordered lists
      if (/^\s*[-*]\s+/.test(line)) {
        const items = [];
        while (i < lines.length && /^\s*[-*]\s+/.test(lines[i])) {
          items.push(lines[i].replace(/^\s*[-*]\s+/, ""));
          i++;
        }
        out.push("<ul>" + items.map(function (it) { return "<li>" + renderInline(it) + "</li>"; }).join("") + "</ul>");
        continue;
      }

      // Ordered lists
      if (/^\s*\d+\.\s+/.test(line)) {
        const items = [];
        while (i < lines.length && /^\s*\d+\.\s+/.test(lines[i])) {
          items.push(lines[i].replace(/^\s*\d+\.\s+/, ""));
          i++;
        }
        out.push("<ol>" + items.map(function (it) { return "<li>" + renderInline(it) + "</li>"; }).join("") + "</ol>");
        continue;
      }

      // Paragraph
      const paraLines = [];
      while (
        i < lines.length &&
        !/^\s*$/.test(lines[i]) &&
        !/^```/.test(lines[i]) &&
        !/^#{1,4}\s/.test(lines[i]) &&
        !/^>\s?/.test(lines[i]) &&
        !/^\s*[-*]\s+/.test(lines[i]) &&
        !/^\s*\d+\.\s+/.test(lines[i]) &&
        !/^---+\s*$/.test(lines[i])
      ) {
        paraLines.push(lines[i]);
        i++;
      }
      out.push("<p>" + renderInline(paraLines.join(" ")) + "</p>");
    }

    return { html: out.join("\n"), headings: headings };
  }

  /* Manifest Helpers */

  function getFlatPages(section) {
    const groups = (state.manifest && state.manifest[section]) || [];
    const list = [];
    groups.forEach(function (g) {
      g.items.forEach(function (item) {
        list.push({ group: g, item: item });
      });
    });
    return list;
  }

  function findPageMeta(section, slug) {
    const flat = getFlatPages(section);
    for (let i = 0; i < flat.length; i++) {
      if (flat[i].item.slug === slug) {
        return {
          current: flat[i],
          prev: i > 0 ? flat[i - 1].item : null,
          next: i + 1 < flat.length ? flat[i + 1].item : null
        };
      }
    }
    return null;
  }

  /* Routing */

  function parseHash() {
    const raw = window.location.hash.replace(/^#\/?/, "");
    const parts = raw.split("#");
    const routePart = parts[0] || "";
    const anchor = parts[1] || "";
    const segs = routePart.split("/").filter(Boolean);

    const savedLang = localStorage.getItem("zeal-docs-lang");
    const defaultLang = savedLang === "es" || savedLang === "en" ? savedLang : "en";

    if (segs.length === 0) {
      return { lang: defaultLang, section: "manual", slug: "overview", anchor: "" };
    }
    const lang = segs[0] === "es" ? "es" : "en";
    const section = segs[1] === "api" ? "api" : "manual";
    const defaultSlug = section === "api" ? "index" : "overview";
    const slug = segs[2] || defaultSlug;
    return { lang: lang, section: section, slug: slug, anchor: anchor };
  }

  function navigateTo(lang, section, slug) {
    window.location.hash = "#/" + lang + "/" + section + "/" + slug;
  }

  /* Rendering Chrome */

  function updateChrome() {
    document.documentElement.lang = state.lang;
    localStorage.setItem("zeal-docs-lang", state.lang);

    el.brandLink.href = "#/" + state.lang + "/manual/overview";
    el.tabManual.href = "#/" + state.lang + "/manual/overview";
    el.tabApi.href = "#/" + state.lang + "/api/index";
    el.mobileTabManual.href = el.tabManual.href;
    el.mobileTabApi.href = el.tabApi.href;

    el.tabManual.textContent = t("manual");
    el.tabApi.textContent = t("api");
    el.mobileTabManual.textContent = t("manual");
    el.mobileTabApi.textContent = t("api");

    el.tabManual.classList.toggle("active", state.section === "manual");
    el.tabApi.classList.toggle("active", state.section === "api");
    el.mobileTabManual.classList.toggle("active", state.section === "manual");
    el.mobileTabApi.classList.toggle("active", state.section === "api");

    el.langEn.classList.toggle("active", state.lang === "en");
    el.langEs.classList.toggle("active", state.lang === "es");

    el.searchTriggerLabel.textContent = t("searchTrigger");
    el.searchInput.placeholder = t("searchPlaceholder");
    el.searchHint.textContent = t("searchHint");
    el.filterAll.textContent = t("all");
    el.filterManual.textContent = t("manual");
    el.filterApi.textContent = t("api");
    el.tocTitle.textContent = t("onThisPage");
    el.editSourceLink.textContent = t("sourceOnGithub");
  }

  function renderSidebar() {
    const groups = (state.manifest && state.manifest[state.section]) || [];
    let html = "";
    groups.forEach(function (group) {
      const groupTitle = group.title[state.lang] || group.title.en;
      html += '<div class="sidebar-group">';
      html +=
        '<button class="sidebar-group-title" type="button">' +
          "<span>" + escapeHtml(groupTitle) + "</span>" +
          '<svg class="chevron" viewBox="0 0 16 16" width="12" height="12" fill="none" stroke="currentColor" stroke-width="2"><path d="M4 6l4 4 4-4"/></svg>' +
        "</button>";
      html += '<ul class="sidebar-items">';
      group.items.forEach(function (item) {
        const title = item.title[state.lang] || item.title.en;
        const active = item.slug === state.slug ? " active" : "";
        const href = "#/" + state.lang + "/" + state.section + "/" + item.slug;
        html += '<li><a class="sidebar-link' + active + '" href="' + href + '">' + escapeHtml(title) + "</a></li>";
      });
      html += "</ul></div>";
    });
    el.sidebarNav.innerHTML = html;

    el.sidebarNav.querySelectorAll(".sidebar-group-title").forEach(function (btn) {
      btn.addEventListener("click", function () {
        btn.parentElement.classList.toggle("collapsed");
      });
    });

    el.sidebarNav.querySelectorAll(".sidebar-link").forEach(function (link) {
      link.addEventListener("click", closeMobileMenu);
    });
  }

  function renderBreadcrumbs(meta) {
    const sectionName = state.section === "api" ? t("api") : t("manual");
    const sectionHome = "#/" + state.lang + "/" + state.section + "/" + (state.section === "api" ? "index" : "overview");
    if (!meta) {
      el.breadcrumbs.innerHTML = '<a href="' + sectionHome + '">' + escapeHtml(sectionName) + "</a>";
      return;
    }
    const groupTitle = meta.current.group.title[state.lang] || meta.current.group.title.en;
    const pageTitle = meta.current.item.title[state.lang] || meta.current.item.title.en;
    el.breadcrumbs.innerHTML =
      '<a href="' + sectionHome + '">' + escapeHtml(sectionName) + "</a>" +
      '<span class="sep">/</span>' +
      "<span>" + escapeHtml(groupTitle) + "</span>" +
      '<span class="sep">/</span>' +
      "<span>" + escapeHtml(pageTitle) + "</span>";
  }

  function renderPager(meta) {
    if (!meta) {
      el.pager.innerHTML = "";
      return;
    }
    let html = "";
    if (meta.prev) {
      const title = meta.prev.title[state.lang] || meta.prev.title.en;
      html +=
        '<a class="pager-link prev" href="#/' + state.lang + "/" + state.section + "/" + meta.prev.slug + '">' +
          '<span class="pager-dir">← ' + escapeHtml(t("previous")) + "</span>" +
          '<span class="pager-title">' + escapeHtml(title) + "</span>" +
        "</a>";
    }
    if (meta.next) {
      const title = meta.next.title[state.lang] || meta.next.title.en;
      html +=
        '<a class="pager-link next" href="#/' + state.lang + "/" + state.section + "/" + meta.next.slug + '">' +
          '<span class="pager-dir">' + escapeHtml(t("next")) + " →</span>" +
          '<span class="pager-title">' + escapeHtml(title) + "</span>" +
        "</a>";
    }
    el.pager.innerHTML = html;
  }

  function renderToc(headings) {
    if (state.observer) {
      state.observer.disconnect();
      state.observer = null;
    }
    if (!headings.length) {
      el.tocList.innerHTML = "";
      return;
    }
    el.tocList.innerHTML = headings
      .map(function (h, idx) {
        return (
          '<a class="toc-link depth-' + h.level + (idx === 0 ? " active" : "") + '" data-target="' + h.id + '" href="#/' +
          state.lang + "/" + state.section + "/" + state.slug + "#" + h.id + '">' +
          escapeHtml(h.text) +
          "</a>"
        );
      })
      .join("");

    el.tocList.querySelectorAll(".toc-link").forEach(function (link) {
      link.addEventListener("click", function (ev) {
        ev.preventDefault();
        const target = document.getElementById(link.dataset.target);
        if (target) target.scrollIntoView({ behavior: "smooth", block: "start" });
      });
    });

    const headingEls = headings.map(function (h) { return document.getElementById(h.id); }).filter(Boolean);
    if ("IntersectionObserver" in window && headingEls.length) {
      state.observer = new IntersectionObserver(
        function (entries) {
          entries.forEach(function (entry) {
            if (entry.isIntersecting) {
              el.tocList.querySelectorAll(".toc-link").forEach(function (a) {
                a.classList.toggle("active", a.dataset.target === entry.target.id);
              });
            }
          });
        },
        { rootMargin: "-72px 0px -75% 0px", threshold: 0 }
      );
      headingEls.forEach(function (node) { state.observer.observe(node); });
    }
  }

  async function hydrateDiagrams() {
    const figures = el.article.querySelectorAll("figure[data-svg-src]");
    for (const fig of figures) {
      const src = fig.getAttribute("data-svg-src");
      const slot = fig.querySelector(".diagram-slot");
      if (!src || !slot) continue;
      try {
        let svgText = state.svgCache.get(src);
        if (!svgText) {
          const res = await fetch(src);
          if (!res.ok) throw new Error("SVG fetch failed");
          svgText = await res.text();
          state.svgCache.set(src, svgText);
        }
        slot.innerHTML = svgText;
      } catch (_) {
        slot.innerHTML = '<img src="' + src + '" alt="">';
      }
    }
  }

  function bindCopyButtons() {
    el.article.querySelectorAll(".copy-btn").forEach(function (btn) {
      btn.addEventListener("click", async function () {
        const pre = btn.closest(".code-block").querySelector("pre");
        if (!pre) return;
        try {
          await navigator.clipboard.writeText(pre.textContent);
          btn.textContent = t("copied");
          btn.classList.add("copied");
          setTimeout(function () {
            btn.textContent = t("copy");
            btn.classList.remove("copied");
          }, 1500);
        } catch (_) {
          // Clipboard unavailable
        }
      });
    });
  }

  /* Page Loading */

  async function loadPage() {
    const route = parseHash();
    state.lang = route.lang;
    state.section = route.section;
    state.slug = route.slug;

    updateChrome();
    renderSidebar();

    const meta = findPageMeta(state.section, state.slug);
    renderBreadcrumbs(meta);
    renderPager(meta);

    const filePath = "content/" + state.lang + "/" + state.section + "/" + state.slug + ".md";
    el.editSourceLink.href = "https://github.com/Explosivo30/Zeal-Engine/blob/main/docs/" + filePath;

    let markdown = state.cache.get(filePath);
    if (!markdown) {
      el.article.innerHTML = '<div class="loading-state">' + escapeHtml(t("loading")) + "</div>";
      try {
        const res = await fetch(filePath);
        if (!res.ok) {
          const err = new Error("HTTP " + res.status);
          err.status = res.status;
          throw err;
        }
        markdown = await res.text();
        state.cache.set(filePath, markdown);
      } catch (err) {
        const isNotFound = err && err.status === 404;
        el.article.innerHTML =
          '<div class="error-state">' +
            "<h1>" + escapeHtml(t(isNotFound ? "notFoundTitle" : "serverErrorTitle")) + "</h1>" +
            "<p>" + escapeHtml(t(isNotFound ? "notFoundBody" : "serverErrorBody")) + "</p>" +
            '<p><a href="#/' + state.lang + '/manual/overview">' + escapeHtml(t("backToOverview")) + "</a></p>" +
          "</div>";
        renderToc([]);
        return;
      }
    }

    const rendered = renderMarkdown(markdown);
    el.article.innerHTML = rendered.html;

    const pageTitle = meta ? (meta.current.item.title[state.lang] || meta.current.item.title.en) : "Zeal Engine";
    document.title = pageTitle + " — Zeal Engine Docs";

    renderToc(rendered.headings);
    bindCopyButtons();
    await hydrateDiagrams();

    if (route.anchor) {
      const target = document.getElementById(route.anchor);
      if (target) {
        target.scrollIntoView({ behavior: "auto", block: "start" });
      }
    } else {
      window.scrollTo({ top: 0, behavior: "auto" });
    }
  }

  /* Search */

  async function ensureSearchIndex() {
    if (state.searchIndex) return state.searchIndex;
    try {
      const res = await fetch("assets/search-index.json");
      if (res.ok) {
        state.searchIndex = await res.json();
      } else {
        state.searchIndex = [];
      }
    } catch (_) {
      state.searchIndex = [];
    }
    return state.searchIndex;
  }

  function highlightMatch(text, terms) {
    let safe = escapeHtml(text);
    terms.forEach(function (term) {
      if (term.length < 2) return;
      const escaped = term.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
      safe = safe.replace(new RegExp("(" + escaped + ")", "ig"), "<mark>$1</mark>");
    });
    return safe;
  }

  function buildSnippet(text, terms) {
    const lower = text.toLowerCase();
    let idx = -1;
    for (const term of terms) {
      const pos = lower.indexOf(term);
      if (pos !== -1) {
        idx = pos;
        break;
      }
    }
    if (idx === -1) return text.slice(0, 140) + (text.length > 140 ? "..." : "");
    const start = Math.max(0, idx - 48);
    const end = Math.min(text.length, idx + 110);
    return (start > 0 ? "..." : "") + text.slice(start, end) + (end < text.length ? "..." : "");
  }

  async function runSearch() {
    const index = await ensureSearchIndex();
    const query = el.searchInput.value.trim().toLowerCase();
    const terms = query.split(/\s+/).filter(Boolean);

    const pool = index.filter(function (doc) {
      if (doc.lang !== state.lang) return false;
      if (state.searchScope !== "all" && doc.section !== state.searchScope) return false;
      return true;
    });

    let scored = [];
    if (!terms.length) {
      scored = pool.slice(0, 12).map(function (doc) { return { doc: doc, score: 1 }; });
    } else {
      pool.forEach(function (doc) {
        const titleL = doc.title.toLowerCase();
        const headingsL = (doc.headings || "").toLowerCase();
        const symbolsL = (doc.symbols || "").toLowerCase();
        const bodyL = (doc.body || "").toLowerCase();
        let score = 0;
        let matchedAll = true;
        for (const term of terms) {
          let hit = 0;
          if (titleL.includes(term)) hit += 14;
          if (symbolsL.includes(term)) hit += 10;
          if (headingsL.includes(term)) hit += 7;
          if (bodyL.includes(term)) hit += 2;
          if (hit === 0) {
            matchedAll = false;
            break;
          }
          score += hit;
        }
        if (matchedAll) {
          if (doc.section === "api" && symbolsL.includes(terms[0])) score += 3;
          scored.push({ doc: doc, score: score });
        }
      });
      scored.sort(function (a, b) { return b.score - a.score; });
    }

    state.searchMatches = scored.slice(0, 20).map(function (x) { return x.doc; });
    state.searchSelectedIdx = 0;
    renderSearchResults(terms);
  }

  function renderSearchResults(terms) {
    if (!state.searchMatches.length) {
      el.searchResults.innerHTML = '<div class="search-empty">' + escapeHtml(t("noResults")) + "</div>";
      return;
    }
    el.searchResults.innerHTML = state.searchMatches
      .map(function (doc, idx) {
        const sel = idx === state.searchSelectedIdx ? " selected" : "";
        const sectionLabel = doc.section === "api" ? t("api") : t("manual");
        const snippet = buildSnippet(doc.body || "", terms);
        return (
          '<a class="search-result' + sel + '" role="option" data-idx="' + idx + '" href="#/' +
          doc.lang + "/" + doc.section + "/" + doc.slug + '">' +
            '<div class="search-result-top">' +
              '<span class="search-result-title">' + highlightMatch(doc.title, terms) + "</span>" +
              '<span class="search-result-section">' + escapeHtml(sectionLabel) + "</span>" +
            "</div>" +
            '<div class="search-result-snippet">' + highlightMatch(snippet, terms) + "</div>" +
          "</a>"
        );
      })
      .join("");

    el.searchResults.querySelectorAll(".search-result").forEach(function (a) {
      a.addEventListener("click", closeSearch);
    });
  }

  function openSearch() {
    el.searchModal.hidden = false;
    el.searchInput.focus();
    el.searchInput.select();
    runSearch();
  }

  function closeSearch() {
    el.searchModal.hidden = true;
  }

  /* Mobile Drawer */

  function openMobileMenu() {
    el.sidebar.classList.add("open");
    el.sidebarBackdrop.hidden = false;
    el.mobileMenuBtn.setAttribute("aria-expanded", "true");
  }

  function closeMobileMenu() {
    el.sidebar.classList.remove("open");
    el.sidebarBackdrop.hidden = true;
    el.mobileMenuBtn.setAttribute("aria-expanded", "false");
  }

  /* Events */

  function bindEvents() {
    window.addEventListener("hashchange", loadPage);

    el.themeToggle.addEventListener("click", toggleTheme);

    el.langEn.addEventListener("click", function () {
      if (state.lang !== "en") navigateTo("en", state.section, state.slug);
    });
    el.langEs.addEventListener("click", function () {
      if (state.lang !== "es") navigateTo("es", state.section, state.slug);
    });

    el.mobileMenuBtn.addEventListener("click", function () {
      if (el.sidebar.classList.contains("open")) closeMobileMenu();
      else openMobileMenu();
    });
    el.sidebarBackdrop.addEventListener("click", closeMobileMenu);

    el.searchTrigger.addEventListener("click", openSearch);
    el.searchBackdrop.addEventListener("click", closeSearch);
    el.searchClose.addEventListener("click", closeSearch);
    el.searchInput.addEventListener("input", runSearch);

    [el.filterAll, el.filterManual, el.filterApi].forEach(function (btn) {
      btn.addEventListener("click", function () {
        state.searchScope = btn.dataset.scope;
        [el.filterAll, el.filterManual, el.filterApi].forEach(function (b) {
          b.classList.toggle("active", b === btn);
        });
        runSearch();
      });
    });

    document.addEventListener("keydown", function (ev) {
      if ((ev.ctrlKey || ev.metaKey) && ev.key.toLowerCase() === "k") {
        ev.preventDefault();
        if (el.searchModal.hidden) openSearch();
        else closeSearch();
        return;
      }
      if (ev.key === "/" && el.searchModal.hidden && document.activeElement.tagName !== "INPUT" && document.activeElement.tagName !== "TEXTAREA") {
        ev.preventDefault();
        openSearch();
        return;
      }
      if (el.searchModal.hidden) return;
      if (ev.key === "Escape") {
        closeSearch();
      } else if (ev.key === "ArrowDown") {
        ev.preventDefault();
        if (state.searchMatches.length) {
          state.searchSelectedIdx = (state.searchSelectedIdx + 1) % state.searchMatches.length;
          renderSearchResults(el.searchInput.value.trim().toLowerCase().split(/\s+/).filter(Boolean));
        }
      } else if (ev.key === "ArrowUp") {
        ev.preventDefault();
        if (state.searchMatches.length) {
          state.searchSelectedIdx = (state.searchSelectedIdx - 1 + state.searchMatches.length) % state.searchMatches.length;
          renderSearchResults(el.searchInput.value.trim().toLowerCase().split(/\s+/).filter(Boolean));
        }
      } else if (ev.key === "Enter" && state.searchMatches[state.searchSelectedIdx]) {
        ev.preventDefault();
        const doc = state.searchMatches[state.searchSelectedIdx];
        closeSearch();
        navigateTo(doc.lang, doc.section, doc.slug);
      }
    });
  }

  /* Init */

  async function init() {
    initTheme();
    bindEvents();
    try {
      const res = await fetch("assets/manifest.json");
      state.manifest = await res.json();
    } catch (_) {
      el.article.innerHTML = '<div class="error-state"><h1>Failed to load manifest</h1><p>Serve this folder over HTTP (for example using <code>scripts/ServeDocs.ps1</code> or GitHub Pages).</p></div>';
      return;
    }
    if (!window.location.hash) {
      const savedLang = localStorage.getItem("zeal-docs-lang") === "es" ? "es" : "en";
      navigateTo(savedLang, "manual", "overview");
    } else {
      loadPage();
    }
  }

  init();
})();
