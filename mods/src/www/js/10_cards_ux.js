// ---------- Universal persistent Hide/Show + Drag-and-Drop card reordering ----------
(function () {
  const K_FOLD = "sgFolded", K_CLOSED = "sgClosed", K_ORDER = "sgOrder";
  const loadObj = k => { try { const v = JSON.parse(localStorage.getItem(k) || "{}"); return v && typeof v === "object" ? v : {}; } catch (e) { return {}; } };
  const saveObj = (k, v) => { try { localStorage.setItem(k, JSON.stringify(v)); } catch (e) {} };

  const folded = loadObj(K_FOLD);
  const closed = loadObj(K_CLOSED);
  const orderMap = loadObj(K_ORDER);

  window.cardClosedMap = () => closed;

  function syncMasonry(card) {
    if (WIDE && WIDE.active && card) {
      requestAnimationFrame(() => {
        WIDE.masSpan(card);
        if (card.id === "forcecard" && !card.classList.contains("folded")) drawChart();
      });
    } else if (card && card.id === "forcecard" && !card.classList.contains("folded")) {
      requestAnimationFrame(drawChart);
    }
  }

  // 1. Settings card (#setcard) has its own #setopen / #setbody toggle — persist it in sgFolded
  if ($("setopen") && $("setbody")) {
    const applySet = open => {
      $("setbody").hidden = !open;
      $("setopen").setAttribute("aria-expanded", open ? "true" : "false");
      $("setopen").textContent = open ? "Hide" : "Show";
      syncMasonry($("setcard"));
    };
    // Default: folded unless user opened it (folded.setcard === false)
    applySet(folded.setcard === false);
    $("setopen").addEventListener("click", () => {
      const open = $("setbody").hidden;
      folded.setcard = !open;
      saveObj(K_FOLD, folded);
      applySet(open);
    });
  }

  // 2. Universal Hide/Show button + Drag handle on EVERY card with a header
  const cards = Array.from(document.querySelectorAll("section.card[id]"));
  for (const card of cards) {
    const id = card.id;
    const head = card.querySelector(":scope > .cal-head, :scope > .files-head");
    if (!head) continue;

    // Add persistent Hide/Show button to all cards except #setcard (handled above)
    if (id !== "setcard") {
      let host = head.querySelector(":scope > .hbtns, :scope > .fbtns") || head.querySelector(".hbtns, .fbtns");
      if (!host) {
        host = document.createElement("span");
        host.className = "hbtns";
        // Gather any right-side header controls (pills, ?, ×) into .hbtns so they stay grouped on the far right
        const extras = Array.from(head.children).slice(1);
        head.appendChild(host);
        for (const el of extras) host.appendChild(el);
      } else if (host.parentNode === head) {
        // Move any stray direct-child × or ? buttons next to .hbtns into .hbtns
        for (const el of Array.from(head.children).slice(1)) {
          if (el !== host && el.matches("button.x, button.qbtn, .dlpill")) host.appendChild(el);
        }
      }
      const b = document.createElement("button");
      b.type = "button";
      b.className = "foldbtn";
      b.setAttribute("aria-controls", id);
      const setFold = isFolded => {
        card.classList.toggle("folded", isFolded);
        b.textContent = isFolded ? "Show" : "Hide";
        b.setAttribute("aria-expanded", isFolded ? "false" : "true");
        syncMasonry(card);
      };
      setFold(!!folded[id]);
      b.addEventListener("click", () => {
        const next = !card.classList.contains("folded");
        if (next) folded[id] = 1; else delete folded[id];
        saveObj(K_FOLD, folded);
        setFold(next);
      });
      // Always place: [status pills] [Hide] [?] [×] (× strictly last on the far right!)
      const xInHost = host.querySelector("button.x");
      const qInHost = host.querySelector("button.qbtn");
      if (qInHost) host.insertBefore(b, qInHost);
      else if (xInHost) host.insertBefore(b, xInHost);
      else host.appendChild(b);
      if (xInHost) host.appendChild(xInHost);
    }

    // Track explicit '×' close buttons so auto-open tabs respect user dismissal
    const xbtn = head.querySelector("button.x");
    if (xbtn) {
      xbtn.addEventListener("click", () => {
        closed[id] = 1;
        saveObj(K_CLOSED, closed);
      });
    }

    // Add 6-dot drag handle (⋮⋮) at the left of the card header
    const handle = document.createElement("span");
    handle.className = "dragh";
    handle.textContent = "⋮⋮";
    handle.title = "Drag to reorder card";
    handle.setAttribute("aria-hidden", "true");
    const firstChild = head.firstElementChild;
    if (firstChild) {
      const wrap = document.createElement("div");
      wrap.className = "cal-head-l";
      head.insertBefore(wrap, firstChild);
      wrap.append(handle, firstChild);
    } else {
      head.prepend(handle);
    }

    // Enable drag only when initiated from the handle so inputs/buttons/text stay normal
    handle.addEventListener("pointerdown", () => { card.draggable = true; });
    const disarm = () => { card.draggable = false; };
    handle.addEventListener("pointerup", disarm);
    handle.addEventListener("pointercancel", disarm);
    card.addEventListener("dragend", () => {
      card.draggable = false;
      card.classList.remove("dragging");
      for (const c of cards) c.classList.remove("drag-over");
      dragId = null;
    });
  }

  // Clear closed flag if user explicitly clicks a feature row to open its card
  document.addEventListener("click", e => {
    const b = e.target.closest("[data-open], #xmopen, #zmopen, #fxopen, #slsetopen");
    if (!b) return;
    const key = b.dataset.open || b.id;
    const cid = (typeof FEAT_CARD === "object" && FEAT_CARD[key]) || (b.id === "slsetopen" ? "slsetcard" : null);
    if (cid && closed[cid]) {
      delete closed[cid];
      saveObj(K_CLOSED, closed);
    }
    if (cid && folded[cid]) {
      delete folded[cid];
      saveObj(K_FOLD, folded);
      const c = $(cid);
      if (c) {
        c.classList.remove("folded");
        const fb = c.querySelector(".foldbtn");
        if (fb) { fb.textContent = "Hide"; fb.setAttribute("aria-expanded", "true"); }
      }
    }
  }, true);

  // 3. Drag-and-Drop reordering within each container & per-tab persistence
  let dragId = null;

  function applySavedOrder(tab) {
    const list = orderMap[tab];
    for (const c of cards) {
      if (!c.classList.contains("tab-off")) {
        if (Array.isArray(list)) {
          const idx = list.indexOf(c.id);
          c.style.order = idx >= 0 ? String((idx + 1) * 10) : "";
        } else {
          c.style.order = "";
        }
      }
    }
    if (WIDE && WIDE.active) {
      requestAnimationFrame(() => { for (const el of WIDE.work.children) WIDE.masSpan(el); });
    }
  }

  function saveContainerOrder(container) {
    const tab = document.body.dataset.tab || "overview";
    // Collect visible cards in visual order (sorted by current computed order, then DOM index)
    const vis = Array.from(container.children).filter(el => el.classList && el.classList.contains("card") && !el.classList.contains("tab-off"));
    vis.sort((a, b) => (parseInt(getComputedStyle(a).order, 10) || 0) - (parseInt(getComputedStyle(b).order, 10) || 0));
    const existing = Array.isArray(orderMap[tab]) ? orderMap[tab].filter(id => !vis.some(v => v.id === id)) : [];
    const merged = [...vis.map(v => v.id), ...existing];
    orderMap[tab] = merged;
    saveObj(K_ORDER, orderMap);
    applySavedOrder(tab);
  }

  for (const card of cards) {
    card.addEventListener("dragstart", e => {
      if (!card.draggable) { e.preventDefault(); return; }
      dragId = card.id;
      card.classList.add("dragging");
      e.dataTransfer.effectAllowed = "move";
      try { e.dataTransfer.setData("text/plain", card.id); } catch (err) {}
    });
    card.addEventListener("dragover", e => {
      if (!dragId || dragId === card.id) return;
      const src = $(dragId);
      if (!src || src.parentNode !== card.parentNode) return;
      e.preventDefault();
      e.dataTransfer.dropEffect = "move";
      card.classList.add("drag-over");
    });
    card.addEventListener("dragleave", () => card.classList.remove("drag-over"));
    card.addEventListener("drop", e => {
      card.classList.remove("drag-over");
      if (!dragId || dragId === card.id) return;
      const src = $(dragId);
      if (!src || src.parentNode !== card.parentNode) return;
      e.preventDefault();
      const parent = card.parentNode;
      const vis = Array.from(parent.children).filter(el => el.classList && el.classList.contains("card") && !el.classList.contains("tab-off"));
      vis.sort((a, b) => (parseInt(getComputedStyle(a).order, 10) || 0) - (parseInt(getComputedStyle(b).order, 10) || 0));
      const fromIdx = vis.indexOf(src), toIdx = vis.indexOf(card);
      if (fromIdx < 0 || toIdx < 0) return;
      vis.splice(fromIdx, 1);
      const rect = card.getBoundingClientRect();
      const after = e.clientY > rect.top + rect.height / 2;
      const insIdx = vis.indexOf(card) + (after ? 1 : 0);
      vis.splice(insIdx, 0, src);
      vis.forEach((el, i) => { el.style.order = String((i + 1) * 10); });
      saveContainerOrder(parent);
      if (typeof drawChart === "function") requestAnimationFrame(drawChart);
    });
  }

  window.cardApplyOrder = applySavedOrder;
  applySavedOrder(document.body.dataset.tab || "overview");

  // Add a subtle "Reset card layout" button inside #setbody so users can reset order & hidden cards anytime
  const setbody = $("setbody");
  if (setbody) {
    const row = document.createElement("div");
    row.className = "setbtns";
    row.style.marginTop = "10px";
    const rbtn = document.createElement("button");
    rbtn.type = "button";
    rbtn.className = "btn";
    rbtn.textContent = "Reset card layout";
    rbtn.title = "Restore default card order and unhide all collapsed cards";
    rbtn.addEventListener("click", () => {
      try { localStorage.removeItem(K_FOLD); localStorage.removeItem(K_CLOSED); localStorage.removeItem(K_ORDER); } catch (e) {}
      for (const k of Object.keys(folded)) delete folded[k];
      for (const k of Object.keys(closed)) delete closed[k];
      for (const k of Object.keys(orderMap)) delete orderMap[k];
      for (const c of cards) {
        c.classList.remove("folded");
        c.style.order = "";
        const fb = c.querySelector(".foldbtn");
        if (fb) { fb.textContent = "Hide"; fb.setAttribute("aria-expanded", "true"); }
      }
      if ($("setbody") && $("setopen")) { $("setbody").hidden = false; $("setopen").textContent = "Hide"; }
      if (typeof tabAutoOpen === "function") tabAutoOpen(document.body.dataset.tab || "overview");
      if (WIDE && WIDE.active) requestAnimationFrame(() => { for (const el of WIDE.work.children) WIDE.masSpan(el); });
      toast("Card layout reset to defaults");
    });
    row.appendChild(rbtn);
    setbody.appendChild(row);
  }
})();
