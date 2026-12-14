// view.js — pure rendering functions for the ZuriGen dashboard.
//
// Every function takes plain data (the JSON the server sends) and returns a
// string of HTML or SVG.  No DOM access, no fetching: that is app.js's job.
// This keeps the safety-relevant display rules testable with Node
// (tests/view.test.js).
//
// Display rules:
//   * Green ("go") is shown ONLY for PERMIT backed by a fresh, healthy,
//     confident observation.  Anything else is shown as hold/unknown.
//   * INDETERMINATE is labelled UNKNOWN and is never coloured as safe.
//   * Every colour has a text label next to it.
"use strict";

(function (root) {
  const ZG = {};

  // ── Text helpers ──────────────────────────────────────────────────────────

  ZG.escapeHtml = function (value) {
    return String(value)
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#39;");
  };

  /** Plain-language meaning of each stable reason code. */
  const REASON_TEXT = {
    INVALID_REQUEST: "The request was malformed.",
    UNSUPPORTED_PROTOCOL: "The request used an unsupported protocol version.",
    REQUEST_EXPIRED: "The proposed action expired before it was judged.",
    DUPLICATE_SEQUENCE: "This action sequence number was already used.",
    EMERGENCY_LATCHED:
      "The emergency stop is latched; an operator must clear it.",
    ROBOT_FAULT:
      "The robot reports a fault or a mode in which it may not move.",
    LOCALIZATION_INVALID: "The robot does not know where it is.",
    MISSION_NOT_ACTIVE: "There is no active mission for this movement.",
    DESTINATION_UNKNOWN: "The mission has no known destination.",
    ZONE_UNAUTHORIZED: "The mission is not authorized for this zone.",
    RESTRICTED_ZONE_INTERSECTION: "The next segment enters a restricted zone.",
    PERSON_IN_PROTECTIVE_ENVELOPE:
      "A person is within the protective radius of the next segment.",
    OBSTACLE_IN_PROTECTIVE_ENVELOPE:
      "An obstacle is within the protective radius of the next segment.",
    OBSERVATION_MISSING:
      "No usable observation: the corridor cannot be assumed clear.",
    OBSERVATION_STALE: "The latest observation is too old to trust.",
    OBSERVATION_LOW_CONFIDENCE:
      "The observation's confidence is below the policy minimum.",
    SPEED_LIMIT_EXCEEDED: "The requested speed is above the policy limit.",
    OUT_OF_MAP_BOUNDS: "The next segment leaves the mapped area.",
    PERMIT_EXPIRED: "The permit expired before execution.",
    TARGET_SERVICE_UNAVAILABLE: "The supervisory service is unavailable.",
    DETECTION_UNLOCALIZED:
      "Something was detected but its position is unknown, so it cannot be ruled out of the path.",
    SITE_STOP_ACTIVE:
      "A site-wide STOP is active: every robot is stopped until an operator clears it.",
  };
  ZG.reasonText = (code) => REASON_TEXT[code] || "Unrecognised reason code.";

  // ── State interpretation ──────────────────────────────────────────────────

  /** How to present a verdict.  tone drives colour; label is always shown. */
  ZG.verdictInfo = function (verdict) {
    switch (verdict) {
      case "PERMIT":
        return {
          label: "PERMIT",
          tone: "go",
          text: "Movement permitted for this segment",
        };
      case "STOP_REQUESTED":
        return { label: "STOP", tone: "stop", text: "Stop requested" };
      case "REJECT":
        return { label: "REJECT", tone: "reject", text: "Movement rejected" };
      case "INDETERMINATE":
        return {
          label: "UNKNOWN",
          tone: "unknown",
          text: "Indeterminate: not safe to move",
        };
      default:
        return {
          label: "NO DECISION",
          tone: "none",
          text: "No step has been evaluated yet",
        };
    }
  };

  /**
   * Freshness of the observation the decision used.
   * Returns { state, text, ageMs, limitMs } where state is one of
   * fresh | stale | low-confidence | unhealthy | missing.
   */
  ZG.observationState = function (snapshot) {
    const limits = snapshot.limits;
    const obs = (snapshot.observations || [])[0];
    if (!obs) {
      return {
        state: "missing",
        text: "MISSING",
        ageMs: null,
        limitMs: limits.max_observation_age_ms,
      };
    }
    const base = { ageMs: obs.age_ms, limitMs: limits.max_observation_age_ms };
    if (!obs.healthy)
      return Object.assign(base, {
        state: "unhealthy",
        text: "SENSOR UNHEALTHY",
      });
    if (obs.age_ms > limits.max_observation_age_ms)
      return Object.assign(base, { state: "stale", text: "STALE" });
    if (obs.confidence < limits.min_confidence) {
      return Object.assign(base, {
        state: "low-confidence",
        text: "LOW CONFIDENCE",
      });
    }
    return Object.assign(base, { state: "fresh", text: "FRESH" });
  };

  /** The one-line summary. "go" only when every condition holds. */
  ZG.overallState = function (snapshot) {
    const decision = snapshot.decision;
    if (!decision) return { go: false, text: "Waiting for the first step" };
    const freshness = ZG.observationState(snapshot);
    if (decision.verdict === "PERMIT" && freshness.state === "fresh") {
      return { go: true, text: "Robot may take the next segment" };
    }
    return { go: false, text: "Robot must hold position" };
  };

  // ── Several robots ────────────────────────────────────────────────────────
  // A snapshot lists every robot in `robots` ({id, status, robot, observations,
  // decision}).  The first robot is also kept at the top level (`robot`,
  // `decision`, `observations`), so a snapshot with no `robots` list is a
  // one-robot snapshot.  Each robot is judged on its own; nothing here ranks,
  // merges or coordinates robots.
  ZG.robotsOf = function (snapshot) {
    // With one robot the top-level fields are the robot (they are copies of robots[0]).
    if (Array.isArray(snapshot.robots) && snapshot.robots.length > 1)
      return snapshot.robots;
    return [
      {
        id: snapshot.robot.id || "robot-01",
        status: snapshot.status,
        robot: snapshot.robot,
        observations: snapshot.observations || [],
        decision: snapshot.decision,
      },
    ];
  };
  /** The snapshot as seen for one robot: its own robot, decision and observations (a copy). */
  ZG.focusSnapshot = function (snapshot, robotId) {
    const robots = ZG.robotsOf(snapshot);
    const one = robots.find((r) => r.id === robotId) || robots[0];
    return Object.assign({}, snapshot, {
      robot: one.robot,
      decision: one.decision,
      observations: one.observations,
    });
  };

  // ── Site-wide STOP ────────────────────────────────────────────────────────
  // The site-wide STOP is separate from a robot's own emergency stop: it stops
  // every robot, and only an operator clear lifts it.  A snapshot carries
  // `site_stop` (true while it is in force).
  ZG.siteStopActive = (snapshot) => snapshot.site_stop === true;
  /** Banner text; empty when no site-wide STOP is in force. */
  ZG.siteStopBannerText = function (snapshot) {
    if (!ZG.siteStopActive(snapshot)) return "";
    return "SITE-WIDE STOP: every robot is stopped. An operator must clear the site-wide STOP before any robot can move.";
  };
  /**
   * Why one robot is, or is not, moving, in words (never colour alone).
   * kind: site | estop | obstructed | stopped | holding | moving | arrived
   * A site-wide STOP and a robot's own e-stop are told apart.
   */
  const OBSTRUCTION = [
    "PERSON_IN_PROTECTIVE_ENVELOPE",
    "OBSTACLE_IN_PROTECTIVE_ENVELOPE",
    "DETECTION_UNLOCALIZED",
  ];
  ZG.stopCause = function (snapshot, entry) {
    const reasons = entry.decision ? entry.decision.reasons || [] : [];
    const latched =
      !!entry.robot.emergency || reasons.includes("EMERGENCY_LATCHED");
    if (entry.status === "COMPLETED")
      return { kind: "arrived", label: "arrived" };
    if (reasons.includes("SITE_STOP_ACTIVE")) {
      return {
        kind: "site",
        label: latched ? "stopped (site-wide + e-stop)" : "stopped (site-wide)",
      };
    }
    if (latched) return { kind: "estop", label: "stopped (e-stop)" };
    if (!entry.decision) return { kind: "holding", label: "no decision yet" };
    const verdict = entry.decision.verdict;
    if (verdict === "STOP_REQUESTED") {
      return reasons.some((r) => OBSTRUCTION.includes(r))
        ? { kind: "obstructed", label: "stopped (obstructed)" }
        : { kind: "stopped", label: "stopped (see reason)" };
    }
    if (
      verdict === "PERMIT" &&
      ZG.overallState(ZG.focusSnapshot(snapshot, entry.id)).go
    ) {
      return { kind: "moving", label: "moving" };
    }
    return { kind: "holding", label: "holding" };
  };
  /** How many robots are stopped and how many are moving. */
  ZG.robotCounts = function (snapshot) {
    const counts = { stopped: 0, moving: 0, other: 0 };
    for (const entry of ZG.robotsOf(snapshot)) {
      const kind = ZG.stopCause(snapshot, entry).kind;
      if (["site", "estop", "obstructed", "stopped"].includes(kind))
        counts.stopped += 1;
      else if (kind === "moving") counts.moving += 1;
      else counts.other += 1;
    }
    return counts;
  };

  // ── Map (SVG) ─────────────────────────────────────────────────────────────

  const PX_PER_M = 40;

  /** Map metres -> SVG pixels (map y grows up, SVG y grows down). */
  ZG.mapToSvg = function (bounds, x, y) {
    return [(x - bounds[0]) * PX_PER_M, (bounds[3] - y) * PX_PER_M];
  };

  /** SVG pixels -> map metres (inverse of mapToSvg). */
  ZG.svgToMap = function (bounds, px, py) {
    return [bounds[0] + px / PX_PER_M, bounds[3] - py / PX_PER_M];
  };

  const n = (v) => Number(v).toFixed(1);

  ZG.renderMap = function (meta, snapshot, focusId) {
    const robots = ZG.robotsOf(snapshot);
    const several = robots.length > 1;
    const b = meta.map.bounds;
    const width = (b[2] - b[0]) * PX_PER_M;
    const height = (b[3] - b[1]) * PX_PER_M;
    const at = (x, y) => ZG.mapToSvg(b, x, y);
    const parts = [];

    parts.push(
      `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${width} ${height}" role="img" ` +
        `aria-label="Map at step ${snapshot.step}">`,
    );

    // 1 m grid.
    for (let x = b[0]; x <= b[2]; x += 1) {
      const [px] = at(x, 0);
      parts.push(
        `<line class="grid-line" x1="${n(px)}" y1="0" x2="${n(px)}" y2="${height}"/>`,
      );
    }
    for (let y = b[1]; y <= b[3]; y += 1) {
      const [, py] = at(0, y);
      parts.push(
        `<line class="grid-line" x1="0" y1="${n(py)}" x2="${width}" y2="${n(py)}"/>`,
      );
    }

    // Zones with labels.
    for (const zone of meta.map.zones) {
      const points = zone.polygon
        .map(([x, y]) => at(x, y).map(n).join(","))
        .join(" ");
      parts.push(
        `<polygon class="zone zone-${ZG.escapeHtml(zone.kind)}" points="${points}"/>`,
      );
      const [lx, ly] = at(zone.polygon[0][0], zone.polygon[2][1]);
      parts.push(
        `<text class="zone-label" x="${n(lx + 6)}" y="${n(ly + 16)}">${ZG.escapeHtml(zone.name)}` +
          `${zone.kind === "PUBLIC" ? "" : " (" + ZG.escapeHtml(zone.kind.toLowerCase()) + ")"}</text>`,
      );
    }

    // Named points.
    for (const p of meta.map.points) {
      const [px, py] = at(p.x, p.y);
      parts.push(
        `<rect class="point" x="${n(px - 4)}" y="${n(py - 4)}" width="8" height="8" ` +
          `transform="rotate(45 ${n(px)} ${n(py)})"/>`,
      );
      // Near the right edge, put the label left of and below the point so it
      // is neither clipped nor drawn over a neighbouring point's label.
      const nearRight = px > width - 140;
      parts.push(
        `<text class="point-label" x="${n(nearRight ? px - 8 : px + 8)}" ` +
          `y="${n(nearRight ? py + 18 : py - 8)}"` +
          `${nearRight ? ' text-anchor="end"' : ""}>${ZG.escapeHtml(p.name)}</text>`,
      );
    }

    // Proposed segment with its protective envelope (a capsule of the policy radius).
    for (const entry of robots) {
      const decision = entry.decision;
      if (!decision || !decision.segment) continue;
      const tone = ZG.verdictInfo(decision.verdict).tone;
      const [x1, y1] = at(decision.segment[0], decision.segment[1]);
      const [x2, y2] = at(decision.segment[2], decision.segment[3]);
      const envelope = 2 * snapshot.limits.protective_radius_m * PX_PER_M;
      parts.push(
        `<line class="envelope tone-${tone}" x1="${n(x1)}" y1="${n(y1)}" x2="${n(x2)}" y2="${n(y2)}" ` +
          `stroke-width="${n(envelope)}"/>`,
      );
      parts.push(
        `<line class="segment tone-${tone}" x1="${n(x1)}" y1="${n(y1)}" x2="${n(x2)}" y2="${n(y2)}"/>`,
      );
    }

    // Actors.
    for (const a of snapshot.actors || []) {
      const [px, py] = at(a.x, a.y);
      const cls = `actor-${ZG.escapeHtml(a.class)}`;
      if (a.class === "PERSON") {
        parts.push(
          `<circle class="${cls}" cx="${n(px)}" cy="${n(py)}" r="9"/>`,
        );
      } else {
        parts.push(
          `<rect class="${cls}" x="${n(px - 9)}" y="${n(py - 9)}" width="18" height="18"/>`,
        );
      }
      parts.push(
        `<text class="actor-label" x="${n(px + 12)}" y="${n(py + 4)}">` +
          `${ZG.escapeHtml(a.class.toLowerCase().replace("_", " "))}</text>`,
      );
    }

    // Robots with heading ticks.  With several robots each gets its own colour,
    // its ID as a label, and the focused one a ring.
    robots.forEach((entry, i) => {
      const r = entry.robot;
      const [rx, ry] = at(r.x, r.y);
      const hx = rx + Math.cos(r.heading_rad) * 12;
      const hy = ry - Math.sin(r.heading_rad) * 12;
      const focus = several && entry.id === focusId;
      parts.push(
        `<g>` +
          (focus
            ? `<circle class="robot-focus" cx="${n(rx)}" cy="${n(ry)}" r="17"/>`
            : "") +
          `<circle class="robot robot-c${i % 6}${r.emergency ? " robot-estop" : ""}" cx="${n(rx)}" cy="${n(ry)}" r="12"/>` +
          `<line class="robot-heading" x1="${n(rx)}" y1="${n(ry)}" x2="${n(hx)}" y2="${n(hy)}"/>` +
          (several
            ? `<text class="robot-label" x="${n(rx)}" y="${n(ry - 20)}" text-anchor="middle">` +
              `${ZG.escapeHtml(entry.id)}${r.emergency ? " (e-stop)" : ""}</text>`
            : "") +
          `<title>${ZG.escapeHtml(entry.id)} at (${r.x.toFixed(2)}, ${r.y.toFixed(2)}) mode ${ZG.escapeHtml(r.mode)}</title></g>`,
      );
    });

    parts.push("</svg>");
    return parts.join("");
  };

  // ── Decision inspector ────────────────────────────────────────────────────

  /**
   * Observation age as a small SVG bar: the scale runs to twice the limit,
   * with a tick at the limit.  SVG attributes, not inline styles, because the
   * server's Content-Security-Policy forbids style="".
   */
  ZG.renderAgeBar = function (fresh) {
    const scale = fresh.limitMs * 2;
    const pct = (Math.max(0, Math.min(fresh.ageMs, scale)) / scale) * 100;
    return (
      `<svg class="agebar" viewBox="0 0 100 10" preserveAspectRatio="none" role="img" ` +
      `aria-label="observation age ${fresh.ageMs.toFixed(0)} of ${fresh.limitMs} ms">` +
      `<rect class="agebar-track" x="0" y="2" width="100" height="6" rx="3"/>` +
      `<rect class="agebar-fill ${fresh.state}" x="0" y="2" width="${pct.toFixed(1)}" height="6" rx="3"/>` +
      `<line class="agebar-limit" x1="50" y1="0" x2="50" y2="10" vector-effect="non-scaling-stroke"/></svg>` +
      `<div class="agebar-caption"><span>0 ms</span><span>limit ${fresh.limitMs} ms</span>` +
      `<span>${scale} ms</span></div>`
    );
  };

  /**
   * One line per robot: its own verdict, reason and e-stop state.  Each line
   * can be chosen (data-robot) to show that robot's details below.
   */
  ZG.renderRoster = function (snapshot, focusId) {
    const robots = ZG.robotsOf(snapshot);
    return (
      `<ul class="roster" aria-label="Robots">` +
      robots
        .map((entry, i) => {
          let v = ZG.verdictInfo(
            entry.decision ? entry.decision.verdict : null,
          );
          // Same rule as the single-robot view: a PERMIT on stale or unhealthy data is not shown as go.
          if (
            v.tone === "go" &&
            !ZG.overallState(ZG.focusSnapshot(snapshot, entry.id)).go
          ) {
            v = { label: "HOLD", tone: "unknown" };
          }
          const reason =
            entry.decision && entry.decision.reasons.length
              ? entry.decision.reasons[0]
              : "";
          const e = entry.robot.emergency;
          const cause = ZG.stopCause(snapshot, entry);
          // A real button for the e-stop, so the row itself is not role="button" (a button
          // inside a button is unreachable for assistive technology).
          return (
            `<li class="roster-item${entry.id === focusId ? " selected" : ""}" data-robot="${ZG.escapeHtml(entry.id)}" ` +
            `tabindex="0" aria-current="${entry.id === focusId}">` +
            `<span class="robot-dot robot-c${i % 6}"></span>` +
            `<span class="roster-id">${ZG.escapeHtml(entry.id)}</span>` +
            `<span class="pill tone-${v.tone}">${v.label}</span>` +
            `<span class="roster-reason">${ZG.escapeHtml(reason)}</span>` +
            `<button type="button" class="btn btn-danger btn-small roster-estop" data-estop="${ZG.escapeHtml(entry.id)}" ` +
            `aria-label="Emergency stop ${ZG.escapeHtml(entry.id)} only">E-stop</button>` +
            `<span class="roster-cause cause-${cause.kind}">${ZG.escapeHtml(cause.label)}</span>` +
            `<span class="roster-flag${e ? " flag-bad" : ""}">${e ? "E-STOP LATCHED" : ""}</span></li>`
          );
        })
        .join("") +
      "</ul>"
    );
  };
  /** The robot to show: `wanted` when this snapshot has it, otherwise the first robot. */
  ZG.pickRobot = function (snapshot, wanted) {
    const robots = ZG.robotsOf(snapshot);
    return (robots.find((r) => r.id === wanted) || robots[0]).id;
  };
  /**
   * Which robot the per-robot buttons (stale observation, localization fault,
   * emergency stop, clear emergency) act on.  Empty for a one-robot session.
   */
  ZG.faultTargetText = function (snapshot, focusId) {
    if (ZG.robotsOf(snapshot).length < 2) return "";
    return (
      `Stale observation, localization fault, emergency stop and clear emergency act on ` +
      `${ZG.pickRobot(snapshot, focusId)} only. Choose another robot in the Robots list to change that.`
    );
  };
  ZG.renderInspector = function (meta, fullSnapshot, focusId) {
    const several = ZG.robotsOf(fullSnapshot).length > 1;
    const snapshot = ZG.focusSnapshot(fullSnapshot, focusId);
    const d = snapshot.decision;
    const v = ZG.verdictInfo(d ? d.verdict : null);
    const overall = ZG.overallState(snapshot);
    const fresh = ZG.observationState(snapshot);
    const obs = (snapshot.observations || [])[0];
    const out = [];
    if (several) {
      out.push('<h3 class="section-title">Robots</h3>');
      const counts = ZG.robotCounts(fullSnapshot);
      out.push(
        `<p class="hint roster-counts">${counts.stopped} stopped, ${counts.moving} moving` +
          `${counts.other ? `, ${counts.other} holding or arrived` : ""}</p>`,
      );
      out.push(ZG.renderRoster(fullSnapshot, snapshot.robot.id));
      out.push(
        `<h3 class="section-title">Details for ${ZG.escapeHtml(snapshot.robot.id)}</h3>`,
      );
    }

    out.push(
      `<div class="verdict-hero tone-${v.tone}"><span class="verdict-label">${v.label}</span>` +
        `<span class="verdict-text">${ZG.escapeHtml(v.text)}</span></div>`,
    );
    out.push(
      `<div class="overall ${overall.go ? "overall-go" : "overall-hold"}">${ZG.escapeHtml(overall.text)}</div>`,
    );

    if (d) {
      if (d.reasons.length) {
        out.push(
          '<ul class="reasons">' +
            d.reasons
              .map(
                (code) =>
                  `<li><code>${ZG.escapeHtml(code)}</code><span>${ZG.escapeHtml(ZG.reasonText(code))}</span></li>`,
              )
              .join("") +
            "</ul>",
        );
      } else {
        out.push('<p class="all-clear">All policy checks passed.</p>');
      }
      out.push(`<p class="explanation">${ZG.escapeHtml(d.explanation)}</p>`);
    }

    out.push('<h3 class="section-title">Observation</h3>');
    out.push(
      `<p class="obs-line"><span class="badge badge-${fresh.state}">${fresh.text}</span> `,
    );
    if (fresh.ageMs === null) {
      out.push("no observation was available for this step</p>");
    } else {
      out.push(
        `<span>age ${fresh.ageMs.toFixed(0)} ms / limit ${fresh.limitMs} ms</span></p>`,
      );
      out.push(ZG.renderAgeBar(fresh));
    }

    const facts = (rows) => `<dl class="facts">${rows.join("")}</dl>`;
    const fact = (k, val, cls) =>
      `<dt>${k}</dt><dd${cls ? ` class="${cls}"` : ""}>${ZG.escapeHtml(val)}</dd>`;

    if (obs) {
      out.push(
        facts([
          fact("source", obs.source),
          fact(
            "confidence",
            `${obs.confidence.toFixed(2)} (min ${snapshot.limits.min_confidence})`,
          ),
          fact("detections", obs.detections),
        ]),
      );
    }

    const r = snapshot.robot;
    out.push('<h3 class="section-title">Robot</h3>');
    out.push(
      facts([
        fact("robot", snapshot.robot.id || "robot-01"),
        fact("position", `(${r.x.toFixed(2)}, ${r.y.toFixed(2)})`),
        fact("mode", r.mode),
        fact(
          "localization",
          r.localization_valid ? "valid" : "INVALID",
          r.localization_valid ? "" : "flag-bad",
        ),
        fact(
          "emergency latch",
          r.emergency ? "LATCHED" : "clear",
          r.emergency ? "flag-bad" : "",
        ),
        fact("step", snapshot.step),
        fact("sim time", `${snapshot.sim_time_ms.toFixed(0)} ms`),
        fact("status", snapshot.status),
      ]),
    );

    out.push('<h3 class="section-title">Decision and policy</h3>');
    const rows = [];
    if (d) {
      rows.push(fact("action", d.action_id, "mono"));
      rows.push(fact("decision", d.decision_id, "mono"));
      rows.push(fact("executed", d.executed ? "yes (permit used)" : "no"));
    }
    rows.push(fact("policy", `${meta.policy.id} v${meta.policy.version}`));
    rows.push(fact("policy hash", meta.policy.hash, "mono"));
    out.push(facts(rows));
    return out.join("");
  };

  // ── Session summary ───────────────────────────────────────────────────────

  /** Count the verdicts across the session's history. */
  ZG.summarize = function (history) {
    const counts = {
      steps: 0,
      PERMIT: 0,
      STOP_REQUESTED: 0,
      REJECT: 0,
      INDETERMINATE: 0,
    };
    // One decision per robot per step.
    for (const s of history) {
      for (const entry of ZG.robotsOf(s)) {
        if (!entry.decision) continue;
        counts.steps += 1;
        if (entry.decision.verdict in counts)
          counts[entry.decision.verdict] += 1;
      }
    }
    return counts;
  };

  ZG.renderSummary = function (history) {
    const c = ZG.summarize(history);
    const tile = (value, label, tone) =>
      `<div class="stat${tone ? " tone-" + tone : ""}"><span class="stat-value">${value}</span>` +
      `<span class="stat-label">${label}</span></div>`;
    return [
      tile(c.steps, "decisions", ""),
      tile(c.PERMIT, "permit", "go"),
      tile(c.STOP_REQUESTED, "stop", "stop"),
      tile(c.REJECT, "reject", "reject"),
      tile(c.INDETERMINATE, "unknown", "unknown"),
    ].join("");
  };

  // ── Timeline ──────────────────────────────────────────────────────────────

  /** Newest first.  Each row carries data-index for click-to-replay. */
  ZG.renderTimeline = function (history, selectedIndex) {
    const rows = [];
    for (let i = history.length - 1; i >= 0; i -= 1) {
      const s = history[i];
      const robots = ZG.robotsOf(s);
      const events = (s.events || []).join(" · ");
      // One pill per robot when there are several, each with the robot's ID.
      let verdictCell;
      let reason;
      if (robots.length > 1) {
        verdictCell =
          `<span class="verdict-cell pills">` +
          robots
            .map((r) => {
              const rv = ZG.verdictInfo(r.decision ? r.decision.verdict : null);
              return `<span class="pill tone-${rv.tone}">${ZG.escapeHtml(r.id)} ${rv.label}</span>`;
            })
            .join("") +
          "</span>";
        reason = robots
          .filter((r) => r.decision && r.decision.reasons.length)
          .map((r) => `${r.id}: ${r.decision.reasons[0]}`)
          .join(" · ");
      } else {
        const v = ZG.verdictInfo(s.decision ? s.decision.verdict : null);
        verdictCell = `<span class="verdict-cell pill tone-${v.tone}">${v.label}</span>`;
        reason =
          s.decision && s.decision.reasons.length ? s.decision.reasons[0] : "";
      }
      rows.push(
        `<li data-index="${i}" class="${i === selectedIndex ? "selected" : ""}" tabindex="0">` +
          `<span class="step">step ${s.step}</span>` +
          verdictCell +
          `<span class="reason">${ZG.escapeHtml(reason)}</span>` +
          `<span class="events">${ZG.escapeHtml(events)}</span></li>`,
      );
    }
    return rows.join("");
  };

  // ── Labs mode ─────────────────────────────────────────────────────────────
  /**
   * Evaluate a lab checklist against the session history (pure).
   * Each item has { id, text, when } where `when` may hold:
   *   verdict  - the decision verdict to look for
   *   reason   - a reason code that must be among the decision's reasons
   *              (missing = any reason)
   *   robot    - only this robot's decisions count (optional; missing = any robot)
   *   steps    - [first, last] snapshot step range, both inclusive (optional)
   *   count    - how many matching decisions are needed: a number n, or the text
   *              "count>=n" / ">=n" (default 1)
   * Returns [{ id, text, done, matches }].
   */
  ZG.evalChecklist = function (items, history) {
    const need = (when) => {
      if (when.count === undefined || when.count === null) return 1;
      const m = /(\d+)\s*$/.exec(String(when.count));
      return m ? Math.max(1, Number(m[1])) : 1;
    };
    return (items || []).map((item) => {
      const when = item.when || {};
      let matches = 0;
      for (const s of history || []) {
        for (const entry of ZG.robotsOf(s)) {
          const d = entry.decision;
          if (!d) continue;
          if (when.robot && entry.id !== when.robot) continue;
          if (when.verdict && d.verdict !== when.verdict) continue;
          if (when.reason && !(d.reasons || []).includes(when.reason)) continue;
          if (
            Array.isArray(when.steps) &&
            (s.step < when.steps[0] || s.step > when.steps[1])
          )
            continue;
          matches += 1;
        }
      }
      return {
        id: item.id,
        text: item.text,
        done: matches >= need(when),
        matches,
      };
    });
  };
  /** Checklist as a list; every state has a text label, not only a colour. */
  ZG.renderChecklist = function (results) {
    if (!results.length)
      return '<p class="hint">This lab has no checklist for the dashboard.</p>';
    return (
      '<ul class="checklist">' +
      results
        .map(
          (r) =>
            `<li class="check ${r.done ? "check-done" : "check-todo"}" data-check="${ZG.escapeHtml(r.id)}">` +
            `<span class="check-state">${r.done ? "done" : "not yet"}</span>` +
            `<span class="check-text">${ZG.escapeHtml(r.text)}</span></li>`,
        )
        .join("") +
      "</ul>"
    );
  };
  /** Page links for one lab (from codelabs/site/pages.json). */
  ZG.renderLabPages = function (pages) {
    return (
      '<ol class="lab-pages">' +
      (pages || [])
        .map(
          (p) =>
            `<li><a href="/codelabs/${ZG.escapeHtml(p.file)}" target="_blank" rel="noopener">${ZG.escapeHtml(p.title)}</a></li>`,
        )
        .join("") +
      "</ol>"
    );
  };
  /** Lab picker options grouped by level, in teaching order. */
  ZG.renderLabOptions = function (labs) {
    const order = [
      "newbie",
      "beginner",
      "intermediate",
      "advanced",
      "capstone",
    ];
    return order
      .map((level) => {
        const group = (labs || []).filter((l) => l.level === level);
        if (!group.length) return "";
        const name = level.charAt(0).toUpperCase() + level.slice(1);
        return (
          `<optgroup label="${name}">` +
          group
            .map(
              (l) =>
                `<option value="${ZG.escapeHtml(l.id)}">Lab ${ZG.escapeHtml(l.id)}: ${ZG.escapeHtml(l.title)}</option>`,
            )
            .join("") +
          "</optgroup>"
        );
      })
      .join("");
  };
  if (typeof module !== "undefined" && module.exports)
    module.exports = ZG; // Node tests
  else root.ZG = ZG; // browser
})(typeof window !== "undefined" ? window : globalThis);
