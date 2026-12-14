// view.test.js — tests for the dashboard's display rules (web/view.js).
//
//   node view.test.js <fixture.json> <several-robots-fixture.json>
//
// The fixture is produced by `zg-dashboard --write-state` from the real
// server code (person-in-path, 20 steps), so these tests check the UI
// against genuine API output, plus hand-made edge cases.
"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const ZG = require(path.join(__dirname, "..", "web", "view.js"));

const fixture = JSON.parse(fs.readFileSync(process.argv[2], "utf8"));
// Second fixture: two robots (two-robots-person: robot-02 is held by a person), also from the real server code.
const multiFixture = JSON.parse(fs.readFileSync(process.argv[3], "utf8"));
const multiMeta = multiFixture.meta;
const multiHistory = multiFixture.history.snapshots;
const meta = fixture.meta;
const history = fixture.history.snapshots;
let failures = 0;

function test(name, fn) {
  try { fn(); console.log(`[PASS] ${name}`); } catch (err) { failures += 1; console.log(`[FAIL] ${name}\n  ${err.message}`); }
}

/** A copy of a real snapshot with some fields overridden. */
function variant(overrides) {
  return Object.assign(JSON.parse(JSON.stringify(history[history.length - 1])), overrides);
}

const last = history[history.length - 1];
const firstPermit = history.find((s) => s.decision && s.decision.verdict === "PERMIT");

test("fixture covers the scenario: permits first, then a person stop", () => {
  assert.ok(firstPermit, "no PERMIT step in fixture");
  assert.equal(last.decision.verdict, "STOP_REQUESTED");
  assert.deepEqual(last.decision.reasons, ["PERSON_IN_PROTECTIVE_ENVELOPE"]);
});

test("map renders zones, points, robot, person and the envelope for every step", () => {
  for (const snap of history) {
    const svg = ZG.renderMap(meta, snap);
    assert.ok(svg.startsWith("<svg") && svg.endsWith("</svg>"));
    assert.ok(svg.includes("Restricted Clinical"));
    assert.ok(svg.includes("Delivery Station"));
    assert.ok(svg.includes('class="robot'));
  }
  const svg = ZG.renderMap(meta, last);
  assert.ok(svg.includes('class="actor-PERSON"'));
  assert.ok(svg.includes('class="envelope tone-stop"'), "envelope coloured by verdict");
});

test("map coordinates round-trip (click placement lands where clicked)", () => {
  const b = meta.map.bounds;
  const [px, py] = ZG.mapToSvg(b, 6, 7.5);
  const [x, y] = ZG.svgToMap(b, px, py);
  assert.ok(Math.abs(x - 6) < 1e-9 && Math.abs(y - 7.5) < 1e-9);
  assert.ok(py > ZG.mapToSvg(b, 6, 10)[1], "map y grows upwards on screen");
});

test("inspector explains the stop with code and plain language", () => {
  const html = ZG.renderInspector(meta, last);
  assert.ok(html.includes("PERSON_IN_PROTECTIVE_ENVELOPE"));
  assert.ok(html.includes("A person is within the protective radius"));
  assert.ok(html.includes("tone-stop"));
  assert.ok(html.includes("Robot must hold position"));
  assert.ok(html.includes(meta.policy.hash));
});

test("green is shown only for PERMIT with a fresh observation", () => {
  assert.equal(ZG.overallState(firstPermit).go, true);
  const stalePermit = variant({ decision: Object.assign({}, firstPermit.decision),
    observations: [Object.assign({}, firstPermit.observations[0], { age_ms: 400 })] });
  assert.equal(ZG.overallState(stalePermit).go, false, "PERMIT on stale data must not look safe");
  const unhealthy = variant({ decision: Object.assign({}, firstPermit.decision),
    observations: [Object.assign({}, firstPermit.observations[0], { healthy: false })] });
  assert.equal(ZG.overallState(unhealthy).go, false);
});

test("stale observation is labelled STALE with age and limit", () => {
  const stale = variant({ observations: [Object.assign({}, last.observations[0], { age_ms: 400 })] });
  const state = ZG.observationState(stale);
  assert.equal(state.state, "stale");
  const html = ZG.renderInspector(meta, stale);
  assert.ok(html.includes("STALE") && html.includes("age 400 ms / limit 250 ms"));
});

test("missing and low-confidence observations are distinct, labelled states", () => {
  assert.equal(ZG.observationState(variant({ observations: [] })).state, "missing");
  assert.ok(ZG.renderInspector(meta, variant({ observations: [] })).includes("MISSING"));
  const low = variant({ observations: [Object.assign({}, last.observations[0], { confidence: 0.3 })] });
  assert.equal(ZG.observationState(low).state, "low-confidence");
});

test("INDETERMINATE is shown as UNKNOWN, never as safe", () => {
  const info = ZG.verdictInfo("INDETERMINATE");
  assert.equal(info.label, "UNKNOWN");
  assert.notEqual(info.tone, "go");
  const unknown = variant({ decision: Object.assign({}, last.decision,
    { verdict: "INDETERMINATE", reasons: ["OBSERVATION_STALE"] }) });
  assert.equal(ZG.overallState(unknown).go, false);
  assert.ok(ZG.renderInspector(meta, unknown).includes("UNKNOWN"));
});

test("no decision yet is its own state", () => {
  const info = ZG.verdictInfo(undefined);
  assert.equal(info.tone, "none");
  assert.ok(ZG.renderInspector(meta, history[0]).includes("NO DECISION"));
});

test("every reason code has a plain-language explanation", () => {
  const codes = ["INVALID_REQUEST", "EMERGENCY_LATCHED", "LOCALIZATION_INVALID", "OBSERVATION_MISSING",
    "OBSERVATION_STALE", "OBSERVATION_LOW_CONFIDENCE", "RESTRICTED_ZONE_INTERSECTION", "ZONE_UNAUTHORIZED",
    "PERSON_IN_PROTECTIVE_ENVELOPE", "OBSTACLE_IN_PROTECTIVE_ENVELOPE", "SPEED_LIMIT_EXCEEDED"];
  for (const c of codes) assert.notEqual(ZG.reasonText(c), "Unrecognised reason code.", c);
});

test("timeline lists every step newest first and marks the selection", () => {
  const html = ZG.renderTimeline(history, 3);
  assert.equal((html.match(/<li /g) || []).length, history.length);
  assert.ok(html.indexOf(`step ${last.step}`) < html.indexOf("step 0<"), "newest first");
  assert.ok(html.includes('data-index="3" class="selected"'));
});

test("session summary counts every verdict in the history", () => {
  const c = ZG.summarize(history);
  const decided = history.filter((s) => s.decision);
  assert.equal(c.steps, decided.length);
  assert.equal(c.PERMIT + c.STOP_REQUESTED + c.REJECT + c.INDETERMINATE, decided.length);
  assert.ok(c.PERMIT > 0 && c.STOP_REQUESTED > 0, "person-in-path has permits and stops");
  const html = ZG.renderSummary(history);
  assert.ok(html.includes(`<span class="stat-value">${c.PERMIT}</span><span class="stat-label">permit</span>`));
  assert.ok(html.includes("tone-stop") && !html.includes("style="));
});

test("observation age bar is drawn with SVG attributes, never inline styles (CSP)", () => {
  const stale = variant({ observations: [Object.assign({}, last.observations[0], { age_ms: 400 })] });
  const html = ZG.renderInspector(meta, stale);
  assert.ok(html.includes('class="agebar-fill stale"'));
  assert.ok(html.includes('width="80.0"'), "400 ms on a 500 ms scale is 80 %");
  for (const snap of history) {
    assert.ok(!ZG.renderInspector(meta, snap).includes("style="), "inspector uses no inline styles");
    assert.ok(!ZG.renderMap(meta, snap).includes("style="), "map uses no inline styles");
  }
});

test("timeline rows can be reached with the keyboard", () => {
  const html = ZG.renderTimeline(history, 0);
  assert.equal((html.match(/tabindex="0"/g) || []).length, history.length);
});

test("text from the server is escaped (no HTML injection)", () => {
  assert.equal(ZG.escapeHtml('<img src=x onerror="a">'), "&lt;img src=x onerror=&quot;a&quot;&gt;");
  const evil = variant({ events: ["<script>alert(1)</script>"] });
  assert.ok(!ZG.renderTimeline([evil], 0).includes("<script>"));
});

test("evalChecklist ticks 'saw STOP with PERSON_IN_PROTECTIVE_ENVELOPE' in the person-in-path run", () => {
  const items = [
    { id: "person-stop", text: "stop for a person", when: { verdict: "STOP_REQUESTED", reason: "PERSON_IN_PROTECTIVE_ENVELOPE" } },
    { id: "stale", text: "stale", when: { verdict: "INDETERMINATE", reason: "OBSERVATION_STALE" } },
    { id: "any-permit", text: "permit", when: { verdict: "PERMIT" } },
  ];
  const r = ZG.evalChecklist(items, history);
  assert.equal(r[0].done, true);
  assert.equal(r[1].done, false);
  assert.equal(r[2].done, true, "a missing reason means any reason");
  assert.equal(ZG.evalChecklist(items, history.slice(0, 1))[0].done, false, "not ticked before the stop happens");
});
test("evalChecklist supports step ranges and counts", () => {
  const stops = history.filter((s) => s.decision && s.decision.verdict === "STOP_REQUESTED").length;
  assert.ok(stops >= 2);
  const w = { verdict: "STOP_REQUESTED" };
  assert.equal(ZG.evalChecklist([{ id: "a", when: Object.assign({ count: "count>=" + stops }, w) }], history)[0].done, true);
  assert.equal(ZG.evalChecklist([{ id: "a", when: Object.assign({ count: stops + 1 }, w) }], history)[0].done, false);
  assert.equal(ZG.evalChecklist([{ id: "a", when: Object.assign({ steps: [0, 0] }, w) }], history)[0].done, false);
  assert.deepEqual(ZG.evalChecklist([], history), []);
  assert.deepEqual(ZG.evalChecklist([{ id: "a", when: {} }], []).map((x) => x.done), [false]);
});
test("checklist rendering labels every state with text and escapes the lab text", () => {
  const html = ZG.renderChecklist(ZG.evalChecklist(
    [{ id: "x", text: "<b>x</b>", when: { verdict: "PERMIT" } }, { id: "y", text: "y", when: { verdict: "REJECT" } }], history));
  assert.ok(html.includes(">done<") && html.includes(">not yet<"));
  assert.ok(!html.includes("<b>") && !html.includes("style="));
  assert.ok(ZG.renderLabOptions([{ id: "03", title: "T", level: "beginner" }]).includes('<optgroup label="Beginner">'));
  assert.ok(!ZG.renderLabPages([{ file: "a/b.html", title: "<i>" }]).includes("<i>"));
});
// ── Several robots ──────────────────────────────────────────────────────────
const multiLast = multiHistory[multiHistory.length - 1];
/** A copy of the several-robot snapshot with one robot's fields overridden. */
function multiVariant(robotId, overrides) {
  const snap = JSON.parse(JSON.stringify(multiLast));
  const entry = snap.robots.find((r) => r.id === robotId);
  Object.assign(entry, overrides);
  if (snap.robots[0] === entry) Object.assign(snap, { decision: entry.decision, observations: entry.observations, robot: entry.robot });
  return snap;
}
test("several-robot fixture: each robot is judged on its own", () => {
  assert.equal(multiLast.robots.length, 2);
  const [one, two] = multiLast.robots;
  assert.equal(one.id, "robot-01");
  assert.equal(two.id, "robot-02");
  assert.equal(one.decision.verdict, "PERMIT");
  assert.equal(two.decision.verdict, "STOP_REQUESTED");
  assert.deepEqual(two.decision.reasons, ["PERSON_IN_PROTECTIVE_ENVELOPE"]);
  assert.deepEqual(ZG.robotsOf(multiLast).map((r) => r.id), ["robot-01", "robot-02"]);
  assert.equal(multiLast.decision.verdict, one.decision.verdict, "the first robot stays at the top level");
});
test("a one-robot snapshot still has exactly one robot, with no robot labels on the map", () => {
  assert.equal(ZG.robotsOf(last).length, 1);
  assert.ok(!ZG.renderMap(meta, last).includes("robot-label"));
  assert.ok(!ZG.renderInspector(meta, last).includes('class="roster"'));
  assert.equal(ZG.faultTargetText(last, "robot-01"), "");
  const old = variant({ robots: undefined, robot: Object.assign({}, last.robot, { id: undefined }) });
  assert.equal(ZG.robotsOf(old)[0].id, "robot-01", "a snapshot without robots or an ID is robot-01");
});
test("map draws every robot with its own colour, its ID and its own envelope", () => {
  const svg = ZG.renderMap(multiMeta, multiLast, "robot-02");
  assert.ok(svg.includes("robot robot-c0") && svg.includes("robot robot-c1"));
  assert.ok(svg.includes(">robot-01<") && svg.includes(">robot-02<"), "IDs are drawn as text, not only colour");
  assert.equal((svg.match(/class="envelope /g) || []).length, 2, "one envelope per robot");
  assert.ok(svg.includes("envelope tone-stop") && svg.includes("envelope tone-go"));
  assert.equal((svg.match(/class="robot-focus"/g) || []).length, 1, "one focus ring");
  assert.ok(svg.includes('class="actor-PERSON"'));
});
test("map marks a latched robot with text as well as colour", () => {
  const snap = multiVariant("robot-02", { robot: Object.assign({}, multiLast.robots[1].robot, { emergency: true }) });
  const svg = ZG.renderMap(multiMeta, snap, "robot-01");
  assert.ok(svg.includes("robot-02 (e-stop)") && svg.includes("robot-estop"));
  assert.ok(!svg.includes("robot-01 (e-stop)"));
});
test("inspector lists every robot with its own verdict and shows the chosen robot's details", () => {
  const html = ZG.renderInspector(multiMeta, multiLast, "robot-02");
  assert.ok(html.includes('data-robot="robot-01"') && html.includes('data-robot="robot-02"'));
  assert.ok(html.includes("Details for robot-02"));
  assert.ok(html.includes("PERSON_IN_PROTECTIVE_ENVELOPE") && html.includes("Robot must hold position"));
  const other = ZG.renderInspector(multiMeta, multiLast, "robot-01");
  assert.ok(other.includes("Details for robot-01") && other.includes("Robot may take the next segment"));
  assert.ok(!other.includes("Details for robot-02"));
  assert.ok(html.includes('aria-current="true"') && html.includes('aria-current="false"'));
  assert.equal(ZG.pickRobot(multiLast, "nobody"), "robot-01", "an unknown robot falls back to the first");
});
test("the roster does not show green for a PERMIT on stale data", () => {
  const stale = multiVariant("robot-01", { observations: [Object.assign({}, multiLast.robots[0].observations[0], { age_ms: 400 })] });
  const html = ZG.renderRoster(stale, "robot-01");
  assert.ok(html.includes("HOLD") && !html.includes("tone-go"));
  assert.ok(ZG.renderRoster(multiLast, "robot-01").includes("tone-go"), "fresh data: PERMIT shown as go");
});
test("the roster says in text that an emergency stop is latched, for that robot only", () => {
  const snap = multiVariant("robot-02", { robot: Object.assign({}, multiLast.robots[1].robot, { emergency: true }) });
  const html = ZG.renderRoster(snap, "robot-01");
  assert.equal((html.match(/E-STOP LATCHED/g) || []).length, 1);
  assert.ok(html.indexOf("E-STOP LATCHED") > html.indexOf('data-robot="robot-02"'));
});
test("per-robot faults say which robot they act on", () => {
  const text = ZG.faultTargetText(multiLast, "robot-02");
  assert.ok(text.includes("robot-02 only"));
  assert.ok(ZG.faultTargetText(multiLast, "robot-01").includes("robot-01 only"));
});
test("timeline shows one labelled verdict per robot", () => {
  const html = ZG.renderTimeline(multiHistory, multiHistory.length - 1);
  assert.equal((html.match(/<li /g) || []).length, multiHistory.length);
  assert.ok(html.includes("robot-01 PERMIT") && html.includes("robot-02 STOP"));
  assert.ok(html.includes("robot-02: PERSON_IN_PROTECTIVE_ENVELOPE"));
});
test("session summary counts one decision per robot per step", () => {
  const c = ZG.summarize(multiHistory);
  let decisions = 0;
  for (const s of multiHistory) decisions += s.robots.filter((r) => r.decision).length;
  assert.equal(c.steps, decisions);
  assert.ok(c.steps > multiHistory.length - 1, "more decisions than steps: there are two robots");
  assert.equal(c.PERMIT + c.STOP_REQUESTED + c.REJECT + c.INDETERMINATE, decisions);
});
test("checklist items can name a robot", () => {
  const stop = { verdict: "STOP_REQUESTED", reason: "PERSON_IN_PROTECTIVE_ENVELOPE" };
  const r = ZG.evalChecklist([
    { id: "a", when: Object.assign({ robot: "robot-02" }, stop) },
    { id: "b", when: Object.assign({ robot: "robot-01" }, stop) },
    { id: "c", when: stop },
  ], multiHistory);
  assert.deepEqual(r.map((x) => x.done), [true, false, true]);
});
test("several-robot views use no inline styles and escape robot IDs", () => {
  for (const snap of multiHistory) {
    assert.ok(!ZG.renderMap(multiMeta, snap, "robot-02").includes("style="));
    assert.ok(!ZG.renderInspector(multiMeta, snap, "robot-02").includes("style="));
    assert.ok(!ZG.renderTimeline([snap], 0).includes("style="));
  }
  const evil = JSON.parse(JSON.stringify(multiLast));
  evil.robots[1].id = "<img src=x>";
  for (const html of [ZG.renderMap(multiMeta, evil, "robot-01"), ZG.renderInspector(multiMeta, evil, "<img src=x>"),
                      ZG.renderTimeline([evil], 0), ZG.renderRoster(evil, "robot-01")]) {
    assert.ok(!html.includes("<img"), "robot ID is escaped");
  }
});
// ── Site-wide STOP and per-robot stops ──────────────────────────────────────
/** A five-robot snapshot built from the real two-robot one: robots 02, 04 and 05 are obstructed, 01 and 03 move. */
function fiveRobots(siteStop) {
  const moving = multiLast.robots[0];    // PERMIT on fresh data
  const held = multiLast.robots[1];      // PERSON_IN_PROTECTIVE_ENVELOPE
  const robots = [1, 2, 3, 4, 5].map((n) => {
    const base = JSON.parse(JSON.stringify(n === 1 || n === 3 ? moving : held));
    base.id = `robot-0${n}`;
    base.robot.id = base.id;
    if (n === 5) base.decision.reasons = ["OBSTACLE_IN_PROTECTIVE_ENVELOPE"];
    if (siteStop) {
      base.decision.verdict = "STOP_REQUESTED";
      base.decision.reasons = base.decision.reasons.concat(["SITE_STOP_ACTIVE"]);
    }
    return base;
  });
  const snap = JSON.parse(JSON.stringify(multiLast));
  snap.robots = robots;
  snap.site_stop = siteStop;
  return snap;
}
test("every reason code has text, including SITE_STOP_ACTIVE", () => {
  assert.ok(ZG.reasonText("SITE_STOP_ACTIVE").includes("site-wide STOP"));
  assert.ok(ZG.reasonText("SITE_STOP_ACTIVE").includes("every robot is stopped"));
});
test("five robots, three obstructed: the roster says who is stopped and who moves", () => {
  const snap = fiveRobots(false);
  const causes = ZG.robotsOf(snap).map((e) => ZG.stopCause(snap, e).label);
  assert.deepEqual(causes, ["moving", "stopped (obstructed)", "moving", "stopped (obstructed)", "stopped (obstructed)"]);
  assert.deepEqual(ZG.robotCounts(snap), { stopped: 3, moving: 2, other: 0 });
  const html = ZG.renderInspector(multiMeta, snap, "robot-01");
  assert.ok(html.includes("3 stopped, 2 moving"));
  assert.equal((html.match(/data-estop="/g) || []).length, 5, "one e-stop button per robot");
  assert.ok(html.includes('aria-label="Emergency stop robot-03 only"'));
  assert.ok(!html.includes("role=\"button\""), "no button nested in a role=button row");
  assert.ok(!ZG.siteStopActive(snap) && ZG.siteStopBannerText(snap) === "");
});
test("a robot's own e-stop reads as stopped (e-stop), not obstructed or site-wide", () => {
  const snap = fiveRobots(false);
  snap.robots[0].robot.emergency = true;
  snap.robots[0].decision.verdict = "STOP_REQUESTED";
  snap.robots[0].decision.reasons = ["EMERGENCY_LATCHED"];
  assert.equal(ZG.stopCause(snap, snap.robots[0]).label, "stopped (e-stop)");
  assert.ok(ZG.renderRoster(snap, "robot-01").includes("E-STOP LATCHED"));
});
test("site-wide STOP: banner text, every robot stopped (site-wide), no green anywhere", () => {
  const snap = fiveRobots(true);
  assert.ok(ZG.siteStopActive(snap));
  assert.ok(ZG.siteStopBannerText(snap).startsWith("SITE-WIDE STOP: every robot is stopped"));
  assert.deepEqual(ZG.robotsOf(snap).map((e) => ZG.stopCause(snap, e).label), Array(5).fill("stopped (site-wide)"));
  assert.deepEqual(ZG.robotCounts(snap), { stopped: 5, moving: 0, other: 0 });
  const html = ZG.renderInspector(multiMeta, snap, "robot-01");
  assert.ok(html.includes("5 stopped, 0 moving") && html.includes("SITE_STOP_ACTIVE"));
  assert.ok(!html.includes("tone-go"), "nothing is shown as go during a site-wide STOP");
  assert.ok(html.includes("every robot is stopped until an operator clears it"));
});
test("a site-wide STOP on top of a latched robot says both", () => {
  const snap = fiveRobots(true);
  snap.robots[1].robot.emergency = true;
  snap.robots[1].decision.reasons = ["EMERGENCY_LATCHED", "SITE_STOP_ACTIVE"];
  assert.equal(ZG.stopCause(snap, snap.robots[1]).label, "stopped (site-wide + e-stop)");
});
test("a snapshot without site_stop is not a site-wide STOP, and a finished robot is 'arrived'", () => {
  assert.ok(!ZG.siteStopActive(last));
  const snap = fiveRobots(false);
  snap.robots[0].status = "COMPLETED";
  assert.equal(ZG.stopCause(snap, snap.robots[0]).label, "arrived");
});
test("the server's several-robot snapshot carries site_stop as a boolean", () => {
  for (const s of multiHistory) assert.equal(typeof s.site_stop, "boolean");
  for (const s of history) assert.equal(typeof s.site_stop, "boolean");
});
test("site-wide STOP views use no inline styles and escape robot IDs", () => {
  const snap = fiveRobots(true);
  snap.robots[2].id = "<img src=x>";
  for (const html of [ZG.renderRoster(snap, "robot-01"), ZG.renderInspector(multiMeta, snap, "robot-01"),
                      ZG.siteStopBannerText(snap)]) {
    assert.ok(!html.includes("style=") && !html.includes("<img"));
  }
});
console.log(failures === 0 ? "VIEW TESTS: PASS" : `VIEW TESTS: FAIL (${failures})`);
process.exit(failures === 0 ? 0 : 1);
