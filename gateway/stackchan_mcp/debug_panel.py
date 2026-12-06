"""Zero-dependency, self-refreshing page for ``GET /debug/panel``.

Single file with inline HTML/CSS/JS; fetches ``/debug/status`` every 3 s and redraws.
Block colours: green = healthy, red = down, yellow = reconnecting (process up, session not connected). The page text is English.
"""

from __future__ import annotations

PANEL_HTML = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>StackChan status</title>
<style>
  body { font-family: -apple-system, sans-serif; margin: 16px;
         background: #111; color: #eee; }
  h1 { font-size: 18px; margin: 0 0 12px; }
  .blocks { display: flex; gap: 12px; flex-wrap: wrap; margin-bottom: 16px; }
  .block { flex: 1; min-width: 180px; border-radius: 10px; padding: 12px 14px;
           color: #fff; }
  .block .name { font-size: 13px; opacity: .85; }
  .block .value { font-size: 22px; font-weight: 700; margin-top: 4px; }
  .block .sub { font-size: 12px; opacity: .8; margin-top: 4px; }
  .ok   { background: #1d7a3e; }
  .err  { background: #a02c2c; }
  .warn { background: #a07a1d; color: #111; }
  table { border-collapse: collapse; width: 100%; margin-bottom: 16px;
          font-size: 13px; }
  th, td { border: 1px solid #333; padding: 6px 8px; text-align: left; }
  th { background: #1c1c1c; }
  td.ok-cell { color: #5fd38a; }
  td.err-cell { color: #ff7b7b; }
  .stale { color: #ff7b7b; font-weight: 700; }
  #updated { font-size: 12px; color: #888; margin-bottom: 12px; }
</style>
</head>
<body>
<h1>StackChan status</h1>
<div id="updated">Loading...</div>
<div class="blocks">
  <div class="block" id="blk-device"><div class="name">Device (ESP32)</div>
    <div class="value">—</div><div class="sub"></div></div>
  <div class="block" id="blk-gemini"><div class="name">Gemini session</div>
    <div class="value">—</div><div class="sub"></div></div>
  <div class="block" id="blk-wake"><div class="name">Wake gate</div>
    <div class="value">—</div><div class="sub"></div></div>
  <div class="block" id="blk-audio"><div class="name">Audio</div>
    <div class="value">—</div><div class="sub"></div></div>
</div>
<table id="tbl-counters">
  <tr><th>Count</th><th>Value</th><th>Count</th><th>Value</th></tr>
</table>
<h1>Recent tool calls</h1>
<table id="tbl-tools"><tr><th>Time</th><th>Tool</th><th>Result</th></tr></table>
<h1>Recent transcript</h1>
<table id="tbl-transcripts"><tr><th>Time</th><th>Text</th></tr></table>
<script>
function fmtTs(ts) {
  if (ts === null || ts === undefined) return "—";
  const d = new Date(ts * 1000);
  const hh = String(d.getHours()).padStart(2, "0");
  const mm = String(d.getMinutes()).padStart(2, "0");
  const ss = String(d.getSeconds()).padStart(2, "0");
  return hh + ":" + mm + ":" + ss;
}
function fmtAgo(ts, now) {
  if (ts === null || ts === undefined) return "—";
  const s = Math.max(0, Math.round(now - ts));
  if (s < 60) return s + " s ago";
  if (s < 3600) return Math.floor(s / 60) + " min ago";
  return Math.floor(s / 3600) + " h ago";
}
function fmtNum(v) {
  return v === null || v === undefined ? "—" : String(v);
}
function fmtTokenUsage(u) {
  if (!u) return "—";
  const parts = [
    "total=" + fmtNum(u.total_token_count),
    "prompt=" + fmtNum(u.prompt_token_count),
    "response=" + fmtNum(u.response_token_count),
    "tool=" + fmtNum(u.tool_use_prompt_token_count),
  ];
  if (u.updated_at) parts.push("updated=" + fmtTs(u.updated_at));
  return parts.join("; ");
}
function setBlock(id, cls, value, sub) {
  const el = document.getElementById(id);
  el.className = "block " + cls;
  el.querySelector(".value").textContent = value;
  el.querySelector(".sub").textContent = sub || "";
}
function esc(s) {
  const div = document.createElement("div");
  div.textContent = s;
  return div.innerHTML;
}
function render(st) {
  const now = st.generated_at;
  document.getElementById("updated").textContent =
    "Last refresh: " + fmtTs(now) + " (auto-refreshes every 3 s)";

  const dev = st.device;
  setBlock("blk-device",
    dev.connected ? "ok" : "err",
    dev.connected ? "Connected" : "Down",
    dev.connected
      ? (dev.device_id || "") + " since " + fmtTs(dev.connected_since)
      : "Last disconnect: " + fmtTs(dev.last_disconnect_at));

  const g = st.gemini;
  let gCls, gVal;
  if (g.connected) { gCls = "ok"; gVal = "Connected"; }
  else if (g.running) { gCls = "warn"; gVal = "Reconnecting"; }
  else { gCls = "err"; gVal = "Down"; }
  setBlock("blk-gemini", gCls, gVal,
    "Session #" + g.session_count +
    (g.last_error ? "; last error " + fmtTs(g.last_error.at) : ""));

  const w = st.wake_gate;
  setBlock("blk-wake",
    w.available ? "ok" : "err",
    w.available ? w.state : "Unavailable",
    w.last_wake_at ? "Last wake: " + fmtTs(w.last_wake_at) : "Not woken yet");

  const a = st.audio;
  const audioStale = a.last_device_audio_at !== null &&
    (now - a.last_device_audio_at) > 10;
  setBlock("blk-audio",
    a.last_device_audio_at === null ? "err" : (audioStale ? "warn" : "ok"),
    a.tts_active ? "TTS playing" : "Idle",
    "Device uplink audio: " + fmtAgo(a.last_device_audio_at, now));

  const counters = [
    ["Device disconnects", st.device.disconnect_count],
    ["1008 reconnects", g.reconnect_1008_count],
    ["Active drops", g.active_drops],
    ["Last active drop", fmtTs(g.last_active_drop_at)],
    ["Wakes", w.wake_count],
    ["Window closes", w.close_count],
    ["Keepalives sent", g.keepalive_count],
    ["Last keepalive", fmtTs(g.last_keepalive_at)],
    ["Keepalive", g.keepalive_running ? "running" : (g.keepalive_disabled_reason || "not running")],
    ["Last keepalive skip", g.last_keepalive_skip_reason || "—"],
    ["Token usage", fmtTokenUsage(g.token_usage)],
    ["Last error", g.last_error ? g.last_error.message : "—"],
  ];
  let html = "<tr><th>Count</th><th>Value</th><th>Count</th><th>Value</th></tr>";
  for (let i = 0; i < counters.length; i += 2) {
    const a1 = counters[i], a2 = counters[i + 1];
    html += "<tr><td>" + esc(String(a1[0])) + "</td><td>" +
      esc(String(a1[1])) + "</td>";
    html += a2
      ? "<td>" + esc(String(a2[0])) + "</td><td>" + esc(String(a2[1])) + "</td></tr>"
      : "<td></td><td></td></tr>";
  }
  document.getElementById("tbl-counters").innerHTML = html;

  let tools = "<tr><th>Time</th><th>Tool</th><th>Result</th></tr>";
  for (const t of st.recent.tool_calls) {
    tools += "<tr><td>" + fmtTs(t.at) + "</td><td>" + esc(t.name) + "</td>" +
      (t.ok ? '<td class="ok-cell">ok</td>'
            : '<td class="err-cell">' + esc(t.error || "error") + "</td>") +
      "</tr>";
  }
  document.getElementById("tbl-tools").innerHTML = tools;

  let trs = "<tr><th>Time</th><th>Text</th></tr>";
  for (const t of st.recent.transcripts) {
    trs += "<tr><td>" + fmtTs(t.at) + "</td><td>" + esc(t.text) + "</td></tr>";
  }
  document.getElementById("tbl-transcripts").innerHTML = trs;
}
async function tick() {
  try {
    const resp = await fetch("/debug/status", { cache: "no-store" });
    render(await resp.json());
  } catch (e) {
    document.getElementById("updated").innerHTML =
      '<span class="stale">Gateway not responding: ' + esc(String(e)) + "</span>";
  }
}
tick();
setInterval(tick, 3000);
</script>
</body>
</html>
"""
