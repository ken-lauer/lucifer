// The page: pick an example, edit its files, run it in a worker, and draw the records and
// the particles as they arrive.

const $ = (id) => document.getElementById(id);
const exampleSelect = $("example");
const deviceSelect = $("device");
const inputArea = $("input");
const filesBox = $("files");
const runButton = $("run");
const cancelButton = $("cancel");
const statusText = $("status");
const logArea = $("log");
const outputsBox = $("outputs");

let examples = {};
// The files of the example as the page has edited them, by path, the one in the editor,
// and the input file the run starts from: the last .toml of the example's own directory
// that was picked.
let files = {};
let openPath = "";
let runInput = "";
let worker = null;
let rows = [];
let lastRow = null;
let bunch = null;
let dirty = false;
let startTime = 0;
let extraKeys = [];

function cssColor(name) {
  return getComputedStyle(document.documentElement).getPropertyValue(name).trim();
}

function ticks(lo, hi, count) {
  const step = 10 ** Math.floor(Math.log10((hi - lo) / count));
  const nice = [1, 2, 5, 10].map((m) => m * step).find((s) => (hi - lo) / s <= count) ?? step * 10;
  const found = [];
  for (let v = Math.ceil(lo / nice) * nice; v <= hi + nice * 1e-9; v += nice) found.push(v);
  return found;
}

function format(value) {
  if (Math.abs(value) < 1e-300) return "0";
  const mag = Math.abs(value);
  return mag >= 1e4 || mag < 1e-2 ? value.toExponential(1).replace(".0e", "e").replace("e+", "e") : String(+value.toPrecision(3));
}

function si(value, unit) {
  if (!Number.isFinite(value) || value === 0) return `0 ${unit}`;
  const prefixes = ["a", "f", "p", "n", "µ", "m", "", "k", "M", "G", "T"];
  const index = Math.max(0, Math.min(prefixes.length - 1, Math.floor(Math.log10(Math.abs(value)) / 3) + 6));
  return `${(value / 10 ** (3 * (index - 6))).toPrecision(4)} ${prefixes[index]}${unit}`;
}

// The frame of a plot: its title and labels, the box, the grid and the tick labels. It
// returns the two maps from data to pixels, or nothing when there is nothing to scale by.
function frame(canvas, { title, xLabel, yLabel = "", xRange, yRange, log = false }) {
  const ratio = window.devicePixelRatio || 1;
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  canvas.width = width * ratio;
  canvas.height = height * ratio;
  const ctx = canvas.getContext("2d");
  ctx.scale(ratio, ratio);
  ctx.clearRect(0, 0, width, height);
  ctx.font = "11px system-ui, sans-serif";
  const pad = { left: 50, right: 10, top: 24, bottom: 30 };
  const plotW = width - pad.left - pad.right;
  const plotH = height - pad.top - pad.bottom;

  ctx.fillStyle = cssColor("--ink");
  ctx.textAlign = "left";
  ctx.fillText(title, pad.left, 14);
  ctx.fillStyle = cssColor("--muted");
  ctx.textAlign = "right";
  ctx.fillText(yLabel, pad.left + plotW, 14);
  ctx.textAlign = "center";
  ctx.fillText(xLabel, pad.left + plotW / 2, height - 4);
  ctx.strokeStyle = cssColor("--line");
  ctx.strokeRect(pad.left + 0.5, pad.top + 0.5, plotW, plotH);
  if (!xRange || !yRange) return null;

  const [xLo, xHi] = xRange;
  const [yLo, yHi] = yRange;
  const px = (v) => pad.left + ((v - xLo) / (xHi - xLo || 1)) * plotW;
  const py = (v) => pad.top + plotH - ((v - yLo) / (yHi - yLo || 1)) * plotH;

  ctx.strokeStyle = cssColor("--grid");
  ctx.fillStyle = cssColor("--muted");
  ctx.textAlign = "right";
  const yTicks = log
    ? Array.from({ length: yHi - yLo + 1 }, (_, i) => yLo + i).filter((_, i, all) => i % Math.ceil(all.length / 6) === 0)
    : ticks(yLo, yHi, 5);
  for (const tick of yTicks) {
    ctx.beginPath();
    ctx.moveTo(pad.left, py(tick) + 0.5);
    ctx.lineTo(pad.left + plotW, py(tick) + 0.5);
    ctx.stroke();
    ctx.fillText(log ? `1e${tick}` : format(tick), pad.left - 5, py(tick) + 4);
  }
  ctx.textAlign = "center";
  for (const tick of ticks(xLo, xHi, 6)) ctx.fillText(format(tick), px(tick), pad.top + plotH + 14);
  return { ctx, px, py };
}

// A line of y against x. A log axis shows the decades the data spans.
function linePlot(canvas, x, y, { log = false, color = "--accent", ...labels }) {
  const points = [];
  for (let i = 0; i < x.length; i++) {
    if (Number.isFinite(y[i]) && (!log || y[i] > 0)) points.push([x[i], log ? Math.log10(y[i]) : y[i]]);
  }
  if (points.length < 2) return void frame(canvas, labels);
  const xs = points.map((p) => p[0]);
  const ys = points.map((p) => p[1]);
  let yLo = Math.min(...ys);
  let yHi = Math.max(...ys);
  if (log) {
    yLo = Math.floor(yLo);
    yHi = Math.ceil(yHi + 1e-9);
  } else {
    yLo = Math.min(yLo, 0);
    yHi = yHi === yLo ? yLo + 1 : yHi + 0.05 * (yHi - yLo);
  }
  const { ctx, px, py } = frame(canvas, { ...labels, log, xRange: [Math.min(...xs), Math.max(...xs)], yRange: [yLo, yHi] });
  ctx.strokeStyle = cssColor(color);
  ctx.lineWidth = 1.6;
  ctx.lineJoin = "round";
  ctx.beginPath();
  points.forEach(([vx, vy], i) => (i ? ctx.lineTo(px(vx), py(vy)) : ctx.moveTo(px(vx), py(vy))));
  ctx.stroke();
}

// The range a scatter is drawn over: the data's own, opened a little, and symmetric
// about zero when the caller says the quantity is an offset.
function span(values, symmetric) {
  let lo = Infinity;
  let hi = -Infinity;
  for (const v of values) {
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  if (symmetric) {
    hi = Math.max(Math.abs(lo), Math.abs(hi)) || 1;
    lo = -hi;
  }
  const margin = 0.06 * (hi - lo || 1);
  return [lo - margin, hi + margin];
}

// The particles as points. They overlap by the thousand, so each is drawn faint and the
// density shows as the colour building up.
function scatterPlot(canvas, x, y, { color = "--accent", xRange, yRange, ...labels }) {
  if (!x || !x.length) return void frame(canvas, labels);
  const { ctx, px, py } = frame(canvas, { ...labels, xRange: xRange ?? span(x, true), yRange: yRange ?? span(y, true) });
  ctx.fillStyle = cssColor(color);
  ctx.globalAlpha = 0.45;
  for (let i = 0; i < x.length; i++) ctx.fillRect(px(x[i]) - 0.75, py(y[i]) - 0.75, 1.5, 1.5);
  ctx.globalAlpha = 1;
}

// A histogram as an image, the count in a bin as the strength of the colour on a square
// root scale, so that the thin edges of a distribution show beside its core.
function heatPlot(canvas, counts, nx, ny, { color = "--accent", xRange, yRange, ...labels }) {
  const made = frame(canvas, { ...labels, xRange, yRange });
  let peak = 0;
  for (const count of counts) if (count > peak) peak = count;
  if (!made || !peak) return;
  const { ctx, px, py } = made;
  const probe = document.createElement("canvas").getContext("2d");
  probe.fillStyle = cssColor(color);
  probe.fillRect(0, 0, 1, 1);
  const [r, g, b] = probe.getImageData(0, 0, 1, 1).data;
  const image = new ImageData(nx, ny);
  for (let j = 0; j < ny; j++) {
    for (let i = 0; i < nx; i++) {
      const at = 4 * ((ny - 1 - j) * nx + i);
      image.data[at] = r;
      image.data[at + 1] = g;
      image.data[at + 2] = b;
      image.data[at + 3] = 255 * Math.sqrt(counts[j * nx + i] / peak);
    }
  }
  const bins = document.createElement("canvas");
  bins.width = nx;
  bins.height = ny;
  bins.getContext("2d").putImageData(image, 0, 0);
  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(bins, px(xRange[0]), py(yRange[1]), px(xRange[1]) - px(xRange[0]), py(yRange[0]) - py(yRange[1]));
}

function drawBunch() {
  const momentum = "vertical: (p − p0) / p0";
  if (bunch?.mode === "whole") {
    const which = `${bunch.n} particles in ${bunch.nslice} slice${bunch.nslice > 1 ? "s" : ""}, binned`;
    heatPlot($("phase"), bunch.long, bunch.nx, bunch.ny, {
      title: "Longitudinal phase space", yLabel: which,
      xLabel: `slice, with the ponderomotive phase as its fraction  ·  ${momentum}`,
      xRange: [1, bunch.nslice + 1], yRange: bunch.d,
    });
    heatPlot($("transverse"), bunch.trans, bunch.nt, bunch.nt, {
      title: "Transverse position", yLabel: "y (µm)", xLabel: "x (µm)", color: "--accent-2",
      xRange: bunch.x.map((v) => v * 1e6), yRange: bunch.y.map((v) => v * 1e6),
    });
    return;
  }
  const which = bunch ? `slice ${bunch.slice + 1} of ${bunch.nslice}, ${bunch.theta.length} of ${bunch.n} particles` : "";
  scatterPlot($("phase"), bunch?.theta, bunch?.delta, {
    title: "Longitudinal phase space", yLabel: which, xLabel: `ponderomotive phase (rad)  ·  ${momentum}`,
    xRange: [0, 2 * Math.PI], yRange: bunch ? span(bunch.delta, false) : null,
  });
  scatterPlot($("transverse"), bunch?.x.map((v) => v * 1e6), bunch?.y.map((v) => v * 1e6), {
    title: "Transverse position", yLabel: "y (µm)", xLabel: "x (µm)", color: "--accent-2",
  });
}

function fillTiles() {
  const row = lastRow;
  $("t-power").textContent = row ? si(row.power, "W") : "—";
  $("t-energy").textContent = row ? si(row.energy, "J") : "—";
  $("t-bunching").textContent = row ? row.bunching.toPrecision(3) : "—";
  $("t-z").textContent = row ? `${row.z.toFixed(2)} m` : "—";
  $("t-record").textContent = row ? `${row.irec} / ${row.nrec}` : "—";
  $("t-time").textContent = row ? `${row.runSeconds.toFixed(1)} s` : "—";
  $("bar").style.width = row ? `${(100 * row.irec) / row.nrec}%` : "0";

  // Where the time went, from the last record the page was sent. It is filled as the run
  // goes, so a cancelled run leaves it standing.
  const timing = $("timing");
  timing.replaceChildren();
  $("timing-empty").hidden = Boolean(row);
  if (!row) return;
  for (const [name, seconds] of Object.entries(row.phases).sort((a, b) => b[1] - a[1])) {
    const tr = timing.insertRow();
    for (const cell of [name, `${seconds.toFixed(3)} s`, `${((100 * seconds) / row.runSeconds).toFixed(0)} %`]) {
      tr.insertCell().textContent = cell;
    }
  }
}

function draw() {
  if (dirty) {
    dirty = false;
    fillTiles();
    const z = rows.map((r) => r.z);
    linePlot($("power"), z, rows.map((r) => r.power), { title: "Radiation power", yLabel: "(W)", xLabel: "z (m)", log: true });
    linePlot($("bunching"), z, rows.map((r) => r.bunching), {
      title: "Bunching |b|", xLabel: "z (m)", log: true, color: "--accent-2",
    });
    drawBunch();
    const multi = Boolean(lastRow && lastRow.slicePower.length > 1);
    $("slice-a").hidden = $("slice-b").hidden = !multi;
    if (multi) {
      const index = Array.from(lastRow.slicePower, (_, i) => i + 1);
      linePlot($("slicePower"), index, lastRow.slicePower, { title: "Power along the window", yLabel: "(W)", xLabel: "slice" });
      linePlot($("sliceBunching"), index, lastRow.sliceBunching, {
        title: "Bunching along the window", xLabel: "slice", color: "--accent-2",
      });
    }
  }
  requestAnimationFrame(draw);
}

// A file's name as the example's directory sees it, the lattice one level up as ../.
function shortName(path, cwd) {
  if (path.startsWith(`${cwd}/`)) return path.slice(cwd.length + 1);
  const parent = cwd.slice(0, cwd.lastIndexOf("/"));
  return path.startsWith(`${parent}/`) ? `../${path.slice(parent.length + 1)}` : path;
}

function showFile(path) {
  const example = examples[exampleSelect.value];
  openPath = path;
  inputArea.value = files[path];
  const name = shortName(path, example.cwd);
  if (name.endsWith(".toml") && !name.includes("/")) runInput = name;
  $("runs").textContent = runInput;
  for (const button of filesBox.children) {
    button.classList.toggle("on", button.dataset.path === path);
    button.classList.toggle("runs", shortName(button.dataset.path, example.cwd) === runInput);
  }
}

function selectExample(name) {
  const example = examples[name];
  files = { ...example.files };
  runInput = example.input;
  const paths = Object.keys(files).sort((a, b) => {
    const [sa, sb] = [shortName(a, example.cwd), shortName(b, example.cwd)];
    return sa.startsWith("../") - sb.startsWith("../") || sb.endsWith(".toml") - sa.endsWith(".toml") || sa.localeCompare(sb);
  });
  filesBox.replaceChildren(
    ...paths.map((path) => {
      const button = document.createElement("button");
      button.textContent = shortName(path, example.cwd);
      button.dataset.path = path;
      button.onclick = () => showFile(path);
      return button;
    }),
  );
  showFile(`${example.cwd}/${example.input}`);
}

function showTab(name) {
  for (const button of document.querySelectorAll(".tabbar button")) {
    button.classList.toggle("on", button.dataset.tab === name);
    $(`tab-${button.dataset.tab}`).hidden = button.dataset.tab !== name;
  }
}

function finish(text) {
  worker?.terminate();
  worker = null;
  $("bunch-note").hidden = true;
  runButton.disabled = false;
  cancelButton.disabled = true;
  statusText.textContent = text;
}

function run() {
  const example = examples[exampleSelect.value];
  rows = [];
  lastRow = null;
  bunch = null;
  dirty = true;
  const logLines = [];
  logArea.textContent = "";
  outputsBox.replaceChildren();
  $("outputs-empty").hidden = false;
  runButton.disabled = true;
  cancelButton.disabled = false;
  statusText.textContent = "Starting…";
  startTime = performance.now();

  worker = new Worker("worker.js", { type: "module" });
  worker.onerror = (event) => finish(`Failed: ${event.message}`);
  worker.onmessage = ({ data }) => {
    if (data.type === "stdout") {
      logLines.push(data.line);
      logArea.textContent = logLines.join("\n");
      logArea.scrollTop = logArea.scrollHeight;
    } else if (data.type === "row") {
      rows.push(data.row);
      lastRow = data.row;
      dirty = true;
      const seconds = ((performance.now() - startTime) / 1e3).toFixed(1);
      statusText.textContent = `Record ${data.row.irec} of ${data.row.nrec}, ${seconds} s`;
    } else if (data.type === "bunch") {
      bunch = data.bunch;
      dirty = true;
    } else if (data.type === "done") {
      for (const { name, bytes } of data.outputs) {
        const link = document.createElement("a");
        link.href = URL.createObjectURL(new Blob([bytes]));
        link.download = name;
        link.textContent = `${name} (${(bytes.length / 1024).toFixed(0)} kB)`;
        outputsBox.append(link);
      }
      $("outputs-empty").hidden = data.outputs.length > 0;
      // A run that stopped before its first record has only its printout to show.
      if (data.status !== 0 && !lastRow) showTab("printout");
      finish(data.status === 0 ? `Done in ${data.seconds.toFixed(1)} s` : `Stopped with status ${data.status}`);
    }
  };
  // An argument after the input file sets one key of it. The program takes its options
  // first, so the worker puts the input file after them and the override goes last.
  const gpu = deviceSelect.value === "webgpu";
  worker.postMessage({
    files, cwd: example.cwd, input: runInput, gpu, bunchMode: $("bunch-mode").value,
    args: ["--progress", "none"], overrides: [...(gpu ? ["run.device=webgpu"] : []), ...extraKeys],
  });
}

runButton.onclick = run;
cancelButton.onclick = () =>
  finish(lastRow ? `Cancelled at record ${lastRow.irec} of ${lastRow.nrec}` : "Cancelled");
exampleSelect.onchange = () => selectExample(exampleSelect.value);
inputArea.oninput = () => (files[openPath] = inputArea.value);
$("reset").onclick = () => selectExample(exampleSelect.value);
// A run takes the choice as it starts, so one made during a run waits for the next.
$("bunch-mode").onchange = () => ($("bunch-note").hidden = !worker);
$("collapse").onclick = () => {
  const collapsed = $("body").classList.toggle("collapsed");
  $("collapse").textContent = collapsed ? "»" : "«";
  dirty = true;
};
for (const button of document.querySelectorAll(".tabbar button")) button.onclick = () => showTab(button.dataset.tab);
new ResizeObserver(() => (dirty = true)).observe(document.querySelector("main"));

const manifest = await (await fetch("examples.json")).json();
examples = manifest.examples;
$("version").textContent = manifest.version;
if (manifest.source) {
  $("source").href = manifest.source;
  $("source-wrap").hidden = false;
}
for (const [name, example] of Object.entries(examples)) {
  exampleSelect.append(new Option(`${name}: ${example.title}`, name));
}
const params = new URLSearchParams(location.search);
// ?set=table.key=value, as many as wanted, sets keys of the input file as the command
// line does. It is for trying a variation from a link.
extraKeys = params.getAll("set");
if (examples[params.get("example")]) exampleSelect.value = params.get("example");
if (!navigator.gpu || typeof WebAssembly.Suspending !== "function") {
  deviceSelect.options[1].disabled = true;
  deviceSelect.options[1].textContent = "WebGPU (this browser lacks WebGPU or JSPI)";
} else if (params.get("device") === "webgpu") {
  deviceSelect.value = "webgpu";
}
if (params.get("bunch") === "whole") $("bunch-mode").value = "whole";
selectExample(exampleSelect.value);
runButton.disabled = false;
statusText.textContent = "Ready";
dirty = true;
requestAnimationFrame(draw);
if (params.has("run")) run();
