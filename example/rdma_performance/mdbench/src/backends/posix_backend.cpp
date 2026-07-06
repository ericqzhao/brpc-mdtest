#include "mdbench/backend.h"

#include <filesystem>
#include <fstream>
#include <memory>

namespace mdbench {

namespace fs = std::filesystem;

namespace {

OpResult FromException(const fs::filesystem_error& e) {
  return OpResult{1, false, false, false, e.what()};
}

class PosixBackendSession final : public IBackendSession {
 public:
  OpResult Create(const EntryId& id, const OpOptions& opts) override {
    try {
      std::ofstream out(id.path, std::ios::binary | std::ios::trunc);
      if (!out.is_open()) {
        return OpResult{1, false, false, false, "open failed"};
      }
      return {};
    } catch (const fs::filesystem_error& e) {
      return FromException(e);
    }
  }

  OpResult Delete(const EntryId& id, const OpOptions& opts) override {
    try {
      if (fs::remove(id.path)) {
        return {};
      }
      return OpResult{2, opts.ignore_not_found, false, false, "not found"};
    } catch (const fs::filesystem_error& e) {
      return FromException(e);
    }
  }

  LookupResult Lookup(const EntryId& id, const OpOptions&) override {
    LookupResult result;
    try {
      result.exists = fs::exists(id.path);
      result.success = result.exists;
      result.code = result.exists ? 0 : 2;
      result.message = result.exists ? "" : "not found";
      return result;
    } catch (const fs::filesystem_error& e) {
      result = {};
      result.success = false;
      result.code = 1;
      result.message = e.what();
      return result;
    }
  }

  OpResult Mkdir(const EntryId& id, const OpOptions& opts) override {
    try {
      if (fs::create_directories(id.path) || fs::exists(id.path)) {
        if (fs::exists(id.path)) {
          return OpResult{0, true, false, false, ""};
        }
        return {};
      }
      return OpResult{1, opts.ignore_already_exists, false, false, "mkdir failed"};
    } catch (const fs::filesystem_error& e) {
      return FromException(e);
    }
  }
};

class PosixBackend final : public IMetadataBackend {
 public:
  std::string Name() const override { return "posix"; }

  BackendCapabilities GetCapabilities() const override { return {}; }

  std::unique_ptr<IBackendSession> OpenSession(const WorkerRuntimeConfig&) override {
    return std::make_unique<PosixBackendSession>();
  }
};

}  // namespace

std::unique_ptr<IMetadataBackend> CreatePosixBackend() {
  return std::make_unique<PosixBackend>();
}

}  // namespace mdbench
