#include "html_map.hpp"

#include <sstream>
#include <vector>

namespace rescue {

namespace {

std::string build_nodes_array(const AnalysisResult& r) {
    std::ostringstream o;
    o << "[";
    for (size_t i = 0; i < r.scan.files.size(); ++i) {
        const auto& f = r.scan.files[i];
        const auto& m = r.metrics[i];
        if (i) o << ",";
        o << "{\"id\":\"" << escape_json(f.relative_path) << "\""
          << ",\"label\":\"" << escape_json(fs::path(f.relative_path).filename().string()) << "\""
          << ",\"header\":" << (f.is_header ? "true" : "false")
          << ",\"loc\":" << m.loc
          << ",\"fanIn\":" << m.fan_in
          << ",\"fanOut\":" << m.fan_out
          << ",\"complexity\":" << m.max_complexity
          << ",\"functions\":" << m.function_count
          << ",\"risk\":" << static_cast<int>(m.risk)
          << ",\"todos\":" << f.todos.size() << "}";
    }
    o << "]";
    return o.str();
}

std::string build_links_array(const AnalysisResult& r) {
    std::ostringstream o;
    o << "[";
    bool first = true;
    for (const auto& f : r.scan.files) {
        for (const auto& dep : f.dependencies) {
            if (!first) o << ",";
            first = false;
            o << "{\"source\":\"" << escape_json(f.relative_path) << "\",\"target\":\""
              << escape_json(dep) << "\"}";
        }
    }
    o << "]";
    return o.str();
}

}  // namespace

std::string render_html_map(const AnalysisResult& r) {
    const std::string nodes = build_nodes_array(r);
    const std::string links = build_links_array(r);

    std::ostringstream o;
    o << R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>HyperonX Rescue - Architecture Map</title>
<style>
  :root {
    --bg: #0b0f14; --panel: #121821; --line: #1f2a37; --text: #e6edf3;
    --muted: #8b98a5; --accent: #3fb950; --warn: #d29922; --danger: #f85149;
  }
  * { box-sizing: border-box; }
  html, body { margin: 0; height: 100%; background: var(--bg); color: var(--text);
    font-family: ui-monospace, "SF Mono", Menlo, Consolas, monospace; }
  #app { display: flex; height: 100vh; }
  #sidebar { width: 320px; background: var(--panel); border-right: 1px solid var(--line);
    padding: 16px; overflow-y: auto; flex-shrink: 0; }
  #stage { flex: 1; position: relative; overflow: hidden; }
  canvas { display: block; cursor: grab; }
  canvas:active { cursor: grabbing; }
  h1 { font-size: 15px; margin: 0 0 4px; letter-spacing: .5px; }
  .sub { color: var(--muted); font-size: 11px; margin-bottom: 16px; }
  .stat { display: flex; justify-content: space-between; font-size: 12px;
    padding: 5px 0; border-bottom: 1px dashed var(--line); }
  .stat b { color: var(--text); }
  .health { font-size: 34px; font-weight: 700; margin: 8px 0; }
  .bar { height: 8px; border-radius: 4px; background: var(--line); overflow: hidden; margin-bottom: 16px; }
  .bar > i { display: block; height: 100%; }
  .section { font-size: 11px; text-transform: uppercase; color: var(--muted);
    letter-spacing: 1px; margin: 18px 0 8px; }
  .hot { font-size: 11px; padding: 6px 8px; border: 1px solid var(--line); border-radius: 6px;
    margin-bottom: 6px; cursor: pointer; transition: background .12s; }
  .hot:hover { background: #1b2431; }
  .hot .p { color: var(--accent); word-break: break-all; }
  .hot .r { color: var(--muted); margin-top: 2px; }
  .badge { display: inline-block; font-size: 10px; padding: 1px 6px; border-radius: 10px;
    margin-left: 6px; vertical-align: middle; }
  #detail { position: absolute; right: 16px; bottom: 16px; width: 300px; background: var(--panel);
    border: 1px solid var(--line); border-radius: 8px; padding: 14px; font-size: 12px;
    display: none; box-shadow: 0 8px 30px rgba(0,0,0,.5); }
  #detail h3 { margin: 0 0 8px; font-size: 13px; word-break: break-all; }
  #detail .kv { display: flex; justify-content: space-between; padding: 3px 0; color: var(--muted); }
  #detail .kv span:last-child { color: var(--text); }
  .legend { position: absolute; top: 16px; left: 16px; font-size: 11px; color: var(--muted);
    background: rgba(18,24,33,.85); padding: 8px 12px; border-radius: 6px; border: 1px solid var(--line); }
  .legend i { display: inline-block; width: 9px; height: 9px; border-radius: 50%; margin-right: 6px; }
</style>
</head>
<body>
<div id="app">
  <aside id="sidebar">
    <h1>HYPERONX RESCUE</h1>
    <div class="sub" id="subtitle"></div>
    <div class="section">System Health</div>
    <div class="health" id="health">--</div>
    <div class="bar"><i id="healthbar"></i></div>
    <div id="stats"></div>
    <div class="section">Hotspots (fix first)</div>
    <div id="hotspots"></div>
    <div class="section">Controls</div>
    <div class="sub" style="line-height:1.7">
      Drag nodes &middot; scroll to zoom &middot; click a node for detail<br>
      Red = high risk &middot; amber = medium &middot; green = low
    </div>
  </aside>
  <div id="stage">
    <canvas id="cv"></canvas>
    <div class="legend">
      <div><i style="background:#f85149"></i>risk &ge; 55</div>
      <div><i style="background:#d29922"></i>risk 30&ndash;54</div>
      <div><i style="background:#3fb950"></i>risk &lt; 30</div>
    </div>
    <div id="detail"></div>
  </div>
</div>
<script>
const NODES = )HTML" << nodes << R"HTML(;
const LINKS = )HTML" << links << R"HTML(;
const HEALTH = )HTML" << static_cast<int>(r.health_score) << R"HTML(;

// ---- sidebar ----
document.getElementById('subtitle').textContent = ")HTML" << escape_json(r.scan.project_name + " / " + build_system_name(r.scan.build_system)) << R"HTML(";
const health = HEALTH;
const hEl = document.getElementById('health');
hEl.textContent = health + '/100';
hEl.style.color = health >= 70 ? '#3fb950' : health >= 40 ? '#d29922' : '#f85149';
const hb = document.getElementById('healthbar');
hb.style.width = Math.max(2, health) + '%';
hb.style.background = hEl.style.color;

const stats = [
  ['Files', )HTML" << r.scan.total_files << R"HTML(],
  ['Functions', )HTML" << r.scan.total_functions << R"HTML(],
  ['Lines of code', )HTML" << r.scan.total_loc << R"HTML(],
  ['Include edges', )HTML" << r.total_edges << R"HTML(],
  ['Hotspots', )HTML" << r.hotspots.size() << R"HTML(],
  ['Cycles', )HTML" << r.cycles.size() << R"HTML(],
];
document.getElementById('stats').innerHTML = stats.map(([k,v]) =>
  `<div class="stat"><span>${k}</span><b>${v}</b></div>`).join('');

const hotEl = document.getElementById('hotspots');

// Hotspot list from node data sorted by risk.
const hotNodes = NODES.filter(n => n.risk >= 55).sort((a,b) => b.risk - a.risk).slice(0, 12);
hotEl.innerHTML = hotNodes.length
  ? hotNodes.map(n => `<div class="hot" data-id="${n.id}"><div class="p">${n.label}<span class="badge" style="background:#f8514933;color:#f85149">${n.risk}</span></div><div class="r">${n.id}</div></div>`).join('')
  : '<div class="sub">No high-risk files. Good sign.</div>';

// ---- canvas graph ----
const cv = document.getElementById('cv');
const ctx = cv.getContext('2d');
const stage = document.getElementById('stage');
let W = 0, H = 0, DPR = window.devicePixelRatio || 1;
function resize() {
  W = stage.clientWidth; H = stage.clientHeight;
  cv.width = W * DPR; cv.height = H * DPR;
  cv.style.width = W + 'px'; cv.style.height = H + 'px';
  ctx.setTransform(DPR, 0, 0, DPR, 0, 0);
}
resize();
window.addEventListener('resize', resize);

const idx = {};
NODES.forEach((n, i) => {
  idx[n.id] = i;
  const angle = (i / Math.max(1, NODES.length)) * Math.PI * 2;
  const radius = 120 + (i % 7) * 40;
  n.x = W/2 + Math.cos(angle) * radius;
  n.y = H/2 + Math.sin(angle) * radius;
  n.vx = 0; n.vy = 0;
  n.r = 5 + Math.min(18, Math.sqrt(n.loc) * 0.7);
  n.color = n.risk >= 55 ? '#f85149' : n.risk >= 30 ? '#d29922' : '#3fb950';
});
const EDGES = LINKS.filter(l => idx[l.source] !== undefined && idx[l.target] !== undefined)
  .map(l => ({a: idx[l.source], b: idx[l.target]}));

let view = {x: 0, y: 0, k: 1};
let dragging = null, panning = false, last = null, hover = null, selected = null;

function step() {
  // repulsion
  for (let i = 0; i < NODES.length; i++) {
    for (let j = i+1; j < NODES.length; j++) {
      const a = NODES[i], b = NODES[j];
      let dx = a.x - b.x, dy = a.y - b.y;
      let d2 = dx*dx + dy*dy || 0.01;
      let d = Math.sqrt(d2);
      if (d < 400) {
        const f = 900 / d2;
        const fx = (dx/d) * f, fy = (dy/d) * f;
        a.vx += fx; a.vy += fy; b.vx -= fx; b.vy -= fy;
      }
    }
  }
  // springs
  for (const e of EDGES) {
    const a = NODES[e.a], b = NODES[e.b];
    let dx = b.x - a.x, dy = b.y - a.y;
    let d = Math.sqrt(dx*dx + dy*dy) || 0.01;
    const target = 90;
    const f = (d - target) * 0.02;
    const fx = (dx/d) * f, fy = (dy/d) * f;
    a.vx += fx; a.vy += fy; b.vx -= fx; b.vy -= fy;
  }
  // centering + integrate
  for (const n of NODES) {
    n.vx += (W/2 - n.x) * 0.0015;
    n.vy += (H/2 - n.y) * 0.0015;
    n.vx *= 0.86; n.vy *= 0.86;
    if (n !== dragging) { n.x += n.vx; n.y += n.vy; }
  }
}

function draw() {
  ctx.clearRect(0, 0, W, H);
  ctx.save();
  ctx.translate(view.x, view.y);
  ctx.scale(view.k, view.k);

  ctx.strokeStyle = 'rgba(90,120,150,0.22)';
  ctx.lineWidth = 1;
  for (const e of EDGES) {
    const a = NODES[e.a], b = NODES[e.b];
    const hot = selected && (a.id === selected || b.id === selected);
    ctx.strokeStyle = hot ? 'rgba(63,185,80,0.9)' : 'rgba(90,120,150,0.22)';
    ctx.beginPath(); ctx.moveTo(a.x, a.y); ctx.lineTo(b.x, b.y); ctx.stroke();
  }
  for (const n of NODES) {
    const active = n === hover || n.id === selected;
    ctx.beginPath();
    ctx.arc(n.x, n.y, n.r * (active ? 1.25 : 1), 0, Math.PI*2);
    ctx.fillStyle = n.color;
    ctx.globalAlpha = n.risk >= 55 ? 0.95 : 0.8;
    ctx.fill();
    ctx.globalAlpha = 1;
    if (active) {
      ctx.strokeStyle = '#e6edf3'; ctx.lineWidth = 2; ctx.stroke();
    }
    if (view.k > 0.7 || active) {
      ctx.fillStyle = active ? '#e6edf3' : 'rgba(200,215,230,0.75)';
      ctx.font = (11 / view.k) + 'px ui-monospace, monospace';
      ctx.fillText(n.label, n.x + n.r + 3, n.y + 3);
    }
  }
  ctx.restore();
  step();
  requestAnimationFrame(draw);
}

function nodeAt(mx, my) {
  const x = (mx - view.x) / view.k, y = (my - view.y) / view.k;
  for (let i = NODES.length - 1; i >= 0; i--) {
    const n = NODES[i];
    const dx = n.x - x, dy = n.y - y;
    if (dx*dx + dy*dy <= (n.r + 3)*(n.r + 3)) return n;
  }
  return null;
}

cv.addEventListener('mousemove', e => {
  const rect = cv.getBoundingClientRect();
  const mx = e.clientX - rect.left, my = e.clientY - rect.top;
  if (dragging) { dragging.x = (mx - view.x)/view.k; dragging.y = (my - view.y)/view.k; }
  else if (panning && last) { view.x += mx - last.x; view.y += my - last.y; }
  last = {x: mx, y: my};
  hover = nodeAt(mx, my);
  cv.style.cursor = hover ? 'pointer' : (panning ? 'grabbing' : 'grab');
});
cv.addEventListener('mousedown', e => {
  const rect = cv.getBoundingClientRect();
  const n = nodeAt(e.clientX - rect.left, e.clientY - rect.top);
  if (n) dragging = n; else panning = true;
});
window.addEventListener('mouseup', e => {
  if (dragging && !dragging.moved) {}
  dragging = null; panning = false; last = null;
});
cv.addEventListener('click', e => {
  const rect = cv.getBoundingClientRect();
  const n = nodeAt(e.clientX - rect.left, e.clientY - rect.top);
  if (n) { selectNode(n.id); }
});
cv.addEventListener('wheel', e => {
  e.preventDefault();
  const rect = cv.getBoundingClientRect();
  const mx = e.clientX - rect.left, my = e.clientY - rect.top;
  const factor = e.deltaY < 0 ? 1.1 : 0.9;
  const nk = Math.max(0.2, Math.min(3, view.k * factor));
  view.x = mx - (mx - view.x) * (nk/view.k);
  view.y = my - (my - view.y) * (nk/view.k);
  view.k = nk;
}, {passive: false});

const detail = document.getElementById('detail');
function selectNode(id) {
  selected = id;
  const n = NODES.find(x => x.id === id);
  if (!n) return;
  detail.style.display = 'block';
  const riskColor = n.risk >= 55 ? '#f85149' : n.risk >= 30 ? '#d29922' : '#3fb950';
  detail.innerHTML = `
    <h3>${n.label}</h3>
    <div style="color:#8b98a5;font-size:11px;word-break:break-all;margin-bottom:10px">${n.id}</div>
    <div class="kv"><span>Type</span><span>${n.header ? 'header' : 'source'}</span></div>
    <div class="kv"><span>Risk</span><span style="color:${riskColor}">${n.risk}/100</span></div>
    <div class="kv"><span>Lines</span><span>${n.loc}</span></div>
    <div class="kv"><span>Functions</span><span>${n.functions}</span></div>
    <div class="kv"><span>Max complexity</span><span>${n.complexity}</span></div>
    <div class="kv"><span>Fan-in / Fan-out</span><span>${n.fanIn} / ${n.fanOut}</span></div>
    <div class="kv"><span>TODO markers</span><span>${n.todos}</span></div>
  `;
}
document.querySelectorAll('.hot').forEach(el => {
  if (el.dataset.id) el.addEventListener('click', () => selectNode(el.dataset.id));
});

draw();
</script>
</body>
</html>
)HTML";

    return o.str();
}

}  // namespace rescue
