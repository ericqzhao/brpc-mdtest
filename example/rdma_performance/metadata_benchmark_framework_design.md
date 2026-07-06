# Metadata Benchmark Framework Design

## 1. Design Goals

This framework targets metadata performance benchmarking for multiple backend types instead of binding the benchmark engine to POSIX APIs only.

Supported backend categories:

- POSIX
- FUSE-based file systems
- Distributed file system SDK
- RPC metadata service
- Object storage metadata API
- User-defined metadata API

Core principles:

- Benchmark engine depends only on abstract interfaces.
- Metadata operations are provided entirely by backends.
- Phase-based scheduling with strict worker barriers.
- Thread workers own independent namespaces to avoid lock contention.
- Easy to add new phases and new backend implementations.
- Support both synchronous backends and asynchronous/pipelined execution models.

This design borrows the high-level idea from `mdtest`:

- phase-driven execution
- worker-private file sets
- barrier-synchronized measurement

But it differs in several important ways:

- backend-neutral operation model
- plugin-capable backend loading
- explicit phase registry and operation descriptors
- modern statistics pipeline
- configurable concurrency policy
- no POSIX-specific assumptions in engine internals

## 2. Reference From `rdma_performance/client.cpp`

The reference client under `brpc/example/rdma_performance/client.cpp` uses a practical concurrency model:

- one thread owns one request context
- each context initializes its own channel/state
- initial requests are issued up to `queue_depth`
- each completion callback records latency and immediately sends the next request
- global stop condition ends the pipeline

That model is a good fit for metadata benchmarking because it cleanly supports:

- per-worker private context
- fixed outstanding requests
- asynchronous backend implementation
- low lock contention
- throughput/latency co-measurement

The proposed framework generalizes that idea:

- each `Worker` owns its own `BackendSession`
- each `PhaseRunner` can execute with `outstanding_requests = N`
- synchronous backend can run in a simple loop
- asynchronous backend can use completion callbacks to refill the pipeline

## 3. Top-Level Architecture

```text
+--------------------------------------------------------------+
|                         BenchmarkApp                         |
| CLI / YAML / JSON / Plugin Loading / Result Export / Logging |
+--------------------------+-----------------------------------+
                           |
                           v
+--------------------------------------------------------------+
|                        BenchmarkEngine                       |
| phase scheduler | worker lifecycle | barrier | timing | stop |
+--------------------------+-----------------------------------+
                           |
          +----------------+----------------+
          |                                 |
          v                                 v
+------------------------+      +-----------------------------+
|      PhaseRegistry     |      |        WorkerManager        |
| phase definitions      |      | spawn threads / join / cpu  |
| phase ordering         |      | affinity / worker context   |
+------------------------+      +-----------------------------+
                                           |
                                           v
                        +--------------------------------------+
                        |                Worker                |
                        | plan iterator | phase executor       |
                        | backend session | local stats buffer |
                        +-----------------+--------------------+
                                          |
                                          v
                           +-------------------------------+
                           |       MetadataBackend         |
                           | create/delete/lookup/...      |
                           | sync or async session-based   |
                           +-------------------------------+
                                          |
                                          v
                           +-------------------------------+
                           | Backend Plugin Implementations |
                           | posix / fuse / rpc / sdk / ... |
                           +-------------------------------+
```

## 4. Major Modules and Responsibilities

### 4.1 App Layer

`BenchmarkApp` responsibilities:

- parse CLI
- load YAML/JSON config
- merge config sources
- load backend plugin
- build `BenchmarkPlan`
- invoke engine
- export summary

It should not:

- perform metadata operations
- manage worker internals directly
- compute per-op statistics

### 4.2 Engine Layer

`BenchmarkEngine` responsibilities:

- build runtime
- prepare workers
- run phases in configured order
- synchronize begin/end barriers
- start/stop phase timers
- collect per-worker results
- produce summary objects

It should not:

- know whether backend is POSIX/RPC/object storage
- generate file names directly inside phase logic
- hardcode phase sequence

### 4.3 Worker Layer

`Worker` responsibilities:

- own worker-local runtime context
- own backend session
- execute one phase on its own work items
- record operation latency into local buffers
- maintain worker-private namespace

It should not:

- coordinate other workers
- write global shared stats on every operation
- know global scheduling policy beyond current phase

### 4.4 Backend Layer

`MetadataBackend` responsibilities:

- expose metadata operations through abstract API
- create worker-local session/context
- translate abstract requests into real backend calls
- normalize result codes
- optionally support async pipeline

It should not:

- own benchmark barriers
- own phase ordering
- own report formatting

### 4.5 Workload Layer

`WorkloadGenerator` responsibilities:

- generate directory and file namespace
- support sequential/random names
- support nested layout
- map each worker to isolated target roots
- provide operation-specific item iterators

It should not:

- invoke backend
- collect stats

### 4.6 Statistics Layer

`StatisticsCollector` responsibilities:

- collect per-op latency samples
- aggregate per-worker and per-phase results
- compute percentiles
- compute throughput/OPS
- export CSV/JSON

It should avoid:

- high-frequency global locks
- one shared histogram updated by all threads directly

## 5. Core Abstractions

## 5.1 Operation Model

```cpp
enum class MetadataOpType {
  kCreate,
  kDelete,
  kLookup,
  kStat,
  kOpen,
  kClose,
  kRename,
  kMkdir,
  kRmdir,
  kReadDir,
  kCustom,
};
```

Each phase maps to one dominant operation type but may use a custom executor when needed.

Examples:

- `CreatePhase` => `kCreate`
- `LookupPhase` => `kLookup`
- `DeletePhase` => `kDelete`
- `PrepareDirsPhase` => may use `kMkdir`
- `MixedPhase` => may execute a weighted operation mix

## 5.2 Phase Model

```cpp
enum class PhaseKind {
  kInitialization,
  kPrepareDirs,
  kCreate,
  kLookup,
  kStat,
  kOpen,
  kClose,
  kReadDir,
  kRename,
  kDelete,
  kCleanup,
  kCustom,
};

struct PhaseConfig {
  std::string name;
  PhaseKind kind;
  bool enabled = true;
  uint32_t repeat = 1;
  uint32_t outstanding_requests = 1;
  std::optional<uint32_t> qps_limit;
  bool collect_latency = true;
  std::map<std::string, std::string> backend_hints;
};
```

Phase behavior is pluggable through a `PhaseExecutor` interface instead of hardcoding `if phase == create`.

```cpp
class IPhaseExecutor {
 public:
  virtual ~IPhaseExecutor() = default;
  virtual PhaseKind kind() const = 0;
  virtual PhasePlan BuildPlan(const BenchmarkConfig& cfg,
                              const WorkerPlan& worker_plan) const = 0;
  virtual PhaseResult Run(PhaseContext& ctx,
                          const PhasePlan& plan) = 0;
};
```

This makes new metadata operations extensible without touching engine scheduling logic.

## 5.3 Backend Interface

The engine should interact with a session-oriented backend interface.

```cpp
struct EntryHandle {
  uint64_t opaque = 0;
};

struct EntryId {
  std::string path;
  std::string parent;
  std::string name;
};

struct OpOptions {
  std::chrono::milliseconds timeout{0};
  uint32_t retry = 0;
  bool ignore_already_exists = false;
  bool ignore_not_found = false;
  std::map<std::string, std::string> hints;
};

struct OpResult {
  int code = 0;
  bool success = true;
  bool timeout = false;
  bool retry_exhausted = false;
  std::string message;
};

struct LookupResult : OpResult {
  bool exists = false;
  std::map<std::string, std::string> attrs;
};

struct OpenResult : OpResult {
  EntryHandle handle;
};

struct ReadDirEntry {
  std::string name;
  bool is_dir = false;
};

struct ReadDirResult : OpResult {
  std::vector<ReadDirEntry> entries;
};

class IBackendSession {
 public:
  virtual ~IBackendSession() = default;

  virtual OpResult Create(const EntryId& id, const OpOptions& opts) = 0;
  virtual OpResult Delete(const EntryId& id, const OpOptions& opts) = 0;
  virtual LookupResult Lookup(const EntryId& id, const OpOptions& opts) = 0;
  virtual OpenResult Open(const EntryId& id, const OpOptions& opts) = 0;
  virtual OpResult Close(const EntryHandle& h, const OpOptions& opts) = 0;
  virtual OpResult Rename(const EntryId& from,
                          const EntryId& to,
                          const OpOptions& opts) = 0;
  virtual OpResult Mkdir(const EntryId& id, const OpOptions& opts) = 0;
  virtual OpResult Rmdir(const EntryId& id, const OpOptions& opts) = 0;
  virtual ReadDirResult ReadDir(const EntryId& id, const OpOptions& opts) = 0;
};

class IMetadataBackend {
 public:
  virtual ~IMetadataBackend() = default;
  virtual std::string name() const = 0;
  virtual BackendCapabilities GetCapabilities() const = 0;
  virtual std::unique_ptr<IBackendSession> OpenSession(
      const WorkerRuntimeConfig& worker_cfg) = 0;
};
```

### Why session-oriented design matters

- POSIX backend can hold base path, file descriptor cache, open handles.
- RPC backend can hold channel, stub, auth token, queue, connection pool.
- SDK backend can hold client object, tenant context, namespace info.
- Object metadata backend can hold bucket, prefix, request signer.

This is cleaner than a stateless singleton backend and maps naturally to the reference `PerformanceTest` per-thread context model.

## 5.4 Optional Async Backend Extension

Not all backends need async behavior, but the framework should allow it without polluting the sync path.

```cpp
using Completion = std::function<void(OpResult)>;

class IAsyncBackendSession {
 public:
  virtual ~IAsyncBackendSession() = default;
  virtual bool SupportsAsync(MetadataOpType op) const = 0;
  virtual void CreateAsync(const EntryId& id,
                           const OpOptions& opts,
                           Completion cb) = 0;
  virtual void LookupAsync(const EntryId& id,
                           const OpOptions& opts,
                           std::function<void(LookupResult)> cb) = 0;
  // other async methods omitted for brevity
};
```

Execution policy:

- if backend does not implement async: worker uses sync loop
- if backend implements async and `outstanding_requests > 1`: worker runs a refill pipeline similar to `rdma_performance/client.cpp`

## 6. Worker Model

## 6.1 Worker Isolation

Each worker gets a private namespace:

```text
/root/test/run-20260706/worker-0000/
/root/test/run-20260706/worker-0001/
/root/test/run-20260706/worker-0002/
```

This prevents:

- directory-level lock contention
- file name collisions
- cross-worker state coupling
- noisy cleanup behavior

Each worker owns:

- `worker_id`
- CPU affinity setting
- backend session
- worker root directory
- workload plan
- local open-handle table
- local stats buffers

## 6.2 Worker Thread Model

Recommended model:

- one OS thread per worker
- optional pinning with `pthread_setaffinity_np`
- each worker executes phases sequentially
- within a phase, a worker may drive multiple in-flight requests

This gives two layers of concurrency:

- inter-worker concurrency: thread count
- intra-worker concurrency: outstanding requests

That is more flexible than mdtest-style pure one-op-per-thread loops.

## 6.3 Worker State Machine

```text
Created
  -> InitializingSession
  -> Ready
  -> WaitingPhaseStart
  -> RunningPhase
  -> WaitingPhaseFinish
  -> Reporting
  -> WaitingNextPhase
  -> Finalizing
  -> Stopped
```

Error transitions:

```text
RunningPhase -> ErrorObserved -> PolicyDecision
PolicyDecision -> Continue
PolicyDecision -> Retry
PolicyDecision -> AbortPhase
PolicyDecision -> StopBenchmark
```

## 7. Benchmark Engine Scheduling

## 7.1 Engine State Machine

```text
Created
  -> LoadingConfig
  -> LoadingBackend
  -> PreparingWorkload
  -> StartingWorkers
  -> RunningPhases
  -> Aggregating
  -> Exporting
  -> Completed
```

Failure path:

```text
RunningPhases -> FatalError -> StoppingWorkers -> ExportingPartial -> Completed
```

## 7.2 Phase Scheduling Flow

```text
for phase in configured_phases:
  if !phase.enabled:
    continue

  build worker-local phase plan
  barrier.enter_pre_phase()
  engine.set_phase_start_ts()
  barrier.release_all_workers()

  workers run independently

  workers mark local completion
  barrier.enter_post_phase()
  engine.set_phase_end_ts()
  aggregate per-worker phase stats
  emit per-phase result
```

## 7.3 Phase Barrier Contract

Each phase follows the same contract:

1. all workers reach pre-phase barrier
2. engine records a single phase start timestamp
3. workers start together
4. each worker completes its own item set
5. all workers reach post-phase barrier
6. engine records phase end timestamp
7. engine aggregates results
8. next phase starts

This ensures:

- no warmup work leaks into timing window
- no late worker extends one phase into another implicitly
- consistent cross-worker phase latency accounting

## 7.4 Recommended Barrier Implementation

Use C++20 `std::barrier` if available. For C++17 compatibility, provide a fallback reusable barrier.

```cpp
class ReusableBarrier {
 public:
  explicit ReusableBarrier(size_t count);
  void ArriveAndWait();

 private:
  std::mutex mu_;
  std::condition_variable cv_;
  size_t threshold_;
  size_t count_;
  size_t generation_;
};
```

The engine should own:

- `phase_begin_barrier`
- `phase_end_barrier`

or a single reusable barrier used twice per phase.

## 8. Workload Design

## 8.1 Workload Configuration

```cpp
struct WorkloadConfig {
  uint32_t files_per_worker = 100000;
  uint32_t dirs_per_worker = 1024;
  uint32_t directory_fanout = 128;
  uint32_t filename_length = 16;
  uint64_t random_seed = 1;
  bool sequential_names = true;
  bool random_names = false;
  bool nested_directories = true;
  uint32_t max_depth = 2;
  std::string root = "/test";
};
```

## 8.2 Namespace Planning

The planner should generate all item identities before the measured phase when feasible.

Example:

```text
/test/run-001/worker-0000/dir-0000/file-00000001
/test/run-001/worker-0000/dir-0000/file-00000002
/test/run-001/worker-0000/dir-0001/file-00000129
```

Advantages:

- no string generation noise inside hot path if precomputed
- repeatable workload
- easier validation and cleanup

The planner can offer two modes:

- `precomputed`: generate all entry IDs once
- `streaming`: generate on demand to reduce memory footprint

## 8.3 Operation Dependency Rules

Phase dependencies should be expressed explicitly:

- `lookup` depends on `create` success unless workload points to preexisting namespace
- `open` depends on objects existing
- `close` depends on `open` handle table
- `delete` may depend on `rename` output names if rename phase enabled

This should be represented by `PhasePlan`, not hidden inside backend code.

## 9. Statistics Design

## 9.1 What to Measure

Per phase:

- operation count
- elapsed time
- OPS
- average latency
- min
- max
- p50
- p90
- p95
- p99
- p99.9
- error count
- timeout count

Additional optional metrics:

- retry count
- bytes transferred for RPC/object backends
- backend-specific counters

## 9.2 Hot Path Strategy

Do not take a global lock per operation.

Recommended approach:

- each worker appends latency samples to a thread-local vector or histogram
- each worker updates thread-local counters only
- aggregation happens only after phase barrier

Example local recorder:

```cpp
struct LocalOpRecorder {
  uint64_t op_count = 0;
  uint64_t error_count = 0;
  uint64_t timeout_count = 0;
  uint64_t retry_count = 0;
  uint64_t total_latency_ns = 0;
  uint64_t min_latency_ns = std::numeric_limits<uint64_t>::max();
  uint64_t max_latency_ns = 0;
  std::vector<uint32_t> latency_us_samples;

  void Record(uint64_t latency_ns, const OpResult& result);
};
```

For very large sample counts, support an alternative histogram mode:

- HDR Histogram
- DDSketch
- t-digest

Recommended default:

- exact vector samples when sample count is manageable
- histogram mode when `files_per_worker * threads` is large

## 9.3 Statistics Class Layout

```cpp
struct PhaseMetrics {
  std::string phase_name;
  MetadataOpType op_type;
  uint64_t op_count = 0;
  uint64_t error_count = 0;
  uint64_t timeout_count = 0;
  double elapsed_sec = 0.0;
  double ops = 0.0;
  double avg_latency_us = 0.0;
  double min_latency_us = 0.0;
  double max_latency_us = 0.0;
  double p50_us = 0.0;
  double p90_us = 0.0;
  double p95_us = 0.0;
  double p99_us = 0.0;
  double p999_us = 0.0;
};

struct WorkerPhaseMetrics {
  uint32_t worker_id = 0;
  PhaseMetrics metrics;
};

struct BenchmarkSummary {
  std::vector<PhaseMetrics> overall_by_phase;
  std::vector<WorkerPhaseMetrics> per_worker_by_phase;
  std::map<std::string, std::string> environment;
};

class IStatsExporter {
 public:
  virtual ~IStatsExporter() = default;
  virtual void Export(const BenchmarkSummary& summary,
                      const std::string& output_path) = 0;
};
```

## 9.4 Timing Model

Requirements:

- phase timer starts after pre-phase barrier
- phase timer stops after all workers finish
- per-op latency is captured independently

Recommended timer API:

```cpp
class SteadyClock {
 public:
  using time_point = std::chrono::steady_clock::time_point;
  static time_point Now() noexcept;
  static uint64_t ToNanos(time_point start, time_point end) noexcept;
};
```

Per operation:

- capture start timestamp right before backend call
- capture end timestamp right after completion callback or sync return
- record latency in nanoseconds or microseconds

To reduce timer overhead:

- use `steady_clock`
- keep conversion simple
- avoid formatting or logging in hot path
- avoid global atomic timestamp updates per op

## 10. Failure Handling Model

## 10.1 Policy Definition

```cpp
enum class ErrorPolicy {
  kContinueOnError,
  kStopOnFirstError,
};

struct RetryPolicy {
  uint32_t max_retries = 0;
  std::chrono::milliseconds backoff{0};
};

struct FailurePolicy {
  ErrorPolicy error_policy = ErrorPolicy::kContinueOnError;
  RetryPolicy retry;
  bool ignore_already_exists = true;
  bool ignore_not_found = true;
};
```

## 10.2 Decision Rules

- `already exists` during create/mkdir:
  honor `ignore_already_exists`
- `not found` during delete/rmdir:
  honor `ignore_not_found`
- timeout:
  count timeout and apply retry policy
- fatal backend/session error:
  mark worker failed and let engine decide benchmark abort

## 10.3 Error Recording

Errors should be recorded in two places:

- local worker counters for fast-path aggregation
- bounded error sample log for diagnosis

Example:

```cpp
struct ErrorSample {
  uint32_t worker_id = 0;
  std::string phase_name;
  MetadataOpType op;
  int code = 0;
  std::string target;
  std::string message;
};
```

Keep only the first `N` samples per phase to avoid log explosion.

## 11. Plugin Architecture

## 11.1 Backend Factory Interface

```cpp
class IBackendFactory {
 public:
  virtual ~IBackendFactory() = default;
  virtual std::string BackendName() const = 0;
  virtual std::unique_ptr<IMetadataBackend> Create(
      const BackendConfig& cfg) = 0;
};
```

## 11.2 Static Registration

Useful for built-in backends:

```cpp
class BackendRegistry {
 public:
  static BackendRegistry& Instance();
  void Register(std::unique_ptr<IBackendFactory> factory);
  IBackendFactory* Find(const std::string& name) const;
};
```

Built-in examples:

- `PosixBackendFactory`
- `MockBackendFactory`
- `MemoryBackendFactory`

## 11.3 Dynamic Plugin Loading

For external backends:

```cpp
extern "C" IBackendFactory* CreateBackendFactory();
extern "C" void DestroyBackendFactory(IBackendFactory*);
```

Plugin loader responsibilities:

- `dlopen`
- validate ABI version
- get factory symbols
- create factory
- own plugin handle lifetime

Plugin metadata:

```cpp
struct PluginDescriptor {
  uint32_t abi_version = 1;
  std::string backend_name;
  std::string vendor;
  std::string version;
};
```

CLI examples:

```bash
--backend posix
--backend rpc
--backend-plugin ./libquarkfs_backend.so
```

## 12. Configuration Model

## 12.1 Unified Config Structure

```cpp
struct BenchmarkConfig {
  std::string backend = "posix";
  std::string backend_plugin;
  uint32_t threads = 64;
  uint32_t outstanding_requests = 1;
  std::optional<uint32_t> qps_limit;
  std::vector<uint32_t> worker_affinity;
  WorkloadConfig workload;
  FailurePolicy failure;
  std::vector<PhaseConfig> phases;
  BackendConfig backend_config;
  OutputConfig output;
};
```

## 12.2 Example YAML

```yaml
backend: quarkfs
backend_plugin: ./libquarkfs_backend.so
threads: 64
outstanding_requests: 16
worker_affinity: [0, 1, 2, 3, 4, 5, 6, 7]

workload:
  root: /test
  files_per_worker: 100000
  dirs_per_worker: 1024
  directory_fanout: 128
  filename_length: 18
  sequential_names: true
  nested_directories: true
  max_depth: 2
  random_seed: 12345

failure:
  error_policy: continue_on_error
  ignore_already_exists: true
  ignore_not_found: true
  retry:
    max_retries: 3
    backoff_ms: 1

phases:
  - name: init
    kind: initialization
    enabled: true
  - name: create
    kind: create
    enabled: true
    outstanding_requests: 16
  - name: lookup
    kind: lookup
    enabled: true
    outstanding_requests: 32
  - name: delete
    kind: delete
    enabled: true

output:
  console: true
  csv: ./result.csv
  json: ./result.json

backend_config:
  endpoint: 10.0.0.1:9000
  tenant: bench
  timeout_ms: 1000
```

## 12.3 CLI Override Rules

Priority:

1. CLI
2. JSON/YAML config file
3. backend defaults
4. framework defaults

Examples:

```bash
mdbench --config bench.yaml --threads 128 --backend rpc
mdbench --config bench.json --phases create,lookup,delete
```

## 13. Recommended Directory Structure

```text
mdbench/
  CMakeLists.txt
  README.md
  include/mdbench/
    api/
      backend.h
      backend_async.h
      phase.h
      workload.h
      result.h
      plugin.h
    core/
      benchmark_config.h
      benchmark_engine.h
      worker.h
      worker_context.h
      runtime.h
      barrier.h
      timer.h
      status.h
    stats/
      local_recorder.h
      aggregator.h
      histogram.h
      exporter.h
    workload/
      namespace_planner.h
      name_generator.h
      item_iterator.h
    plugin/
      backend_registry.h
      plugin_loader.h
    util/
      cpu_affinity.h
      json.h
      yaml.h
      cli.h
  src/
    core/
      benchmark_engine.cpp
      worker.cpp
      runtime.cpp
      barrier.cpp
    phase/
      create_phase.cpp
      lookup_phase.cpp
      stat_phase.cpp
      open_phase.cpp
      close_phase.cpp
      readdir_phase.cpp
      rename_phase.cpp
      delete_phase.cpp
    stats/
      local_recorder.cpp
      aggregator.cpp
      csv_exporter.cpp
      json_exporter.cpp
    workload/
      namespace_planner.cpp
      sequential_name_generator.cpp
      random_name_generator.cpp
    plugin/
      backend_registry.cpp
      plugin_loader.cpp
    backends/
      posix/
        posix_backend.cpp
      memory/
        memory_backend.cpp
      mock/
        mock_backend.cpp
    app/
      main.cpp
      config_loader.cpp
  plugins/
    quarkfs/
      CMakeLists.txt
      quarkfs_backend.cpp
    rpc/
      CMakeLists.txt
      rpc_backend.cpp
  tests/
    unit/
    integration/
    benchmark/
  docs/
    architecture.md
    plugin_abi.md
    config_examples.md
```

## 14. Class Relationship Overview

```text
BenchmarkApp
  -> ConfigLoader
  -> PluginLoader
  -> BackendRegistry
  -> BenchmarkEngine

BenchmarkEngine
  -> WorkerManager
  -> PhaseRegistry
  -> StatisticsAggregator
  -> ResultExporter

WorkerManager
  -> Worker[0..N-1]

Worker
  -> WorkerContext
  -> IBackendSession
  -> IPhaseExecutor
  -> LocalOpRecorder

IMetadataBackend
  -> PosixBackend
  -> RpcBackend
  -> QuarkFSBackend
  -> MemoryBackend
  -> MockBackend
```

## 15. UML Sketch

```text
+------------------+        +--------------------+
|  BenchmarkApp    |------->|  BenchmarkEngine   |
+------------------+        +--------------------+
          |                           |
          |                           +------------------+
          |                           |                  |
          v                           v                  v
+------------------+       +----------------+   +----------------------+
|  PluginLoader    |       | WorkerManager  |   | StatisticsAggregator |
+------------------+       +----------------+   +----------------------+
          |                           |
          v                           v
+------------------+       +----------------+
| IBackendFactory  |       | Worker         |
+------------------+       +----------------+
          |                           |
          v                           v
+------------------+       +----------------------+
| IMetadataBackend |------>| IBackendSession      |
+------------------+       +----------------------+
                                     |
                                     v
                           +----------------------+
                           | IPhaseExecutor       |
                           +----------------------+
```

## 16. Detailed Phase Execution Pattern

## 16.1 Synchronous Backend

Worker hot loop:

```cpp
for (const auto& item : plan.items) {
  auto start = SteadyClock::Now();
  auto result = session->Create(item, opts);
  auto end = SteadyClock::Now();
  recorder.Record(SteadyClock::ToNanos(start, end), result);
  if (ShouldStop(result)) {
    break;
  }
}
```

Advantages:

- simple
- deterministic
- easy to debug

## 16.2 Asynchronous Pipeline Backend

Modeled after the reference brpc client:

```text
1. worker enters phase
2. issue min(outstanding_requests, remaining_items)
3. each completion:
   - record latency
   - update counters
   - issue next request if items remain
4. when inflight == 0 and items exhausted:
   - phase complete
```

Pseudo-code:

```cpp
class AsyncPhaseDriver {
 public:
  void Start() {
    for (uint32_t i = 0; i < initial_credit_; ++i) {
      SubmitNext();
    }
    WaitDone();
  }

 private:
  void SubmitNext();
  void OnComplete(OpResult result, uint64_t latency_ns);
};
```

This is the exact place where the `rdma_performance/client.cpp` design should be reused.

## 17. Directory Preparation Strategy

Directory preparation should be explicit and outside measured phases unless the user enables `mkdir` benchmarking itself.

Recommended separation:

- `Initialization`:
  load plugin, validate config, prepare sessions
- `PrepareDirs`:
  create worker root and fanout directories
- `Create`:
  measure file creation only

This avoids mixing directory bootstrap with file metadata performance.

## 18. Result Output

## 18.1 Console Summary

Suggested output:

```text
Phase=create
  ops=6400000 elapsed=12.53s ops/s=510774.1
  avg=88.4us min=21us max=7402us p50=73us p90=130us p95=165us p99=320us p99.9=1105us
  errors=0 timeouts=0
```

## 18.2 CSV Schema

One row per phase:

```text
phase,worker_id,op_count,elapsed_sec,ops,avg_us,min_us,max_us,p50_us,p90_us,p95_us,p99_us,p999_us,error_count,timeout_count
```

Rules:

- `worker_id = -1` means aggregated phase summary
- worker-specific rows are appended after aggregate row

## 18.3 JSON Schema

```json
{
  "backend": "quarkfs",
  "threads": 64,
  "run_id": "2026-07-06T12:00:00Z",
  "phases": [
    {
      "name": "create",
      "metrics": {
        "op_count": 6400000,
        "elapsed_sec": 12.53,
        "ops": 510774.1,
        "avg_latency_us": 88.4,
        "p99_us": 320.0,
        "error_count": 0,
        "timeout_count": 0
      }
    }
  ]
}
```

## 19. Extensibility Strategy

## 19.1 Add a New Backend

Implement:

1. `IMetadataBackend`
2. `IBackendSession`
3. backend factory registration
4. config schema mapping

No engine changes should be required.

## 19.2 Add a New Metadata Operation

Implement:

1. extend `MetadataOpType`
2. add backend API method if it is a first-class operation
3. add `PhaseKind` if needed
4. implement `IPhaseExecutor`
5. register phase in `PhaseRegistry`

No worker-manager changes should be required.

## 19.3 Add Backend-Specific Extended Metrics

Use extension fields:

```cpp
using MetricValue = std::variant<int64_t, double, std::string>;

struct ExtendedMetrics {
  std::map<std::string, MetricValue> values;
};
```

Examples:

- RPC retries
- server CPU reported by backend
- object metadata cache hit ratio

## 20. Recommended C++17/20 Engineering Practices

- Use `std::unique_ptr` for ownership.
- Avoid inheritance where simple value objects suffice.
- Keep backend ABI surface small.
- Prefer `std::chrono` over ad-hoc integer timestamps.
- Keep interfaces in `include/`, implementations in `src/`.
- Make phase executors stateless where possible.
- Use thread-local or worker-local buffers for hot metrics.
- Add unit tests for planner, aggregator, and failure-policy logic.
- Add integration tests using `MockBackend` and `MemoryBackend`.

For compatibility:

- core implementation should compile under C++17
- use C++20 features like `std::barrier` only behind feature guards

## 21. Suggested Minimal Viable Implementation Order

Phase 1:

- config loader
- benchmark engine
- worker manager
- reusable barrier
- workload planner
- local stats recorder
- aggregate stats
- CSV/JSON exporters
- built-in `PosixBackend`
- built-in `MemoryBackend`
- phases: `prepare_dirs`, `create`, `lookup`, `delete`

Phase 2:

- `open`, `close`, `readdir`, `rename`
- error retry policy
- worker affinity
- histogram mode
- plugin loader

Phase 3:

- async backend session
- fixed QPS controller
- backend-specific metrics
- multi-tenant workload support
- mixed workload phases

## 22. Key Pseudocode Skeleton

This section connects the abstractions into an implementable core.

### 22.1 Engine Skeleton

```cpp
class BenchmarkEngine {
 public:
  explicit BenchmarkEngine(BenchmarkConfig config,
                           std::unique_ptr<IMetadataBackend> backend,
                           std::unique_ptr<IPhaseRegistry> phase_registry,
                           std::unique_ptr<IStatsExporter> exporter);

  BenchmarkSummary Run();

 private:
  void PrepareRuntime();
  void StartWorkers();
  void RunPhase(const PhaseConfig& phase_cfg);
  void StopWorkers();
  void AggregatePhase(const PhaseConfig& phase_cfg);

  BenchmarkConfig config_;
  std::unique_ptr<IMetadataBackend> backend_;
  std::unique_ptr<IPhaseRegistry> phase_registry_;
  std::unique_ptr<IStatsExporter> exporter_;
  std::unique_ptr<WorkerManager> worker_manager_;
  std::unique_ptr<NamespacePlanner> planner_;
  std::unique_ptr<ReusableBarrier> barrier_;
  BenchmarkSummary summary_;
};
```

Suggested `Run()` flow:

```cpp
BenchmarkSummary BenchmarkEngine::Run() {
  PrepareRuntime();
  StartWorkers();
  for (const auto& phase : config_.phases) {
    if (!phase.enabled) {
      continue;
    }
    RunPhase(phase);
  }
  StopWorkers();
  exporter_->Export(summary_, config_.output.json);
  return summary_;
}
```

### 22.2 Worker Skeleton

```cpp
class Worker {
 public:
  Worker(WorkerContext ctx,
         std::unique_ptr<IBackendSession> session,
         WorkerMailbox* mailbox,
         ReusableBarrier* barrier);

  void Start();
  void Join();

 private:
  void ThreadMain();
  WorkerPhaseMetrics ExecutePhase(const AssignedPhase& assigned);
  WorkerPhaseMetrics ExecuteSyncPhase(PhaseContext& ctx,
                                      const PhasePlan& plan,
                                      IPhaseExecutor& executor);
  WorkerPhaseMetrics ExecuteAsyncPhase(PhaseContext& ctx,
                                       const PhasePlan& plan,
                                       IPhaseExecutor& executor,
                                       IAsyncBackendSession& async_session);

  WorkerContext ctx_;
  std::unique_ptr<IBackendSession> session_;
  WorkerMailbox* mailbox_;
  ReusableBarrier* barrier_;
  std::thread thread_;
};
```

Suggested worker loop:

```cpp
void Worker::ThreadMain() {
  ctx_.state = WorkerState::kReady;
  for (;;) {
    AssignedPhase assigned = mailbox_->WaitNextPhase(ctx_.worker_id);
    if (assigned.stop) {
      break;
    }

    barrier_->ArriveAndWait();
    ctx_.state = WorkerState::kRunningPhase;
    auto result = ExecutePhase(assigned);
    mailbox_->PublishResult(ctx_.worker_id, std::move(result));
    ctx_.state = WorkerState::kWaitingPhaseFinish;
    barrier_->ArriveAndWait();
  }
  ctx_.state = WorkerState::kStopped;
}
```

### 22.3 Async Refill Driver Skeleton

This is the generalized form of the `rdma_performance/client.cpp` pattern.

```cpp
class AsyncPhaseDriver {
 public:
  AsyncPhaseDriver(PhaseContext& ctx,
                   PhasePlan plan,
                   IPhaseExecutor& executor,
                   IAsyncBackendSession& session,
                   LocalOpRecorder& recorder);

  WorkerPhaseMetrics Run();

 private:
  void SubmitUntilCreditFull();
  void SubmitOne(const WorkItem& item);
  void OnComplete(const WorkItem& item,
                  OpResult result,
                  uint64_t latency_ns);
  bool ShouldStop(const OpResult& result) const;

  PhaseContext& ctx_;
  PhasePlan plan_;
  IPhaseExecutor& executor_;
  IAsyncBackendSession& session_;
  LocalOpRecorder& recorder_;
  std::atomic<uint32_t> inflight_{0};
  std::atomic<bool> stop_{false};
  uint32_t cursor_ = 0;
  std::mutex done_mu_;
  std::condition_variable done_cv_;
};
```

Execution logic:

```text
SubmitUntilCreditFull
  while inflight < outstanding && cursor < item_count:
    capture start_ts
    issue async op
    inflight++

OnComplete
  inflight--
  record latency/result
  if policy allows and items remain:
    SubmitUntilCreditFull
  else if inflight == 0 and no remaining items:
    signal done
```

### 22.4 Phase Registry Skeleton

```cpp
class IPhaseRegistry {
 public:
  virtual ~IPhaseRegistry() = default;
  virtual IPhaseExecutor* Find(PhaseKind kind) const = 0;
};

class DefaultPhaseRegistry : public IPhaseRegistry {
 public:
  DefaultPhaseRegistry();
  IPhaseExecutor* Find(PhaseKind kind) const override;

 private:
  std::unordered_map<PhaseKind, std::unique_ptr<IPhaseExecutor>> executors_;
};
```

### 22.5 Namespace Planner Skeleton

```cpp
struct WorkItem {
  MetadataOpType op;
  EntryId target;
  std::optional<EntryId> rename_dest;
};

struct WorkerPlan {
  uint32_t worker_id = 0;
  std::string worker_root;
  std::vector<EntryId> files;
  std::vector<EntryId> dirs;
};

class NamespacePlanner {
 public:
  explicit NamespacePlanner(WorkloadConfig cfg);
  std::vector<WorkerPlan> Build(uint32_t worker_count) const;
};
```

### 22.6 Statistics Aggregator Skeleton

```cpp
class StatisticsAggregator {
 public:
  PhaseMetrics AggregatePhase(
      std::string_view phase_name,
      MetadataOpType op,
      std::span<const WorkerPhaseMetrics> worker_metrics) const;

 private:
  static PercentileSet ComputePercentiles(
      std::vector<uint32_t>& all_latency_us);
};
```

### 22.7 Why This Skeleton Matters

This decomposition ensures the following code ownership boundaries:

- engine owns scheduling and barriers
- worker owns execution context and session lifetime
- phase executor owns operation semantics
- backend session owns actual metadata calls
- async driver owns outstanding-request refill logic
- aggregator owns statistics math

That keeps the benchmark framework extensible without central classes turning into switch-heavy god objects.

## 23. Final Design Summary

The key architectural decision is to separate:

- engine orchestration
- phase execution
- workload planning
- backend operation implementation
- statistics aggregation

The most important departure from `mdtest` is that metadata operations are not represented as direct file-system syscalls inside the benchmark logic. Instead:

- the engine orchestrates phases
- workers drive isolated plans
- backend sessions implement metadata semantics
- phase executors adapt operation flow

To reuse the useful part of `brpc/example/rdma_performance/client.cpp`, the framework should treat each worker as an independent execution context and optionally allow an outstanding-request refill pipeline for asynchronous metadata backends. That gives the framework a path to benchmark not only POSIX file systems, but also RPC metadata services, distributed metadata SDKs, and object metadata APIs under the same benchmark core.
