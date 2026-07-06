#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace mdbench {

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

enum class PhaseKind {
  kInitialization,
  kPrepareDirs,
  kCreate,
  kLookup,
  kDelete,
};

enum class ErrorPolicy {
  kContinueOnError,
  kStopOnFirstError,
};

struct EntryHandle {
  std::uint64_t opaque = 0;
};

struct EntryId {
  std::string path;
  std::string parent;
  std::string name;
};

struct RetryPolicy {
  std::uint32_t max_retries = 0;
  std::chrono::milliseconds backoff{0};
};

struct FailurePolicy {
  ErrorPolicy error_policy = ErrorPolicy::kContinueOnError;
  RetryPolicy retry;
  bool ignore_already_exists = true;
  bool ignore_not_found = true;
};

struct OpOptions {
  std::chrono::milliseconds timeout{0};
  std::uint32_t retry = 0;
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

struct WorkloadConfig {
  std::uint32_t files_per_worker = 1000;
  std::uint32_t dirs_per_worker = 16;
  std::uint32_t directory_fanout = 16;
  std::uint32_t filename_length = 16;
  std::uint64_t random_seed = 1;
  bool sequential_names = true;
  bool nested_directories = true;
  std::uint32_t max_depth = 2;
  std::string root = "/tmp/mdbench";
};

struct PhaseConfig {
  std::string name;
  PhaseKind kind = PhaseKind::kCreate;
  bool enabled = true;
  std::uint32_t repeat = 1;
  std::uint32_t outstanding_requests = 1;
  std::optional<std::uint32_t> qps_limit;
  bool collect_latency = true;
  std::map<std::string, std::string> backend_hints;
};

struct OutputConfig {
  bool console = true;
  std::string csv;
  std::string json;
};

struct BackendConfig {
  std::map<std::string, std::string> params;
};

struct BenchmarkConfig {
  std::string backend = "memory";
  std::uint32_t threads = 4;
  std::uint32_t outstanding_requests = 1;
  std::vector<std::uint32_t> worker_affinity;
  WorkloadConfig workload;
  FailurePolicy failure;
  std::vector<PhaseConfig> phases;
  BackendConfig backend_config;
  OutputConfig output;
};

struct WorkItem {
  MetadataOpType op = MetadataOpType::kCreate;
  EntryId target;
  std::optional<EntryId> rename_dest;
};

struct WorkerPlan {
  std::uint32_t worker_id = 0;
  std::string worker_root;
  std::vector<EntryId> files;
  std::vector<EntryId> dirs;
};

struct PhasePlan {
  PhaseKind kind = PhaseKind::kCreate;
  std::string name;
  std::vector<WorkItem> items;
  OpOptions options;
  std::uint32_t outstanding_requests = 1;
};

struct WorkerRuntimeConfig {
  std::uint32_t worker_id = 0;
  std::string worker_root;
};

struct BackendCapabilities {
  bool supports_create = true;
  bool supports_delete = true;
  bool supports_lookup = true;
  bool supports_mkdir = true;
};

}  // namespace mdbench
