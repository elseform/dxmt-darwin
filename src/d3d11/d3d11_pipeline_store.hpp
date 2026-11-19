#pragma once
#include "Metal.hpp"
#include "sha1/sha1_util.hpp"
#include "log/log.hpp"
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace dxmt {
// Little-endian, field-by-field encoding. No native layouts or handles on disk.
struct PipelineBytes {
  std::vector<uint8_t> bytes;
  size_t cursor = 0;
  void put(uint32_t v) { for (int i = 0; i < 4; ++i) bytes.push_back(v >> (i * 8)); }
  uint32_t get() {
    if (bytes.size() - cursor < 4) throw std::runtime_error("truncated pipeline record");
    uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= uint32_t(bytes[cursor++]) << (i * 8); return v;
  }
  void digest(Sha1Digest d) { bytes.insert(bytes.end(), d.data, d.data + 20); }
  Sha1Digest digest() {
    if (bytes.size() - cursor < 20) throw std::runtime_error("truncated shader digest");
    Sha1Digest d; std::copy_n(bytes.data() + cursor, 20, d.data); cursor += 20; return d;
  }
  bool end() const { return cursor == bytes.size(); }
};
enum class RecordedPipelineKind : uint32_t { Graphics, Compute, Geometry, Tessellation };
enum class PipelineResult : uint32_t { Requested, Compiled, Failed, Unsupported };
struct PipelineRecord {
  RecordedPipelineKind kind;
  PipelineResult result;
  PipelineBytes description;
};
class PipelineStore {
public:
  PipelineStore(WMT::Device device, WMTMetalVersion version, uint64_t max_object_groups);
  ~PipelineStore();
  PipelineStore(const PipelineStore&) = delete;
  void stop(); // Compiler workers must be drained before this call.
  bool enabled() const;
  void blob(Sha1Digest digest, std::span<const uint8_t> bytes);
  std::vector<uint8_t> blob(Sha1Digest digest);
  Sha1Digest request(RecordedPipelineKind kind, const PipelineBytes& description, bool supported);
  void complete(Sha1Digest key, bool success);
  std::vector<PipelineRecord> records();
  bool checkpoint(); // Publishes the portable records; Metal archives are published once, below.
  // After startup preparation: a complete run replaces the prepared archives
  // and folds the session archives into them; a canceled run publishes none.
  void prepared(bool complete);

  // One archive mutation/serialization lock for every pipeline kind. Archive
  // failures retry the exact same production descriptor without any archive.
  WMT::Reference<WMT::RenderPipelineState> create(WMT::Device, WMTRenderPipelineInfo, WMT::Reference<WMT::Error>&);
  WMT::Reference<WMT::RenderPipelineState> create(WMT::Device, WMTMeshRenderPipelineInfo, WMT::Reference<WMT::Error>&);
  WMT::Reference<WMT::ComputePipelineState> create(WMT::Device, WMTComputePipelineInfo, WMT::Reference<WMT::Error>&);
private:
  // Metal cannot serialize an archive that was already serialized or loaded
  // from a file once a render pipeline pairs an archived vertex function with
  // a new fragment function ("expecting 'fragment' stage in pipeline no. N").
  // Each archive object is therefore serialized at most once: preparation
  // writes the prepared archive, gameplay writes a session archive at exit,
  // and lookups use both. Each archive holds one pipeline shape.
  enum class ArchiveShape : unsigned { Render, RenderNoFragment, Mesh, MeshNoFragment, Compute, Count };
  struct Archive {
    WMT::Reference<WMT::BinaryArchive> lookup, session_lookup, mutable_archive;
    bool dirty = false;
  };
  template<class Info> static ArchiveShape shape(const Info& info) {
    if constexpr (std::is_same_v<Info, WMTComputePipelineInfo>) return ArchiveShape::Compute;
    else if constexpr (std::is_same_v<Info, WMTMeshRenderPipelineInfo>)
      return info.fragment_function ? ArchiveShape::Mesh : ArchiveShape::MeshNoFragment;
    else return info.fragment_function ? ArchiveShape::Render : ArchiveShape::RenderNoFragment;
  }
  template<class Info> auto create_impl(WMT::Device device, Info info, WMT::Reference<WMT::Error>& error) {
    auto make = [&] {
      if constexpr (std::is_same_v<Info, WMTComputePipelineInfo>)
        return device.newComputePipelineState(info, error);
      else return device.newRenderPipelineState(info, error);
    };
    auto& archive = archives_[unsigned(shape(info))];
    // Disabled/unavailable caches, including Wine, use the original parallel
    // creation path. Only devices with archives need serialization.
    if (!archive.lookup && !archive.session_lookup && !archive.mutable_archive) return make();
    std::lock_guard lock(archive_mutex_);
    obj_handle_t lookups[2]; unsigned num_lookups = 0;
    if (archive.lookup) lookups[num_lookups++] = archive.lookup.handle;
    if (archive.session_lookup) lookups[num_lookups++] = archive.session_lookup.handle;
    if (num_lookups) {
      info.binary_archives_for_lookup.set(lookups);
      info.num_binary_archives_for_lookup = num_lookups;
      info.fail_on_binary_archive_miss = diagnostic_;
    }
    if (archive.mutable_archive) info.binary_archive_for_serialization = archive.mutable_archive.handle;
    auto state = make();
    if (!state) {
      WARN("Pipeline creation with archives failed; retrying normal compilation: ", error.description().getUTF8String());
      info.binary_archives_for_lookup.set(nullptr);
      info.num_binary_archives_for_lookup = 0;
      info.binary_archive_for_serialization = 0;
      info.fail_on_binary_archive_miss = false;
      state = make();
    } else if (num_lookups && diagnostic_) {
      Logger::info("Pipeline archive lookup verified (fail-on-miss)");
    }
    if (state && info.binary_archive_for_serialization) archive.dirty = true;
    return state;
  }
private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::mutex archive_mutex_;
  Archive archives_[unsigned(ArchiveShape::Count)];
  bool diagnostic_ = false;
};
} // namespace dxmt
