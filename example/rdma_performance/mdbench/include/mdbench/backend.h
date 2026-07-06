#pragma once

#include <memory>
#include <string>

#include "mdbench/types.h"

namespace mdbench {

class IBackendSession {
 public:
  virtual ~IBackendSession() = default;

  virtual OpResult Create(const EntryId& id, const OpOptions& opts) = 0;
  virtual OpResult Delete(const EntryId& id, const OpOptions& opts) = 0;
  virtual LookupResult Lookup(const EntryId& id, const OpOptions& opts) = 0;
  virtual OpResult Mkdir(const EntryId& id, const OpOptions& opts) = 0;
};

class IMetadataBackend {
 public:
  virtual ~IMetadataBackend() = default;
  virtual std::string Name() const = 0;
  virtual BackendCapabilities GetCapabilities() const = 0;
  virtual std::unique_ptr<IBackendSession> OpenSession(
      const WorkerRuntimeConfig& worker_cfg) = 0;
};

std::unique_ptr<IMetadataBackend> CreateBuiltinBackend(
    const std::string& backend_name,
    const BackendConfig& config);

}  // namespace mdbench
