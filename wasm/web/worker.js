// One run of Lucifer. The page starts a new worker for each run: the program keeps its
// state in module variables, and a run blocks its thread until it ends.

self.onmessage = async ({ data }) => {
  const { files, cwd, input, args = [], overrides = [], gpu = false } = data;
  // The module with the WebGPU backend is a build of its own: its waits on the device
  // suspend the WebAssembly stack (JSPI), which the CPU build does not ask of a browser.
  const { default: createLuciferModule } = await import(gpu ? "./lucifer-gpu.mjs" : "./lucifer.mjs");
  const module = await createLuciferModule({
    print: (line) => self.postMessage({ type: "stdout", line }),
    printErr: (line) => self.postMessage({ type: "stdout", line }),
    onLuciferRow: (row) => {
      // The particles shown are those of the slice that radiates most.
      let brightest = 0;
      for (let i = 1; i < row.slicePower.length; i++) {
        if (row.slicePower[i] > row.slicePower[brightest]) brightest = i;
      }
      module.luciferBunchSlice = brightest;
      self.postMessage({ type: "row", row }, [row.slicePower.buffer, row.sliceBunching.buffer]);
    },
    onLuciferBunch: (bunch) =>
      self.postMessage({ type: "bunch", bunch }, [bunch.theta.buffer, bunch.delta.buffer, bunch.x.buffer, bunch.y.buffer]),
  });
  const { FS } = module;

  for (const [path, text] of Object.entries(files)) {
    FS.mkdirTree(path.slice(0, path.lastIndexOf("/")) || "/");
    FS.writeFile(path, text);
  }
  FS.chdir(cwd);
  const before = new Set(FS.readdir("."));

  const start = performance.now();
  let status;
  try {
    status = await module.callMain([...args, input, ...overrides]);
  } catch (error) {
    self.postMessage({ type: "stdout", line: `Run stopped: ${error}` });
    status = -1;
  }
  const seconds = (performance.now() - start) / 1e3;

  const outputs = FS.readdir(".")
    .filter((name) => !before.has(name) && FS.isFile(FS.stat(name).mode))
    .map((name) => ({ name, bytes: FS.readFile(name) }));
  self.postMessage({ type: "done", status, seconds, outputs }, outputs.map((o) => o.bytes.buffer));
};
