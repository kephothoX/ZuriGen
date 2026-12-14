// app.js — wiring for the ZuriGen dashboard: fetches state from the local
// zg-dashboard server, renders it with view.js, and turns clicks into API
// calls.  All safety decisions are made by the server-side policy; this file
// only displays them.
"use strict";

(function () {
  const ZG = window.ZG;
  const $ = (id) => document.getElementById(id);

  const ui = {
    meta: null,
    live: null,          // {session, snapshot} from /api/state
    history: [],         // snapshots, index = position in session
    selected: null,      // history index being replayed, or null for live
    tool: null,          // "person" | "obstacle" | null
    focus: null,         // robot ID shown in the inspector and targeted by per-robot faults
    runTimer: null,
    connected: null,
    labs: [],            // curriculum.json labs (GET /api/labs)
    labPages: {},        // lab id -> [{file, title}] (from /codelabs/pages.json)
    labsMode: false,
    labId: null,
  };

  // ── Server access ─────────────────────────────────────────────────────────

  /** GET or POST an API path.  Mutations carry X-ZG-Request (server requires it). */
  async function api(method, path) {
    let response;
    try {
      response = await fetch(path, {
        method,
        headers: method === "POST" ? { "X-ZG-Request": "1" } : {},
        cache: "no-store",
      });
    } catch (err) {
      setConnected(false);
      throw new Error("zg-dashboard is not reachable. Is it still running?");
    }
    setConnected(true);
    const body = await response.json().catch(() => ({}));
    if (!response.ok) throw new Error(body.error || `HTTP ${response.status}`);
    return body;
  }

  function setConnected(ok) {
    if (ui.connected === ok) return;
    ui.connected = ok;
    const el = $("connection");
    el.textContent = ok ? "connected" : "DISCONNECTED — data below may be out of date";
    el.className = "chip connection " + (ok ? "connection-ok" : "connection-lost");
    document.querySelectorAll("button").forEach((b) => { b.disabled = !ok; });
    if (!ok) stopRun();
    else if (ui.live) render();   // re-apply per-state button rules
  }

  function showError(err) {
    const t = $("toast");
    t.textContent = err.message;
    t.classList.remove("hidden");
    clearTimeout(showError.timer);
    showError.timer = setTimeout(() => t.classList.add("hidden"), 6000);
  }

  /** Run an action; any failure is shown to the user rather than swallowed. */
  async function act(fn) {
    try { await fn(); } catch (err) { showError(err); }
  }

  async function refresh() {
    const [state, history] = await Promise.all([api("GET", "/api/state"), api("GET", "/api/history")]);
    ui.live = state;
    ui.history = history.snapshots;
    render();
  }

  // ── Rendering ─────────────────────────────────────────────────────────────

  function currentSnapshot() {
    if (ui.selected !== null && ui.history[ui.selected]) return ui.history[ui.selected];
    return ui.live.snapshot;
  }

  function render() {
    const snap = currentSnapshot();
    const replaying = ui.selected !== null;

    ui.focus = ZG.pickRobot(snap, ui.focus);
    $("map").innerHTML = ZG.renderMap(ui.meta, snap, ui.focus);
    $("map").classList.toggle("tool-active", ui.tool !== null);
    $("inspector").innerHTML = ZG.renderInspector(ui.meta, snap, ui.focus);
    $("fault-target").textContent = ZG.faultTargetText(snap, ui.focus);
    const siteText = ZG.siteStopBannerText(snap);
    $("site-stop-banner").textContent = siteText;
    $("site-stop-banner").classList.toggle("hidden", siteText === "");
    $("site-stop-state").textContent = ZG.siteStopActive(snap)
      ? "Site-wide STOP is ACTIVE." : "Site-wide STOP is not active.";
    $("timeline").innerHTML = ZG.renderTimeline(ui.history, replaying ? ui.selected : ui.history.length - 1);
    $("summary").innerHTML = ZG.renderSummary(ui.history);

    const slider = $("replay-slider");
    slider.max = String(Math.max(0, ui.history.length - 1));
    slider.value = String(replaying ? ui.selected : ui.history.length - 1);
    $("replay-label").textContent = replaying ? `step ${snap.step} (replay)` : "live";
    $("btn-live").classList.toggle("hidden", !replaying);
    $("map-mode").textContent = replaying ? "Replaying a past step" :
      ui.tool ? `Click to place a ${ui.tool} (Esc to cancel)` : "";

    $("evidence-file").textContent = ui.live.session.evidence_file;
    const finished = ui.live.snapshot.status !== "RUNNING";
    ["btn-step", "btn-run", "btn-end"].forEach((id) => { $(id).disabled = finished || !ui.connected; });
    $("btn-run-label").textContent = ui.runTimer ? "Pause" : "Run";
    if (finished) stopRun();
    renderLabs();
  }

  // ── Labs mode ─────────────────────────────────────────────────────────────
  function currentLab() {
    return ui.labs.find((l) => l.id === ui.labId) || null;
  }
  /** Redraw the lab text and the live checklist from the session history. */
  function renderLabs() {
    $("labs-card").classList.toggle("hidden", !ui.labsMode);
    $("btn-labs").textContent = ui.labsMode ? "Labs mode: on" : "Labs mode: off";
    $("btn-labs").setAttribute("aria-pressed", String(ui.labsMode));
    const lab = currentLab();
    if (!ui.labsMode || !lab) return;
    const scenario = ui.meta.presets.find((p) => p.id === lab.scenario);
    const same = ui.live && ui.live.session.preset === lab.scenario;
    $("lab-info").textContent = lab.scenario === null
      ? "This lab has no dashboard scenario. Follow the steps below; the checklist is empty."
      : `Scenario: ${scenario ? scenario.title : lab.scenario}.` +
        (same ? "" : " The loaded scenario is a different one, so the checklist may stay empty.");
    $("lab-pages").innerHTML = ZG.renderLabPages(ui.labPages[lab.id]);
    const results = ZG.evalChecklist(lab.checklist, ui.history);
    $("lab-checklist").innerHTML = ZG.renderChecklist(results);
    $("lab-progress").textContent = results.length
      ? `(${results.filter((r) => r.done).length} of ${results.length} done)` : "";
  }
  /** A scenario can have its own map (several-robot ones do), so reload it with the session. */
  async function reloadMeta() {
    ui.meta = await api("GET", "/api/meta");
    ui.focus = null;
  }
  /** Picking a lab loads its scenario so the checklist starts from step 0. */
  async function selectLab(id) {
    ui.labId = id;
    const lab = currentLab();
    if (lab && lab.scenario !== null && ui.meta.presets.some((p) => p.id === lab.scenario)) {
      stopRun();
      ui.selected = null;
      await api("POST", `/api/session?scenario=${encodeURIComponent(lab.scenario)}`);
      await reloadMeta();
      $("preset").value = lab.scenario;
      showPreset();
      await refresh();
    } else {
      render();
    }
  }
  async function loadLabs() {
    try {
      ui.labs = (await api("GET", "/api/labs")).labs || [];
      const pages = await api("GET", "/codelabs/pages.json");
      (pages.labs || []).forEach((l) => { ui.labPages[l.id] = l.pages; });
    } catch (err) { /* no codelab pages installed: Labs mode stays empty */ }
    $("lab-picker").innerHTML = ZG.renderLabOptions(ui.labs);
    $("btn-labs").disabled = ui.labs.length === 0;
    if (ui.labs.length) ui.labId = ui.labs[0].id;
    // A link like /#labs/03 opens Labs mode on that lab (without reloading its scenario).
    const link = /^#labs(?:\/(\w+))?$/.exec(window.location.hash);
    if (link && ui.labs.length) {
      ui.labsMode = true;
      if (link[1] && ui.labs.some((l) => l.id === link[1])) ui.labId = link[1];
      $("lab-picker").value = ui.labId;
    }
  }
  function showPreset() {
    const preset = ui.meta.presets.find((p) => p.id === $("preset").value);
    $("preset-description").textContent = preset ? preset.description : "";
    $("preset-expected").textContent = preset ? preset.expected : "";
  }

  // ── Actions ───────────────────────────────────────────────────────────────

  async function step(count) {
    ui.selected = null;
    ui.live = await api("POST", `/api/step?count=${count}`);
    ui.history = (await api("GET", "/api/history")).snapshots;
    render();
  }

  function stopRun() {
    if (ui.runTimer) clearInterval(ui.runTimer);
    ui.runTimer = null;
    if (ui.meta) $("btn-run-label").textContent = "Run";
  }

  /** Show a verify/replay outcome, coloured by whether it passed. */
  function showResult(ok, text) {
    const el = $("evidence-result");
    el.textContent = text;
    el.className = "result " + (ok ? "result-ok" : "result-bad");
  }

  /** Replay the timeline row the user picked (click or keyboard). */
  function selectRow(row) {
    const i = Number(row.dataset.index);
    ui.selected = i === ui.history.length - 1 ? null : i;
    render();
    const again = $("timeline").querySelector(`li[data-index="${i}"]`);
    if (again) again.focus({ preventScroll: true });
  }

  function toggleRun() {
    if (ui.runTimer) { stopRun(); return; }
    ui.runTimer = setInterval(() => act(() => step(1)).then(() => {
      if (ui.live.snapshot.status !== "RUNNING") stopRun();
    }), 250);
    $("btn-run-label").textContent = "Pause";
  }

  /** Faults that belong to one robot rather than to the world (a person or obstacle). */
  const ROBOT_FAULTS = ["stale", "localization", "emergency", "clear-emergency"];
  /** `robotId` names the robot explicitly (the roster e-stop buttons); otherwise the inspected robot. */
  async function inject(kind, x, y, robotId) {
    const pos = x === undefined ? "" : `&x=${x.toFixed(2)}&y=${y.toFixed(2)}`;
    // With several robots a robot fault must name its robot; the server refuses it otherwise.
    // The site-wide STOP and its clear name no robot.
    const robot = robotId ? `&robot=${encodeURIComponent(robotId)}`
      : ROBOT_FAULTS.includes(kind) && ZG.robotsOf(ui.live.snapshot).length > 1
        ? `&robot=${encodeURIComponent(ui.focus)}` : "";
    ui.live = await api("POST", `/api/inject?kind=${encodeURIComponent(kind)}${pos}${robot}`);
    ui.history = (await api("GET", "/api/history")).snapshots;
    ui.selected = null;
    render();
  }

  function setTool(tool) {
    ui.tool = ui.tool === tool ? null : tool;
    document.querySelectorAll(".tool").forEach((b) => b.classList.toggle("active", b.dataset.tool === ui.tool));
    render();
  }

  function onMapClick(event) {
    if (!ui.tool || ui.selected !== null) return;
    const svg = $("map").querySelector("svg");
    const rect = svg.getBoundingClientRect();
    const box = svg.viewBox.baseVal;
    const px = ((event.clientX - rect.left) / rect.width) * box.width;
    const py = ((event.clientY - rect.top) / rect.height) * box.height;
    const [x, y] = ZG.svgToMap(ui.meta.map.bounds, px, py);
    const tool = ui.tool;
    setTool(tool);   // one placement per click of the tool button
    act(() => inject(tool, x, y));
  }

  // ── Start-up ──────────────────────────────────────────────────────────────

  async function start() {
    ui.meta = await api("GET", "/api/meta");
    $("banner-text").textContent = ui.meta.banner;
    $("target-identity").textContent = ui.meta.target;
    $("policy-identity").textContent = `${ui.meta.policy.id} v${ui.meta.policy.version}`;
    $("preset").innerHTML = ui.meta.presets.map((p) =>
      `<option value="${ZG.escapeHtml(p.id)}">${ZG.escapeHtml(p.title)}` +
      `${p.robots && p.robots.length > 1 ? ` (${p.robots.length} robots)` : ""}</option>`).join("");
    await loadLabs();
    await refresh();
    $("preset").value = ui.live.session.preset;
    showPreset();

    $("preset").addEventListener("change", showPreset);
    $("btn-labs").addEventListener("click", () => { ui.labsMode = !ui.labsMode; render(); });
    $("lab-picker").addEventListener("change", (e) => act(() => selectLab(e.target.value)));
    $("btn-load").addEventListener("click", () => act(async () => {
      stopRun();
      ui.selected = null;
      await api("POST", `/api/session?scenario=${encodeURIComponent($("preset").value)}`);
      await reloadMeta();
      $("evidence-result").textContent = "";
      $("evidence-result").className = "result";
      await refresh();
    }));
    $("btn-step").addEventListener("click", () => act(() => step(1)));
    $("btn-run").addEventListener("click", toggleRun);
    $("btn-end").addEventListener("click", () => act(() => step(200)));
    document.querySelectorAll(".tool").forEach((b) => b.addEventListener("click", () => setTool(b.dataset.tool)));
    document.querySelectorAll("[data-fault]").forEach((b) =>
      b.addEventListener("click", () => act(() => inject(b.dataset.fault))));
    // Site-wide STOP (every robot) and its operator clear: separate from the per-robot buttons.
    document.querySelectorAll("[data-site]").forEach((b) =>
      b.addEventListener("click", () => act(() => inject(b.dataset.site))));
    $("map").addEventListener("click", onMapClick);
    document.addEventListener("keydown", (e) => { if (e.key === "Escape" && ui.tool) setTool(ui.tool); });

    $("replay-slider").addEventListener("input", (e) => {
      const i = Number(e.target.value);
      ui.selected = i === ui.history.length - 1 ? null : i;
      render();
    });
    $("btn-live").addEventListener("click", () => { ui.selected = null; render(); });
    // Choosing a robot in the inspector shows its details and aims the per-robot faults at it.
    const chooseRobot = (row) => { ui.focus = row.dataset.robot; render(); };
    $("inspector").addEventListener("click", (e) => {
      // The roster e-stop button stops that robot only; it does not change which robot is inspected.
      const estop = e.target.closest("button[data-estop]");
      if (estop) { act(() => inject("emergency", undefined, undefined, estop.dataset.estop)); return; }
      const row = e.target.closest("li[data-robot]");
      if (row) chooseRobot(row);
    });
    $("inspector").addEventListener("keydown", (e) => {
      if (e.target.closest("button")) return;   // Enter or Space on the e-stop button is a click, not a row choice
      const row = e.target.closest("li[data-robot]");
      if (row && (e.key === "Enter" || e.key === " ")) {
        e.preventDefault();
        chooseRobot(row);
        const again = $("inspector").querySelector(`li[data-robot="${CSS.escape(ui.focus)}"]`);
        if (again) again.focus({ preventScroll: true });
      }
    });
    $("timeline").addEventListener("click", (e) => {
      const row = e.target.closest("li[data-index]");
      if (row) selectRow(row);
    });
    $("timeline").addEventListener("keydown", (e) => {
      const row = e.target.closest("li[data-index]");
      if (!row) return;
      if (e.key === "Enter" || e.key === " ") { e.preventDefault(); selectRow(row); }
      else if (e.key === "ArrowDown" && row.nextElementSibling) { e.preventDefault(); row.nextElementSibling.focus(); }
      else if (e.key === "ArrowUp" && row.previousElementSibling) { e.preventDefault(); row.previousElementSibling.focus(); }
    });

    $("btn-verify").addEventListener("click", () => act(async () => {
      const r = await api("GET", "/api/verify");
      showResult(r.intact, r.intact
        ? `Chain intact: ${r.total_events} events verified.`
        : `CHAIN BROKEN at event ${r.first_invalid_index}: ${r.error}`);
    }));
    $("btn-replay").addEventListener("click", () => act(async () => {
      const r = await api("GET", "/api/replay");
      showResult(r.match, r.match
        ? `Replay matches: ${r.compared_steps} steps, ${r.injections_replayed} injections re-applied.`
        : `REPLAY MISMATCH — ${r.first_mismatch}`);
    }));

    // Connection watchdog: a stopped server is shown, not hidden.
    setInterval(() => api("GET", "/api/health").catch(() => {}), 2000);
  }

  document.addEventListener("DOMContentLoaded", () => act(start));
})();
