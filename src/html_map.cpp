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
        if (i)
            o << ",";
        o << "{\"id\":\"" << escape_json(f.relative_path) << "\""
          << ",\"label\":\"" << escape_json(fs::path(f.relative_path).filename().string()) << "\""
          << ",\"header\":" << (f.is_header ? "true" : "false") << ",\"loc\":" << m.loc
          << ",\"fanIn\":" << m.fan_in << ",\"fanOut\":" << m.fan_out
          << ",\"complexity\":" << m.max_complexity << ",\"avgComplexity\":" << m.avg_complexity
          << ",\"functions\":" << m.function_count << ",\"nesting\":" << m.max_nesting
          << ",\"commentRatio\":" << m.comment_ratio
          << ",\"guarded\":" << (m.guarded ? "true" : "false")
          << ",\"risk\":" << static_cast<int>(m.risk) << ",\"todos\":" << f.todos.size() << "}";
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
            if (!first)
                o << ",";
            first = false;
            o << "{\"source\":\"" << escape_json(f.relative_path) << "\",\"target\":\""
              << escape_json(dep) << "\"}";
        }
    }
    o << "]";
    return o.str();
}

std::string build_findings_array(const AnalysisResult& r) {
    std::ostringstream o;
    o << "[";
    bool first = true;
    for (const auto& f : r.findings) {
        if (!first)
            o << ",";
        first = false;
        o << "{\"rule\":\"" << escape_json(f.rule) << "\",\"severity\":\""
          << escape_json(f.severity) << "\",\"message\":\"" << escape_json(f.message)
          << "\",\"path\":\"" << escape_json(f.path) << "\",\"line\":" << f.line << "}";
    }
    o << "]";
    return o.str();
}

// Buckets: 0:1, 1:2-5, 2:6-10, 3:11-20, 4:21-40, 5:41+
std::string build_histogram(const AnalysisResult& r) {
    std::ostringstream o;
    o << "[";
    for (int b = 0; b < 6; ++b) {
        auto it = r.complexity_histogram.find(std::to_string(b));
        int count = it == r.complexity_histogram.end() ? 0 : it->second;
        if (b)
            o << ",";
        o << count;
    }
    o << "]";
    return o.str();
}

} // namespace

std::string render_html_map(const AnalysisResult& r) {
    const std::string nodes = build_nodes_array(r);
    const std::string links = build_links_array(r);
    const std::string findings = build_findings_array(r);
    const std::string histogram = build_histogram(r);
    const std::string subtitle =
        escape_json(r.scan.project_name + " / " + build_system_name(r.scan.build_system));

    std::ostringstream o;
    o << R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>HyperonX Rescue - Architecture Report</title>
<style>
  :root {
    --bg: #0b0f14; --panel: #121821; --panel2: #0e141c; --line: #1f2a37; --text: #e6edf3;
    --muted: #8b98a5; --accent: #3fb950; --warn: #d29922; --danger: #f85149; --info: #58a6ff;
  }
  * { box-sizing: border-box; }
  html, body { margin: 0; height: 100%; background: var(--bg); color: var(--text);
    font-family: ui-monospace, "SF Mono", Menlo, Consolas, monospace; font-size: 13px; }
  #app { display: flex; height: 100vh; }
  #sidebar { width: 340px; background: var(--panel); border-right: 1px solid var(--line);
    padding: 16px; overflow-y: auto; flex-shrink: 0; }
  #stage { flex: 1; position: relative; overflow: hidden; display: flex; flex-direction: column; }
  .viewport { flex: 1; position: relative; overflow: hidden; }
  canvas { display: block; cursor: grab; }
  canvas:active { cursor: grabbing; }
  h1 { font-size: 15px; margin: 0 0 2px; letter-spacing: .6px; }
  .sub { color: var(--muted); font-size: 11px; margin-bottom: 14px; }
  .stat { display: flex; justify-content: space-between; font-size: 12px;
    padding: 5px 0; border-bottom: 1px dashed var(--line); }
  .health { font-size: 34px; font-weight: 700; margin: 8px 0 4px; }
  .bar { height: 8px; border-radius: 4px; background: var(--line); overflow: hidden; margin-bottom: 12px; }
  .bar > i { display: block; height: 100%; transition: width .4s; }
  .section { font-size: 11px; text-transform: uppercase; color: var(--muted);
    letter-spacing: 1px; margin: 16px 0 8px; }
  .tabs { display: flex; gap: 4px; padding: 10px 14px; border-bottom: 1px solid var(--line);
    background: var(--panel2); }
  .tab { padding: 6px 12px; border-radius: 6px; cursor: pointer; color: var(--muted);
    font-size: 12px; user-select: none; }
  .tab:hover { color: var(--text); background: #1b2431; }
  .tab.active { background: #1f2a37; color: var(--text); }
  #search { margin-top: 4px; width: 100%; padding: 7px 9px; border-radius: 6px;
    border: 1px solid var(--line); background: var(--panel2); color: var(--text);
    font-family: inherit; font-size: 12px; }
  #search:focus { outline: none; border-color: var(--info); }
  .hot { font-size: 11px; padding: 6px 8px; border: 1px solid var(--line); border-radius: 6px;
    margin-bottom: 6px; cursor: pointer; transition: background .12s; }
  .hot:hover { background: #1b2431; }
  .hot .p { color: var(--accent); word-break: break-all; }
  .hot .r { color: var(--muted); margin-top: 2px; font-size: 10px; }
  .badge { display: inline-block; font-size: 10px; padding: 1px 6px; border-radius: 10px;
    margin-left: 6px; vertical-align: middle; }
  #detail { position: absolute; right: 16px; bottom: 16px; width: 320px; background: var(--panel);
    border: 1px solid var(--line); border-radius: 8px; padding: 14px; font-size: 12px;
    display: none; box-shadow: 0 8px 30px rgba(0,0,0,.6); z-index: 5; }
  #detail h3 { margin: 0 0 6px; font-size: 13px; word-break: break-all; }
  #detail .kv { display: flex; justify-content: space-between; padding: 3px 0; color: var(--muted); }
  #detail .kv span:last-child { color: var(--text); }
  #detail .close { position: absolute; top: 10px; right: 12px; cursor: pointer; color: var(--muted); }
  .legend { position: absolute; top: 12px; left: 12px; font-size: 11px; color: var(--muted);
    background: rgba(18,24,33,.9); padding: 8px 12px; border-radius: 6px; border: 1px solid var(--line); }
  .legend i { display: inline-block; width: 9px; height: 9px; border-radius: 50%; margin-right: 6px; }
  .tablewrap { flex: 1; overflow: auto; display: none; }
  table { width: 100%; border-collapse: collapse; font-size: 12px; }
  th { position: sticky; top: 0; background: var(--panel2); text-align: left; padding: 9px 12px;
    color: var(--muted); font-weight: 500; border-bottom: 1px solid var(--line); cursor: pointer;
    user-select: none; white-space: nowrap; }
  th:hover { color: var(--text); }
  td { padding: 7px 12px; border-bottom: 1px solid #161e28; }
  tr:hover td { background: #131b25; }
  .sev { padding: 1px 7px; border-radius: 10px; font-size: 10px; }
  .sev.error { background: #f8514922; color: #f85149; }
  .sev.warning { background: #d2992222; color: #d29922; }
  .sev.note { background: #58a6ff22; color: #58a6ff; }
  .chartbox { padding: 20px; }
  .chartrow { display: flex; align-items: center; gap: 10px; margin-bottom: 10px; }
  .chartlabel { width: 80px; color: var(--muted); font-size: 11px; text-align: right; }
  .chartbar { height: 22px; border-radius: 4px; min-width: 2px; transition: width .3s; }
  .chartval { font-size: 11px; color: var(--muted); }
  .empty { padding: 30px; text-align: center; color: var(--muted); }
  .btn { font-family: inherit; font-size: 11px; background: #1f2a37; color: var(--text);
    border: 1px solid var(--line); border-radius: 6px; padding: 5px 10px; cursor: pointer; }
  .btn:hover { border-color: var(--info); }
</style>
</head>
<body>
<div id="app">
  <aside id="sidebar">
    <h1>HYPERONX RESCUE</h1>
    <div class="sub">)HTML"
      << subtitle << R"HTML(</div>
    <div class="section">System Health</div>
    <div class="health" id="health">--</div>
    <div class="bar"><i id="healthbar"></i></div>
    <div id="stats"></div>
    <div id="histogram"></div>
    <div class="section">Hotspots (fix first)</div>
    <div id="hotspots"></div>
    <div class="section">Find</div>
    <input id="search" placeholder="filter files, e.g. parser">
  </aside>
  <div id="stage">
    <div class="tabs">
      <div class="tab active" data-view="graph">Graph</div>
      <div class="tab" data-view="hotspots">Hotspots</div>
      <div class="tab" data-view="findings">Findings</div>
      <div class="tab" data-view="complexity">Complexity</div>
      <div class="tab" data-view="build">Build order</div>
    </div>
    <div class="viewport" id="viewport">
      <canvas id="cv"></canvas>
      <div class="legend">
        <div><i style="background:#f85149"></i>risk &ge; 55</div>
        <div><i style="background:#d29922"></i>risk 30&ndash;54</div>
        <div><i style="background:#3fb950"></i>risk &lt; 30</div>
      </div>
      <div id="detail"></div>
    </div>
    <div class="tablewrap" id="tablewrap"></div>
  </div>
</div>
<script>
const NODES = )HTML"
      << nodes << R"HTML(;
const LINKS = )HTML"
      << links << R"HTML(;
const FINDINGS = )HTML"
      << findings << R"HTML(;
const HISTOGRAM = )HTML"
      << histogram << R"HTML(;
const HEALTH = )HTML"
      << static_cast<int>(r.health_score) << R"HTML(;
const AVG_CX = )HTML"
      << r.avg_complexity << R"HTML(;
const TOTALS = {"files":)HTML"
      << r.scan.total_files << R"HTML(,"functions":)HTML" << r.scan.total_functions
      << R"HTML(,"loc":)HTML" << r.scan.total_loc << R"HTML(,"edges":)HTML" << r.total_edges
      << R"HTML(,"hotspots":)HTML" << r.hotspots.size() << R"HTML(,"cycles":)HTML"
      << r.cycles.size() << R"HTML(,"findings":)HTML" << r.findings.size() << R"HTML(};
const BUILD_ORDER = )HTML"
      <<
        [&] {
            std::ostringstream b;
            b << "[";
            for (size_t i = 0; i < r.build_order.size(); ++i) {
                if (i)
                    b << ",";
                b << "\"" << escape_json(r.build_order[i]) << "\"";
            }
            b << "]";
            return b.str();
        }()
      << R"HTML(;

// ---- sidebar ----
const hEl = document.getElementById('health');
hEl.textContent = HEALTH + '/100';
hEl.style.color = HEALTH >= 70 ? '#3fb950' : HEALTH >= 40 ? '#d29922' : '#f85149';
const hb = document.getElementById('healthbar');
hb.style.width = Math.max(2, HEALTH) + '%';
hb.style.background = hEl.style.color;

const stats = [
  ['Files', TOTALS.files],
  ['Functions', TOTALS.functions],
  ['Lines of code', TOTALS.loc],
  ['Include edges', TOTALS.edges],
  ['Avg complexity', AVG_CX.toFixed(1)],
  ['Hotspots', TOTALS.hotspots],
  ['Cycles', TOTALS.cycles],
  ['Findings', TOTALS.findings],
];
document.getElementById('stats').innerHTML = stats.map(function (kv) {
  return '<div class="stat"><span>' + kv[0] + '</span><b>' + kv[1] + '</b></div>';
}).join('');

// Complexity histogram
const HB = ['1','2-5','6-10','11-20','21-40','41+'];
const HCOL = ['#3fb950','#3fb950','#d29922','#d29922','#f85149','#f85149'];
const hmax = Math.max.apply(null, HISTOGRAM) || 1;
var histHtml = '<div class="section">Complexity distribution</div>';
HISTOGRAM.forEach(function (c, i) {
  var w = Math.max(2, (c / hmax) * 100);
  histHtml += '<div class="chartrow" style="margin-bottom:5px">' +
    '<div class="chartlabel">' + HB[i] + '</div>' +
    '<div style="flex:1;background:#161e28;border-radius:3px"><div class="chartbar" style="width:' +
    w + '%;background:' + HCOL[i] + ';height:12px"></div></div>' +
    '<div class="chartval">' + c + '</div></div>';
});
document.getElementById('histogram').innerHTML = histHtml;

// Hotspots
const hotEl = document.getElementById('hotspots');
const hotNodes = NODES.filter(function (n) { return n.risk >= 45; })
  .sort(function (a, b) { return b.risk - a.risk; }).slice(0, 12);
hotEl.innerHTML = hotNodes.length
  ? hotNodes.map(function (n) {
      return '<div class="hot" data-id="' + n.id + '"><div class="p">' + n.label +
        '<span class="badge" style="background:#f8514933;color:#f85149">' + n.risk +
        '</span></div><div class="r">' + n.id + '</div></div>';
    }).join('')
  : '<div class="sub">No high-risk files. Good sign.</div>';

// ---- canvas graph ----
const cv = document.getElementById('cv');
const ctx = cv.getContext('2d');
const viewport = document.getElementById('viewport');
let W = 0, H = 0, DPR = window.devicePixelRatio || 1;
function resize() {
  W = viewport.clientWidth; H = viewport.clientHeight;
  cv.width = W * DPR; cv.height = H * DPR;
  cv.style.width = W + 'px'; cv.style.height = H + 'px';
  ctx.setTransform(DPR, 0, 0, DPR, 0, 0);
}
resize();
window.addEventListener('resize', resize);

const idx = {};
NODES.forEach(function (n, i) {
  idx[n.id] = i;
  const angle = (i / Math.max(1, NODES.length)) * Math.PI * 2;
  const radius = 100 + (i % 7) * 45;
  n.x = W / 2 + Math.cos(angle) * radius;
  n.y = H / 2 + Math.sin(angle) * radius;
  n.vx = 0; n.vy = 0;
  n.r = 5 + Math.min(18, Math.sqrt(n.loc) * 0.7);
  n.color = n.risk >= 55 ? '#f85149' : n.risk >= 30 ? '#d29922' : '#3fb950';
  n.visible = true;
});
const EDGES = LINKS.filter(function (l) { return idx[l.source] !== undefined && idx[l.target] !== undefined; })
  .map(function (l) { return { a: idx[l.source], b: idx[l.target] }; });

var view = { x: 0, y: 0, k: 1 };
var dragging = null, panning = false, last = null, hover = null, selected = null;
var filterText = '';

function step() {
  for (var i = 0; i < NODES.length; i++) {
    for (var j = i + 1; j < NODES.length; j++) {
      var a = NODES[i], b = NODES[j];
      var dx = a.x - b.x, dy = a.y - b.y;
      var d2 = dx * dx + dy * dy || 0.01;
      var d = Math.sqrt(d2);
      if (d < 420) {
        var f = 1000 / d2;
        var fx = (dx / d) * f, fy = (dy / d) * f;
        a.vx += fx; a.vy += fy; b.vx -= fx; b.vy -= fy;
      }
    }
  }
  for (var e = 0; e < EDGES.length; e++) {
    var ea = NODES[EDGES[e].a], eb = NODES[EDGES[e].b];
    var ex = eb.x - ea.x, ey = eb.y - ea.y;
    var ed = Math.sqrt(ex * ex + ey * ey) || 0.01;
    var ef = (ed - 95) * 0.02;
    var efx = (ex / ed) * ef, efy = (ey / ed) * ef;
    ea.vx += efx; ea.vy += efy; eb.vx -= efx; eb.vy -= efy;
  }
  for (var n = 0; n < NODES.length; n++) {
    var node = NODES[n];
    node.vx += (W / 2 - node.x) * 0.0015;
    node.vy += (H / 2 - node.y) * 0.0015;
    node.vx *= 0.86; node.vy *= 0.86;
    if (node !== dragging) { node.x += node.vx; node.y += node.vy; }
  }
}

function matchesFilter(n) {
  if (!filterText) return true;
  return n.id.toLowerCase().indexOf(filterText) !== -1;
}

function draw() {
  ctx.clearRect(0, 0, W, H);
  ctx.save();
  ctx.translate(view.x, view.y);
  ctx.scale(view.k, view.k);
  for (var e = 0; e < EDGES.length; e++) {
    var a = NODES[EDGES[e].a], b = NODES[EDGES[e].b];
    var hot = selected && (a.id === selected || b.id === selected);
    ctx.strokeStyle = hot ? 'rgba(63,185,80,0.85)' : 'rgba(90,120,150,0.2)';
    ctx.lineWidth = hot ? 1.6 : 1;
    ctx.beginPath(); ctx.moveTo(a.x, a.y); ctx.lineTo(b.x, b.y); ctx.stroke();
  }
  for (var n = 0; n < NODES.length; n++) {
    var node = NODES[n];
    var active = node === hover || node.id === selected;
    var faded = filterText && !matchesFilter(node);
    ctx.globalAlpha = faded ? 0.12 : (node.risk >= 55 ? 0.95 : 0.82);
    ctx.beginPath();
    ctx.arc(node.x, node.y, node.r * (active ? 1.28 : 1), 0, Math.PI * 2);
    ctx.fillStyle = node.color;
    ctx.fill();
    ctx.globalAlpha = 1;
    if (active) { ctx.strokeStyle = '#e6edf3'; ctx.lineWidth = 2; ctx.stroke(); }
    if ((view.k > 0.7 || active) && !faded) {
      ctx.fillStyle = active ? '#e6edf3' : 'rgba(200,215,230,0.75)';
      ctx.font = (11 / view.k) + 'px ui-monospace, monospace';
      ctx.fillText(node.label, node.x + node.r + 3, node.y + 3);
    }
  }
  ctx.restore();
  step();
  requestAnimationFrame(draw);
}

function nodeAt(mx, my) {
  var x = (mx - view.x) / view.k, y = (my - view.y) / view.k;
  for (var i = NODES.length - 1; i >= 0; i--) {
    var n = NODES[i];
    var dx = n.x - x, dy = n.y - y;
    if (dx * dx + dy * dy <= (n.r + 3) * (n.r + 3)) return n;
  }
  return null;
}

cv.addEventListener('mousemove', function (e) {
  var rect = cv.getBoundingClientRect();
  var mx = e.clientX - rect.left, my = e.clientY - rect.top;
  if (dragging) { dragging.x = (mx - view.x) / view.k; dragging.y = (my - view.y) / view.k; }
  else if (panning && last) { view.x += mx - last.x; view.y += my - last.y; }
  last = { x: mx, y: my };
  hover = nodeAt(mx, my);
  cv.style.cursor = hover ? 'pointer' : (panning ? 'grabbing' : 'grab');
});
cv.addEventListener('mousedown', function (e) {
  var rect = cv.getBoundingClientRect();
  var n = nodeAt(e.clientX - rect.left, e.clientY - rect.top);
  if (n) dragging = n; else panning = true;
});
window.addEventListener('mouseup', function () { dragging = null; panning = false; last = null; });
cv.addEventListener('click', function (e) {
  var rect = cv.getBoundingClientRect();
  var n = nodeAt(e.clientX - rect.left, e.clientY - rect.top);
  if (n) selectNode(n.id);
});
cv.addEventListener('wheel', function (e) {
  e.preventDefault();
  var rect = cv.getBoundingClientRect();
  var mx = e.clientX - rect.left, my = e.clientY - rect.top;
  var factor = e.deltaY < 0 ? 1.1 : 0.9;
  var nk = Math.max(0.2, Math.min(3, view.k * factor));
  view.x = mx - (mx - view.x) * (nk / view.k);
  view.y = my - (my - view.y) * (nk / view.k);
  view.k = nk;
}, { passive: false });

var detail = document.getElementById('detail');
function selectNode(id) {
  selected = id;
  var n = NODES.find(function (x) { return x.id === id; });
  if (!n) return;
  detail.style.display = 'block';
  var riskColor = n.risk >= 55 ? '#f85149' : n.risk >= 30 ? '#d29922' : '#3fb950';
  var fileFindings = FINDINGS.filter(function (f) { return f.path === n.id; });
  detail.innerHTML =
    '<span class="close" id="detail-close">x</span>' +
    '<h3>' + n.label + '</h3>' +
    '<div style="color:#8b98a5;font-size:11px;word-break:break-all;margin-bottom:10px">' + n.id + '</div>' +
    '<div class="kv"><span>Type</span><span>' + (n.header ? 'header' : 'source') + '</span></div>' +
    '<div class="kv"><span>Risk</span><span style="color:' + riskColor + '">' + n.risk + '/100</span></div>' +
    '<div class="kv"><span>Lines</span><span>' + n.loc + '</span></div>' +
    '<div class="kv"><span>Functions</span><span>' + n.functions + '</span></div>' +
    '<div class="kv"><span>Max complexity</span><span>' + n.complexity + '</span></div>' +
    '<div class="kv"><span>Avg complexity</span><span>' + n.avgComplexity + '</span></div>' +
    '<div class="kv"><span>Max nesting</span><span>' + n.nesting + '</span></div>' +
    '<div class="kv"><span>Comment ratio</span><span>' + n.commentRatio + '%</span></div>' +
    '<div class="kv"><span>Fan-in / Fan-out</span><span>' + n.fanIn + ' / ' + n.fanOut + '</span></div>' +
    '<div class="kv"><span>TODO markers</span><span>' + n.todos + '</span></div>' +
    '<div class="kv"><span>Guarded</span><span>' + (n.header ? (n.guarded ? 'yes' : 'NO') : 'n/a') + '</span></div>' +
    (fileFindings.length ? '<div class="section" style="margin:10px 0 4px">Findings</div>' +
      fileFindings.slice(0, 6).map(function (f) {
        return '<div style="font-size:11px;color:#8b98a5;margin-bottom:4px">' +
          '<span class="sev ' + f.severity + '">' + f.severity + '</span> ' + f.message + '</div>';
      }).join('') : '');
  var closeBtn = document.getElementById('detail-close');
  if (closeBtn) closeBtn.addEventListener('click', function () { detail.style.display = 'none'; });
}
document.querySelectorAll('.hot').forEach(function (el) {
  if (el.dataset.id) el.addEventListener('click', function () {
    switchView('graph'); selectNode(el.dataset.id);
  });
});

// ---- views ----
var tablewrap = document.getElementById('tablewrap');
function esc(s) { return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;'); }

function renderHotspotTable() {
  var rows = NODES.slice().sort(function (a, b) { return b.risk - a.risk; })
    .filter(function (n) { return n.risk >= 45; });
  if (!rows.length) return '<div class="empty">No hotspots above the risk threshold.</div>';
  var html = '<table><thead><tr><th>File</th><th>Risk</th><th>Complexity</th><th>Fan-in</th><th>LOC</th><th>TODOs</th></tr></thead><tbody>';
  rows.forEach(function (n) {
    var col = n.risk >= 55 ? '#f85149' : '#d29922';
    html += '<tr><td>' + esc(n.id) + '</td><td style="color:' + col + '">' + n.risk +
      '</td><td>' + n.complexity + '</td><td>' + n.fanIn + '</td><td>' + n.loc + '</td><td>' + n.todos + '</td></tr>';
  });
  return html + '</tbody></table>';
}

function renderFindingsTable() {
  if (!FINDINGS.length) return '<div class="empty">No findings. Clean pass.</div>';
  var html = '<table><thead><tr><th>Severity</th><th>Rule</th><th>Location</th><th>Message</th></tr></thead><tbody>';
  FINDINGS.forEach(function (f) {
    html += '<tr><td><span class="sev ' + f.severity + '">' + f.severity + '</span></td><td>' +
      f.rule + '</td><td>' + esc(f.path) + (f.line > 1 ? ':' + f.line : '') + '</td><td>' +
      esc(f.message) + '</td></tr>';
  });
  return html + '</tbody></table>';
}

function renderComplexityTable() {
  var rows = NODES.slice().sort(function (a, b) { return b.complexity - a.complexity; }).slice(0, 60);
  var html = '<table><thead><tr><th>File</th><th>Max</th><th>Avg</th><th>Nesting</th><th>Functions</th></tr></thead><tbody>';
  rows.forEach(function (n) {
    var col = n.complexity >= 20 ? '#f85149' : n.complexity >= 10 ? '#d29922' : '#3fb950';
    html += '<tr><td>' + esc(n.id) + '</td><td style="color:' + col + '">' + n.complexity +
      '</td><td>' + n.avgComplexity + '</td><td>' + n.nesting + '</td><td>' + n.functions + '</td></tr>';
  });
  return html + '</tbody></table>';
}

function renderBuildOrder() {
  if (!BUILD_ORDER.length) return '<div class="empty">No build order (all files are in cycles).</div>';
  var html = '<table><thead><tr><th>#</th><th>File</th></tr></thead><tbody>';
  BUILD_ORDER.forEach(function (p, i) {
    html += '<tr><td>' + (i + 1) + '</td><td>' + esc(p) + '</td></tr>';
  });
  return html + '</tbody></table>';
}

function switchView(v) {
  document.querySelectorAll('.tab').forEach(function (t) {
    t.classList.toggle('active', t.dataset.view === v);
  });
  var showGraph = v === 'graph';
  viewport.style.display = showGraph ? 'block' : 'none';
  tablewrap.style.display = showGraph ? 'none' : 'block';
  if (showGraph) { resize(); return; }
  if (v === 'hotspots') tablewrap.innerHTML = renderHotspotTable();
  else if (v === 'findings') tablewrap.innerHTML = renderFindingsTable();
  else if (v === 'complexity') tablewrap.innerHTML = renderComplexityTable();
  else if (v === 'build') tablewrap.innerHTML = renderBuildOrder();
}
document.querySelectorAll('.tab').forEach(function (t) {
  t.addEventListener('click', function () { switchView(t.dataset.view); });
});

document.getElementById('search').addEventListener('input', function (e) {
  filterText = e.target.value.toLowerCase().trim();
});

draw();
</script>
</body>
</html>
)HTML";

    return o.str();
}

} // namespace rescue
