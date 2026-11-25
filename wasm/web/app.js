// The page: pick an example, edit its input file, run it in a worker and plot the
// records as they arrive.

const $ = (id) => document.getElementById(id);
const exampleSelect = $("example");
const inputArea = $("input");
const deviceSelect = $("device");
const runButton = $("run");
const cancelButton = $("cancel");
const statusText = $("status");
const logArea = $("log");
const outputsBox = $("outputs");

let examples = {};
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

function selectExample(name) {
  const example = examples[name];
  inputArea.value = example.files[`${example.cwd}/${example.input}`];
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
  const files = { ...example.files, [`${example.cwd}/${example.input}`]: inputArea.value };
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
  // "metal" is the one device name the input schema has, and a build answers to it with
  // the backend it carries, which here is WebGPU.
  const gpu = deviceSelect.value === "webgpu";
  worker.postMessage({
    files, cwd: example.cwd, input: example.input, gpu,
    args: ["--progress", "none"], overrides: gpu ? ["run.device=metal"] : [],
  });
}

runButton.onclick = run;
cancelButton.onclick = () => finish("Cancelled");
exampleSelect.onchange = () => selectExample(exampleSelect.value);
new ResizeObserver(() => (dirty = true)).observe(document.body);

const manifest = await (await fetch("examples.json")).json();
examples = manifest.examples;
$("version").textContent = manifest.version;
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
