#include "mdbench/backend.h"

#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>

namespace mdbench {

namespace {

class MemoryBackendSession final : public IBackendSession {
 public:
  explicit MemoryBackendSession(std::shared_ptr<std::unordered_set<std::string>> files,
                                std::shared_ptr<std::unordered_set<std::string>> dirs,
                                std::shared_ptr<std::mutex> mu)
      : files_(std::move(files)), dirs_(std::move(dirs)), mu_(std::move(mu)) {}

  OpResult Create(const EntryId& id, const OpOptions& opts) override {
    std::lock_guard<std::mutex> lock(*mu_);
    if (files_->insert(id.path).second) {
      return {};
    }
    return OpResult{1, opts.ignore_already_exists, false, false, "already exists"};
  }

  OpResult Delete(const EntryId& id, const OpOptions& opts) override {
    std::lock_guard<std::mutex> lock(*mu_);
    if (files_->erase(id.path) > 0) {
      return {};
    }
    return OpResult{2, opts.ignore_not_found, false, false, "not found"};
  }

  LookupResult Lookup(const EntryId& id, const OpOptions&) override {
    std::lock_guard<std::mutex> lock(*mu_);
    LookupResult result;
    result.exists = files_->find(id.path) != files_->end();
    result.success = result.exists;
    result.code = result.exists ? 0 : 2;
    result.message = result.exists ? "" : "not found";
    return result;
  }

  OpResult Mkdir(const EntryId& id, const OpOptions& opts) override {
    std::lock_guard<std::mutex> lock(*mu_);
    if (dirs_->insert(id.path).second) {
      return {};
    }
    return OpResult{1, opts.ignore_already_exists, false, false, "already exists"};
  }

 private:
  std::shared_ptr<std::unordered_set<std::string>> files_;
  std::shared_ptr<std::unordered_set<std::string>> dirs_;
  std::shared_ptr<std::mutex> mu_;
};

class MemoryBackend final : public IMetadataBackend {
 public:
  MemoryBackend()
      : files_(std::make_shared<std::unordered_set<std::string>>()),
        dirs_(std::make_shared<std::unordered_set<std::string>>()),
        mu_(std::make_shared<std::mutex>()) {}

  std::string Name() const override { return "memory"; }

  BackendCapabilities GetCapabilities() const override { return {}; }

  std::unique_ptr<IBackendSession> OpenSession(const WorkerRuntimeConfig&) override {
    return std::make_unique<MemoryBackendSession>(files_, dirs_, mu_);
  }

 private:
  std::shared_ptr<std::unordered_set<std::string>> files_;
  std::shared_ptr<std::unordered_set<std::string>> dirs_;
  std::shared_ptr<std::mutex> mu_;
};

class PosixBackend;

}  // namespace

std::unique_ptr<IMetadataBackend> CreateBuiltinBackend(const std::string& backend_name,
                                                       const BackendConfig&) {
  if (backend_name == "memory") {
    return std::make_unique<MemoryBackend>();
  }
  if (backend_name == "posix") {
    extern std::unique_ptr<IMetadataBackend> CreatePosixBackend();
    return CreatePosixBackend();
  }
  return nullptr;
}

}  // namespace mdbench
