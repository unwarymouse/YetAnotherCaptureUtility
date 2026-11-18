# Shader cache: design

Date: 2026-11-17. Plan 11, plan 8's follow-up (2): "keep the compiled shaders across Adaptive off and on and across a rebuild
(about 7 s each time now), and let a release abandon a running compile instead of waiting for it". The owner chose a disk
cache (option A of three: disk cache, compile at build time, memory only) and both extras: abandoning a running compile and
warming the cache at start.

## What was measured (2026-11-17, this PC)
For the frame generator's 14 kernels, D3DCompile (HLSL text to bytecode) took 6.05 s and 5.98 s in two runs;
CreateComputeShader (the driver's step) 11.8 ms and 13.1 ms. The largest kernels: cs_layers 2.31 s, cs_repair 1.32 s,
cs_noise_vote 0.64 s, cs_refine 0.51 s. So keeping the bytecode makes the generator start in about 10 ms.

## What the owner gets
- Adaptive, x3 and x4 start in about 10 ms instead of about 7 s: after turning frame generation off and on, after an output
  rebuild, and after a restart of the program. "Frame gen: starting" shows only for that moment.
- The first start after an update of the program (a changed shader, or a new compiler) compiles once, in the background as
  soon as the viewer starts (warming), so by the time Adaptive is chosen it is usually ready.
- An output rebuild (or the output's end) while the generator's shaders compile no longer waits for the compiler (today the
  generator's destructor waits up to about 6 s; turning frame generation off was already deferred by the presenter until the
  compile ended, which kept the old build alive). The presenter's deferred release of the generator goes away.
- A folder `shader-cache` beside `yavcu.exe` (the owner's choice of 2026-11-17: the program is portable, its `yavcu.ini` is there too) (about 0.5 MB for the generator; the scaling filters
  and repeat detection add theirs). Deleting it is safe: the program compiles again.

## How it works
### The cache (`src/output/shader_cache.{h,cpp}`, its pure parts in `src/core/shader_cache_format.{h,cpp}`)
- `CompileShader` (`src/output/shader_compile.cpp`), the one function every compile goes through (the frame generator, the
  scaling filters, repeat detection, the presenter's own shaders), looks in the cache first. On a miss it compiles as now and
  saves the bytecode; a failed save only means compiling again next time.
- The key is a 128-bit hash (two independent 64-bit FNV-1a hashes with different offsets) of: a format version, the HLSL
  text, the entry point, the target, every define (name and value, in order), the compile flags, the text the include handler
  can serve (for `ResourceInclude`: every entry's resource text and replaced line, in order; a caller passes it as an
  "include key" string, empty without an include handler), and the file version of the loaded `d3dcompiler_47.dll`. The
  cache follows content: a rebuild that changes no shader keeps the entries.
- One file per entry, named by the key in hex (`<32 hex digits>.cso`): a header (magic `YVSC`, format version, the key, the
  bytecode's size, an FNV-1a 64 checksum of the bytecode) and the bytecode. Written to a temporary file in the same folder and
  renamed into place. On load, an entry whose header, size or checksum does not match is ignored, compiled again and
  replaced; the log says so once per run.
- A hit sets the file's last-write time to now. At the program's start (the viewer and the checks), files of the folder whose
  last-write time is more than 90 days old are deleted.
- When the folder cannot be made or written, compiling works as today; the log says so once per run.
- The folder is set once at start with `SetShaderCacheFolder(path)`; without a call, or with an empty path, the cache is off
  (compiling as today). The viewer uses the folder `shader-cache` beside `yavcu.exe` (when it cannot be made or written there, the cache is off and the log says so once). The self-test and the UI
  check use a temporary folder of their own (they test the cold and the warm case themselves). The live check and the
  first-run check use the folder `shader-cache-checks` beside `yavcu.exe`, kept between check runs but never
  the owner's. The frc and engine checks leave the cache off. No check reads or writes the owner's cache.

### Abandoning a running compile, one shared worker for the generator
- The frame generator stops owning its compile thread. Its shaders are built on one compile worker shared by the program
  (`SharedCompileWorker()`, a `CompileAhead` that lives until the program ends). A build writes into a result object of its
  own (`std::shared_ptr`: the shader objects, the buffers and views it makes today, its state and error), holding a reference
  to the device; the generator keeps the same pointer and takes the objects when the state says built.
- `FrameGenerator::release()` no longer waits: it lets go of its result. A build still running finishes in the background,
  saves its bytecode to the cache, and its objects are released with the result. The next `start()` makes a new result; a
  kernel the abandoned build already saved is a cache hit.
- The scaling chain and repeat detection keep their own workers and their waits (their compiles are short; they get the
  cache too).
- Closing the program while a build runs waits for the kernel being compiled (at most about 2.3 s, the largest), and only on
  the first run after an update.

### Warming at start
- When the viewer's window opens (`MainWindow`, not in the checks unless a check asks for it), the shared worker loads or
  compiles the generator's 14 kernels to bytecode only (no device), at below-normal thread priority for that job. With a
  warm cache this is 14 file reads.
- A generator start that comes before warming has finished waits for it on the same worker (jobs run in order) and then
  finds every kernel in the cache; no kernel is compiled twice.

## Code layout
- `src/core/shader_cache_format.{h,cpp}` (new, pure): the key (`ShaderKey` from the inputs), the file's bytes (save and parse
  with the checks), the 90-day rule (which of a list of file times to delete).
- `src/output/shader_cache.{h,cpp}` (new): the folder, load and save on disk, the cleanup, `SetShaderCacheFolder`, the
  compiler's version.
- `src/output/shader_compile.{h,cpp}`: `CompileShader` gets an optional `include_key` and uses the cache; `ResourceInclude`
  gets `contentKey()`.
- `src/output/compile_ahead.{h,cpp}`: `SharedCompileWorker()`; a job can ask for below-normal priority.
- `src/output/frame_generator.{h,cpp}`: the result object; `release()` without waiting; `WarmGeneratorShaders()`.
- `src/ui/main_window.cpp` (warming at start), `src/app/main.cpp` (the folder for the viewer and the checks).

## Testing
- Unit: the key changes when any one input changes (text, entry, target, a define's name or value, flags, the include key,
  the compiler version) and not otherwise; save then parse gives the same bytes; a bad magic, a short file, a wrong size, a
  wrong checksum and a key that is not the file's are rejected; the 90-day rule on a list of times.
- Self-test (its own temporary cache folder): with an empty cache the generator compiles (the time printed) and the folder
  gets 14 entries; after `release()` a new `start()` is built in under 500 ms from the cache; its frames equal the first
  build's (a made frame compared byte for byte); a corrupted entry (one byte changed) is compiled again and replaced; a
  `release()` during a running compile returns in under 100 ms, and that compile still saves its entries; warming on an empty
  cache then a start: built in under 500 ms after warming ends. The self-test's other generator lines keep their limits (the
  "shaders ready within 10 s" line stays for the cold case).
- UI check: with the cache warmed first (on the check's folder), choosing Adaptive is active within 2 s (the existing 30 s line
  stays, for the cold case); turning it off while a cold compile runs does not stop the presents for more than 250 ms.
- Live check: its line "the program's own generator started N s after the warm-up" is expected near 0.1 s on a warm cache
  (printed, not judged; the live check's own kept folder is warm from its second run on; it warms at the window's start as the
  viewer does).
- The owner: on the first start after this update, Adaptive takes about 7 s once (or less, if warming had time); after that,
  instantly, also after a restart (owner step in HANDOFF).
