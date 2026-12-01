#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "choreo/document/document_store.hpp"

namespace choreo::document {

bool GenerationInputsMatch(const Document& left, const Document& right,
                           const std::string& trajectoryId);
std::size_t DefaultGenerationWorkerCount();

class GenerationProcess {
 public:
  GenerationProcess(const std::filesystem::path& executable,
                    const DocumentStore& store, const std::string& trajectoryId,
                    const std::string& progressUrl = {},
                    std::shared_ptr<const Document> inputSnapshot = {},
                    bool inheritOutput = false);
  ~GenerationProcess();
  GenerationProcess(const GenerationProcess&) = delete;
  GenerationProcess& operator=(const GenerationProcess&) = delete;

  bool Poll();
  void Wait();
  void Cancel();
  std::int64_t ProcessId() const;
  Trajectory TakeResult(const DocumentStore& store);
  void CommitResult(DocumentStore& store);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}