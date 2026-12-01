// The page: pick an example, edit its files, run it in a worker and plot the records as
// they arrive.

const $ = (id) => document.getElementById(id);
const exampleSelect = $("example");
const inputArea = $("input");
const fileSelect = $("file");
const deviceSelect = $("device");
const runButton = $("run");
const cancelButton = $("cancel");
const statusText = $("status");
const logArea = $("log");
const outputsBox = $("outputs");

let examples = {};
// The files of the example as the page has edited them, by path, and the input file the
// run starts from: the last .toml of the example's own directory that was picked.
let files = {};
let runInput = "";
let worker = null;
let rows = [];
let lastRow = null;
let dirty = false;
let startTime = 0;

function cssColor(name) {
  return getComputedStyle(document.documentElement).getPropertyValue(name).trim();
}

function siTicks(lo, hi, count) {
  const step = 10 ** Math.floor(Math.log10((hi - lo) / count));
  const nice = [1, 2, 5, 10].map((m) => m * step).find((s) => (hi - lo) / s <= count) ?? step * 10;
  const ticks = [];
  for (let v = Math.ceil(lo / nice) * nice; v <= hi + nice * 1e-9; v += nice) ticks.push(v);
  return ticks;
}

function format(value) {
  if (value === 0) return "0";
  const mag = Math.abs(value);
  return mag >= 1e4 || mag < 1e-2 ? value.toExponential(0).replace("e+", "e") : String(+value.toPrecision(3));
}

// A line plot of y against x. A log axis shows the decades the data spans.
function linePlot(canvas, x, y, { title, xLabel, log = false, color = "--accent" }) {
  const ratio = window.devicePixelRatio || 1;
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  canvas.width = width * ratio;
  canvas.height = height * ratio;
  const ctx = canvas.getContext("2d");
  ctx.scale(ratio, ratio);
  ctx.clearRect(0, 0, width, height);
  ctx.font = "11px system-ui, sans-serif";
  const ink = cssColor("--ink");
  const muted = cssColor("--muted");
  const pad = { left: 46, right: 10, top: 24, bottom: 30 };
  const plotW = width - pad.left - pad.right;
  const plotH = height - pad.top - pad.bottom;

  ctx.fillStyle = ink;
  ctx.textAlign = "left";
  ctx.fillText(title, pad.left, 14);
  ctx.fillStyle = muted;
  ctx.textAlign = "center";
  ctx.fillText(xLabel, pad.left + plotW / 2, height - 4);

  const points = [];
  for (let i = 0; i < x.length; i++) {
    if (Number.isFinite(y[i]) && (!log || y[i] > 0)) points.push([x[i], log ? Math.log10(y[i]) : y[i]]);
  }
  ctx.strokeStyle = cssColor("--line");
  ctx.strokeRect(pad.left + 0.5, pad.top + 0.5, plotW, plotH);
  if (points.length < 2) return;

  const xs = points.map((p) => p[0]);
  const ys = points.map((p) => p[1]);
  const xLo = Math.min(...xs);
  const xHi = Math.max(...xs);
  let yLo = Math.min(...ys);
  let yHi = Math.max(...ys);
  if (log) {
    yLo = Math.floor(yLo);
    yHi = Math.ceil(yHi + 1e-9);
  } else {
    yLo = Math.min(yLo, 0);
    yHi = yHi === yLo ? yLo + 1 : yHi + 0.05 * (yHi - yLo);
  }
  const px = (v) => pad.left + ((v - xLo) / (xHi - xLo || 1)) * plotW;
  const py = (v) => pad.top + plotH - ((v - yLo) / (yHi - yLo)) * plotH;

  ctx.strokeStyle = cssColor("--grid");
  ctx.fillStyle = muted;
  ctx.textAlign = "right";
  const yTicks = log
    ? Array.from({ length: yHi - yLo + 1 }, (_, i) => yLo + i).filter((_, i, all) => i % Math.ceil(all.length / 6) === 0)
    : siTicks(yLo, yHi, 5);
  for (const tick of yTicks) {
    ctx.beginPath();
    ctx.moveTo(pad.left, py(tick) + 0.5);
    ctx.lineTo(pad.left + plotW, py(tick) + 0.5);
    ctx.stroke();
    ctx.fillText(log ? `1e${tick}` : format(tick), pad.left - 5, py(tick) + 4);
  }
  ctx.textAlign = "center";
  for (const tick of siTicks(xLo, xHi, 6)) ctx.fillText(format(tick), px(tick), pad.top + plotH + 14);

  ctx.strokeStyle = cssColor(color);
  ctx.lineWidth = 1.6;
  ctx.lineJoin = "round";
  ctx.beginPath();
  points.forEach(([vx, vy], i) => (i ? ctx.lineTo(px(vx), py(vy)) : ctx.moveTo(px(vx), py(vy))));
  ctx.stroke();
  ctx.lineWidth = 1;
}

function draw() {
  if (dirty) {
    dirty = false;
    const z = rows.map((r) => r.z);
    linePlot($("power"), z, rows.map((r) => r.power), { title: "Radiation power [W]", xLabel: "z [m]", log: true });
    linePlot($("bunching"), z, rows.map((r) => r.bunching), {
      title: "Bunching |b|", xLabel: "z [m]", log: true, color: "--accent-2",
    });
    showSummary();
    const multi = lastRow && lastRow.slicePower.length > 1;
    $("slices").hidden = !multi;
    if (multi) {
      const index = Array.from(lastRow.slicePower, (_, i) => i);
      linePlot($("slicePower"), index, lastRow.slicePower, { title: "Power [W]", xLabel: "slice" });
      linePlot($("sliceBunching"), index, lastRow.sliceBunching, {
        title: "Bunching |b|", xLabel: "slice", color: "--accent-2",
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
  fileSelect.value = path;
  inputArea.value = files[path];
  const name = shortName(path, example.cwd);
  if (name.endsWith(".toml") && !name.includes("/")) runInput = name;
  $("runs").textContent = runInput;
}

function selectExample(name) {
  const example = examples[name];
  files = { ...example.files };
  runInput = example.input;
  const paths = Object.keys(files).sort((a, b) => {
    const [sa, sb] = [shortName(a, example.cwd), shortName(b, example.cwd)];
    return (sa.startsWith("../") - sb.startsWith("../")) || (sb.endsWith(".toml") - sa.endsWith(".toml")) || sa.localeCompare(sb);
  });
  fileSelect.replaceChildren(...paths.map((path) => new Option(shortName(path, example.cwd), path)));
  showFile(`${example.cwd}/${example.input}`);
}

function row(table, cells) {
  const tr = table.insertRow();
  for (const cell of cells) tr.insertCell().textContent = cell;
}

function si(value, unit) {
  if (!Number.isFinite(value) || value === 0) return `0 ${unit}`;
  const prefixes = ["a", "f", "p", "n", "µ", "m", "", "k", "M", "G", "T"];
  const index = Math.max(0, Math.min(prefixes.length - 1, Math.floor(Math.log10(Math.abs(value)) / 3) + 6));
  return `${(value / 10 ** (3 * (index - 6))).toPrecision(4)} ${prefixes[index]}${unit}`;
}

// Where the run stands and where its time went, from the last record the page was sent.
// It is filled as the run goes, so a cancelled run leaves it standing.
function showSummary() {
  $("summary").hidden = !lastRow;
  if (!lastRow) return;
  const result = $("result");
  const timing = $("timing");
  result.replaceChildren();
  timing.replaceChildren();
  row(result, ["record", `${lastRow.irec} of ${lastRow.nrec}`]);
  row(result, ["tracked to", `${lastRow.z.toFixed(3)} m`]);
  row(result, ["power", si(lastRow.power, "W")]);
  row(result, ["window energy", si(lastRow.energy, "J")]);
  row(result, ["bunching", lastRow.bunching.toPrecision(4)]);
  row(result, ["run", `${lastRow.runSeconds.toFixed(2)} s`]);
  const phases = Object.entries(lastRow.phases).sort((a, b) => b[1] - a[1]);
  for (const [name, seconds] of phases) {
    row(timing, [name, `${seconds.toFixed(3)} s`, `${((100 * seconds) / lastRow.runSeconds).toFixed(0)} %`]);
  }
}

function finish(text) {
  worker?.terminate();
  worker = null;
  runButton.disabled = false;
  cancelButton.disabled = true;
  statusText.textContent = text;
}

function run() {
  const example = examples[exampleSelect.value];
  rows = [];
  lastRow = null;
  dirty = true;
  const logLines = [];
  logArea.textContent = "";
  outputsBox.replaceChildren();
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
      statusText.textContent = `Record ${data.row.irec} of ${data.row.nrec}, z = ${data.row.z.toFixed(2)} m, ${seconds} s`;
    } else if (data.type === "done") {
      for (const { name, bytes } of data.outputs) {
        const link = document.createElement("a");
        link.href = URL.createObjectURL(new Blob([bytes]));
        link.download = name;
        link.textContent = `${name} (${(bytes.length / 1024).toFixed(0)} kB)`;
        outputsBox.append(link);
      }
      finish(data.status === 0 ? `Done in ${data.seconds.toFixed(1)} s` : `Stopped with status ${data.status}`);
    }
  };
  // An argument after the input file sets one key of it. The program takes its options
  // first, so the worker puts the input file after them and the override goes last.
  const gpu = deviceSelect.value === "webgpu";
  worker.postMessage({
    files, cwd: example.cwd, input: runInput, gpu,
    args: ["--progress", "none"], overrides: gpu ? ["run.device=webgpu"] : [],
  });
}

runButton.onclick = run;
cancelButton.onclick = () =>
  finish(lastRow ? `Cancelled at record ${lastRow.irec} of ${lastRow.nrec}` : "Cancelled");
exampleSelect.onchange = () => selectExample(exampleSelect.value);
fileSelect.onchange = () => showFile(fileSelect.value);
inputArea.oninput = () => (files[fileSelect.value] = inputArea.value);
$("reset").onclick = () => selectExample(exampleSelect.value);
new ResizeObserver(() => (dirty = true)).observe(document.body);

const manifest = await (await fetch("examples.json")).json();
examples = manifest.examples;
$("version").textContent = manifest.version;
if (manifest.source) {
  $("source").href = manifest.source;
  $("source").hidden = false;
}
for (const [name, example] of Object.entries(examples)) {
  exampleSelect.append(new Option(`${name}: ${example.title}`, name));
}
const params = new URLSearchParams(location.search);
if (examples[params.get("example")]) exampleSelect.value = params.get("example");
if (!navigator.gpu || typeof WebAssembly.Suspending !== "function") {
  deviceSelect.options[1].disabled = true;
  deviceSelect.options[1].textContent = "WebGPU (this browser lacks WebGPU or JSPI)";
} else if (params.get("device") === "webgpu") {
  deviceSelect.value = "webgpu";
}
selectExample(exampleSelect.value);
runButton.disabled = false;
statusText.textContent = "Ready";
requestAnimationFrame(draw);
if (params.has("run")) run();
