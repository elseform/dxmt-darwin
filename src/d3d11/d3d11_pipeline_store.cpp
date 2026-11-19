#include "d3d11_pipeline_store.hpp"
#include "airconv_public.h"
#include "config/config.hpp"
#include "util_env.hpp"
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>
#ifdef __APPLE__
#include <fcntl.h>
#include <sys/file.h>
#include <sys/sysctl.h>
#include <unistd.h>
#endif

namespace dxmt {
namespace {
namespace fs = std::filesystem;
// Bump the DXMT pipeline revision for changes to descriptor/variant generation.
constexpr uint32_t schema = 1, pipeline_revision = 1;
constexpr size_t max_file = 256 * 1024 * 1024, max_blob = 4 * 1024 * 1024;
constexpr size_t max_records = 16384, max_description = 65536, max_archives = 256 * 1024 * 1024;
Sha1Digest hash(const std::vector<uint8_t>& b) { return Sha1HashState::compute(b.data(), b.size()); }
bool valid_file(const fs::path& path, size_t limit) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || fs::is_symlink(path, ec)) return false;
  auto size = fs::file_size(path, ec);
  return !ec && size && size <= limit;
}
std::vector<uint8_t> read(const fs::path& path, size_t limit) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || fs::is_symlink(path, ec)) return {};
  auto size = fs::file_size(path, ec);
  if (ec || size > limit) return {};
  std::vector<uint8_t> b(size);
  std::ifstream in(path, std::ios::binary);
  if (!in.read(reinterpret_cast<char*>(b.data()), b.size())) return {};
  return b;
}
void append(PipelineBytes& out, const std::vector<uint8_t>& bytes) {
  out.put(bytes.size()); out.bytes.insert(out.bytes.end(), bytes.begin(), bytes.end());
}
std::vector<uint8_t> take(PipelineBytes& in, size_t limit) {
  auto n = in.get();
  if (n > limit || n > in.bytes.size() - in.cursor) throw std::runtime_error("oversized pipeline data");
  std::vector<uint8_t> b(in.bytes.begin() + in.cursor, in.bytes.begin() + in.cursor + n);
  in.cursor += n; return b;
}
#ifdef __APPLE__
void publish(const fs::path& file, const std::vector<uint8_t>& bytes) {
  auto tmp = file.string() + ".tmp";
  int fd = open(tmp.c_str(), O_CREAT | O_TRUNC | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0) throw std::runtime_error("cannot create pipeline generation");
  size_t done = 0;
  while (done < bytes.size()) {
    auto n = write(fd, bytes.data() + done, bytes.size() - done);
    if (n <= 0) { close(fd); throw std::runtime_error("cannot write pipeline generation"); }
    done += n;
  }
  bool ok = fsync(fd) == 0; close(fd);
  if (!ok || rename(tmp.c_str(), file.c_str())) throw std::runtime_error("cannot publish pipeline generation");
}
std::string os_build() {
  char value[256] = {}; size_t size = sizeof(value);
  if (sysctlbyname("kern.osversion", value, &size, nullptr, 0)) return {};
  return value;
}
#endif
}
struct PipelineStore::Impl {
  PipelineStore* owner;
  fs::path root, generation, archive_directory;
  std::string archive_prefix;
  std::string identity;
  std::mutex mutex, publication_mutex;
  std::condition_variable changed;
  std::map<std::string, PipelineRecord> entries;
  std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>> blobs;
  size_t blob_bytes = 0, record_bytes = 0;
  bool dirty = false, stopping = false;
  int writer = -1;
  std::thread io;
  explicit Impl(PipelineStore* owner) : owner(owner) {}
  ~Impl() {
#ifdef __APPLE__
    if (writer >= 0) close(writer);
#endif
  }
  void load() {
    auto bytes = read(generation, max_file);
    if (bytes.empty()) return;
    try {
      PipelineBytes in{std::move(bytes)};
      if (in.get() != 0x50544d44 || in.get() != schema) throw std::runtime_error("pipeline schema mismatch");
      auto id = take(in, 512);
      if (std::string(id.begin(), id.end()) != identity) throw std::runtime_error("pipeline compiler/options mismatch");
      auto expected = in.digest();
      if (Sha1HashState::compute(in.bytes.data() + in.cursor, in.bytes.size() - in.cursor) != expected)
        throw std::runtime_error("pipeline generation digest mismatch");
      decltype(blobs) loaded_blobs;
      size_t loaded_bytes = 0;
      auto n = in.get(); if (n > max_records * 6) throw std::runtime_error("too many DXBC blobs");
      while (n--) {
        auto digest = in.digest(); auto bytes = take(in, max_blob);
        if (bytes.size() < 32 || memcmp(bytes.data(), "DXBC", 4) || hash(bytes) != digest)
          throw std::runtime_error("invalid DXBC blob");
        loaded_bytes += bytes.size();
        if (!loaded_blobs.emplace(digest.string(), std::make_shared<const std::vector<uint8_t>>(std::move(bytes))).second) throw std::runtime_error("duplicate blob");
      }
      decltype(entries) loaded_entries; size_t loaded_record_bytes = 0;
      n = in.get(); if (n > max_records) throw std::runtime_error("too many pipeline records");
      while (n--) {
        auto kind = in.get(), result = in.get();
        if (kind > 3 || result > 3) throw std::runtime_error("invalid pipeline kind/status");
        PipelineRecord record{RecordedPipelineKind(kind), PipelineResult(result), {take(in, max_description)}};
        loaded_record_bytes += record.description.bytes.size();
        if (loaded_record_bytes > max_file / 8) throw std::runtime_error("pipeline description budget exceeded");
        PipelineBytes key; key.put(kind); append(key, record.description.bytes);
        if (!loaded_entries.emplace(hash(key.bytes).string(), std::move(record)).second)
          throw std::runtime_error("duplicate pipeline record");
      }
      if (!in.end()) throw std::runtime_error("trailing pipeline data");
      entries = std::move(loaded_entries); blobs = std::move(loaded_blobs); blob_bytes = loaded_bytes; record_bytes = loaded_record_bytes;
    } catch (const std::exception& e) { WARN("Ignoring pipeline generation: ", e.what()); }
  }
#ifdef __APPLE__
  fs::path archive_file(ArchiveShape shape, bool session) const {
    static constexpr const char* names[] = {"render", "render-nofragment", "mesh", "mesh-nofragment", "compute"};
    static_assert(std::size(names) == unsigned(ArchiveShape::Count));
    return archive_directory / (archive_prefix + names[unsigned(shape)] + (session ? "-session.bin" : ".bin"));
  }
  void publish_archive(WMT::Reference<WMT::BinaryArchive>& archive, const fs::path& path) {
    // Metal remembers serialization URLs. Reusing a URL after renaming its
    // file can report success without recreating it, or pack stale contents.
    // Give each publication a fresh URL on the same filesystem.
    auto pattern = (archive_directory / "archive-XXXXXX").string();
    std::vector<char> directory(pattern.begin(), pattern.end()); directory.push_back(0);
    if (!mkdtemp(directory.data())) throw std::runtime_error("cannot create archive staging directory");
    struct TemporaryDirectory {
      fs::path path;
      ~TemporaryDirectory() { std::error_code ec; fs::remove_all(path, ec); }
    } staging{directory.data()};
    auto tmp = staging.path / "pipeline.bin";
    WMT::Reference<WMT::Error> error;
    archive.serialize(tmp.c_str(), error);
    if (error) throw std::runtime_error("Metal archive serialization failed: " + error.description().getUTF8String());
    if (!valid_file(tmp, max_archives)) throw std::runtime_error("Metal archive serialization produced no valid file");
    int fd = open(tmp.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    bool ok = fd >= 0 && fsync(fd) == 0; if (fd >= 0) close(fd);
    if (!ok || rename(tmp.c_str(), path.c_str())) throw std::runtime_error("cannot publish Metal archive");
  }
#endif
  void flush() {
#ifdef __APPLE__
    auto pool = WMT::MakeAutoreleasePool();
    std::lock_guard publication(publication_mutex);
    PipelineBytes payload;
    decltype(entries) snapshot_entries;
    decltype(blobs) snapshot_blobs;
    {
      std::lock_guard lock(mutex);
      if (dirty && writer >= 0) {
        snapshot_entries = entries;
        snapshot_blobs = blobs; // Immutable blobs: no DXBC copies under the draw-side lock.
        dirty = false;
      }
    }
    if (!snapshot_entries.empty() || !snapshot_blobs.empty()) {
      payload.put(snapshot_blobs.size());
      for (auto& [key, bytes] : snapshot_blobs) { payload.digest(hash(*bytes)); append(payload, *bytes); }
      payload.put(snapshot_entries.size());
      for (auto& [key, record] : snapshot_entries) {
        payload.put(uint32_t(record.kind)); payload.put(uint32_t(record.result)); append(payload, record.description.bytes);
      }
    }
    if (!payload.bytes.empty()) {
      PipelineBytes out; out.put(0x50544d44); out.put(schema);
      append(out, {identity.begin(), identity.end()}); out.digest(hash(payload.bytes));
      out.bytes.insert(out.bytes.end(), payload.bytes.begin(), payload.bytes.end());
      if (out.bytes.size() > max_file) throw std::runtime_error("pipeline generation exceeds byte budget");
      try { publish(generation, out.bytes); }
      catch (...) { std::lock_guard lock(mutex); dirty = true; throw; }
    }
#endif
  }
  // Serializes each shape's archive once and stops adding to it. Prepared
  // archives replace the previous prepared file and drop the session file,
  // whose pipelines preparation has added again from the records.
  void publish_archives(bool prepared, bool publish) {
#ifdef __APPLE__
    auto pool = WMT::MakeAutoreleasePool();
    std::lock_guard publication(publication_mutex);
    std::lock_guard archive_lock(owner->archive_mutex_);
    std::string failure;
    for (unsigned shape = 0; shape < unsigned(ArchiveShape::Count); ++shape) {
      auto& archive = owner->archives_[shape];
      auto pending = std::move(archive.mutable_archive);
      archive.mutable_archive = {};
      if (!pending || !archive.dirty || !publish || writer < 0) continue;
      archive.dirty = false;
      try {
        publish_archive(pending, archive_file(ArchiveShape(shape), !prepared));
        std::error_code ec;
        if (prepared) fs::remove(archive_file(ArchiveShape(shape), true), ec);
      } catch (const std::exception& e) { if (failure.empty()) failure = e.what(); }
    }
    if (!failure.empty()) throw std::runtime_error(failure);
#endif
  }
};

PipelineStore::PipelineStore(WMT::Device device, WMTMetalVersion version, uint64_t max_object_groups)
  : impl_(std::make_unique<Impl>(this)) {
#ifdef __APPLE__
  try {
    auto profile = env::getEnvVar("DXMT_PIPELINE_PROFILE");
    if (env::getEnvVar("DXMT_SHADER_CACHE") == "0" || profile.size() != 64 ||
        profile.find_first_not_of("0123456789abcdef") != std::string::npos) return;
    auto root = env::getEnvVar("DXMT_SHADER_CACHE_PATH");
    if (root.empty() || root[0] != '/') {
      char cache[4096]; auto n = confstr(_CS_DARWIN_USER_CACHE_DIR, cache, sizeof(cache));
      if (!n || n > sizeof(cache)) return;
      root = (fs::path(cache) / "dxmt" / env::getExeName()).string();
    }
    auto& p = *impl_;
    auto& config = Config::getInstance();
    p.identity = "dxmt-pipeline-" + std::to_string(pipeline_revision) + "/air-" + std::to_string(AIRCONV_VERSION) +
      "/metal-" + std::to_string(unsigned(version)) + "/nan-" +
      std::to_string(config.getOption<bool>("d3d11.sampleNaNToZero", false)) + "/fma-" +
      std::to_string(config.getOption<bool>("d3d11.defuseFma", false)) + "/tess-" +
      std::to_string(config.getOption<int32_t>("d3d11.maxTessFactor", 0)) + "/groups-" + std::to_string(max_object_groups);
#ifdef DXMT_NO_PRIVATE_API
    p.identity += "/private-api-0";
#else
    p.identity += "/private-api-1";
#endif
    auto digest = Sha1HashState::compute(p.identity.data(), p.identity.size()).string();
    p.root = fs::path(root) / "pipelines-v1";
    fs::create_directories(p.root);
    if (fs::is_symlink(p.root)) throw std::runtime_error("linked pipeline cache directory");
    auto directory = p.root / (profile + "-" + digest);
    if (fs::is_symlink(directory)) throw std::runtime_error("linked pipeline profile directory");
    fs::create_directories(directory);
    p.writer = open((directory / "writer.lock").c_str(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (p.writer >= 0 && flock(p.writer, LOCK_EX | LOCK_NB)) { close(p.writer); p.writer = -1; }
    // Evict least-recently-used inactive profile generations. A separate lock
    // serializes eviction; an active writer's generation is never removed.
    int eviction = open((p.root / "eviction.lock").c_str(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (eviction >= 0 && flock(eviction, LOCK_EX | LOCK_NB) == 0) {
      try {
        struct Candidate { fs::path path; fs::file_time_type time; uintmax_t bytes; };
        std::vector<Candidate> candidates; uintmax_t total = 0;
        for (auto& entry : fs::directory_iterator(p.root)) {
          auto name = entry.path().filename().string();
          if (!entry.is_directory() || entry.is_symlink() || name.size() != 105 || name[64] != '-' ||
              name.find_first_not_of("0123456789abcdef-") != std::string::npos) continue;
          uintmax_t bytes = 0;
          for (auto& file : fs::directory_iterator(entry.path())) if (file.is_regular_file() && !file.is_symlink()) bytes += file.file_size();
          candidates.push_back({entry.path(), entry.last_write_time(), bytes}); total += bytes;
        }
        std::sort(candidates.begin(), candidates.end(), [](auto& a, auto& b) { return a.time < b.time; });
        size_t count = candidates.size();
        for (auto& c : candidates) {
          if (count <= 8 && total <= 1024ull * 1024 * 1024) break;
          if (c.path == directory) continue;
          int guard = open((c.path / "writer.lock").c_str(), O_RDWR | O_NOFOLLOW | O_CLOEXEC);
          if (guard >= 0 && flock(guard, LOCK_EX | LOCK_NB) == 0) {
            fs::remove_all(c.path); total -= c.bytes; --count;
          }
          if (guard >= 0) close(guard);
        }
        fs::last_write_time(directory, fs::file_time_type::clock::now());
      } catch (const std::exception& e) { WARN("Pipeline eviction skipped: ", e.what()); }
    }
    if (eviction >= 0) close(eviction);
    p.generation = directory / "records.bin";
    p.load();
    // Device archives are independent of the portable generation. Never load
    // an archive from a different OS build or physical GPU.
    auto os = os_build();
    auto gpu = os + "/" + std::to_string(device.registryID()) + "/" + device.name().getUTF8String();
    auto gpu_key = Sha1HashState::compute(gpu.data(), gpu.size()).string();
    p.archive_directory = directory;
    p.archive_prefix = "metal-" + gpu_key + "-";
    if (p.writer >= 0) {
      // Keep this GPU's archives and the newest few of other OS builds or GPUs.
      // The single mixed-shape archive of earlier builds is never loaded.
      std::vector<fs::directory_entry> archives;
      std::error_code ec;
      for (auto& file : fs::directory_iterator(directory)) {
        auto name = file.path().filename().string();
        if (!file.is_regular_file() || file.is_symlink() || !name.starts_with("metal-") || !name.ends_with(".bin")) continue;
        if (name == "metal-" + gpu_key + ".bin") fs::remove(file.path(), ec);
        else if (!name.starts_with(p.archive_prefix)) archives.push_back(file);
      }
      std::sort(archives.begin(), archives.end(), [](auto& a, auto& b) { return a.last_write_time() > b.last_write_time(); });
      for (size_t i = 2 * unsigned(ArchiveShape::Count); i < archives.size(); ++i) fs::remove(archives[i].path(), ec);
    }
    for (unsigned shape = 0; !os.empty() && shape < unsigned(ArchiveShape::Count); ++shape) {
      auto& archive = archives_[shape];
      WMT::Reference<WMT::Error> error;
      for (bool session : {false, true}) {
        auto path = p.archive_file(ArchiveShape(shape), session);
        if (!valid_file(path, max_archives)) continue;
        (session ? archive.session_lookup : archive.lookup) = device.newBinaryArchive(path.c_str(), error);
        if (error) { WARN("Ignoring incompatible Metal archive: ", error.description().getUTF8String()); error = {}; }
      }
      if (p.writer >= 0) {
        // Never reopen a file as the archive to serialize (see ArchiveShape).
        archive.mutable_archive = device.newBinaryArchive(nullptr, error);
        if (error) WARN("Cannot create pipeline archive: ", error.description().getUTF8String());
      }
    }
    diagnostic_ = env::getEnvVar("DXMT_PIPELINE_ARCHIVE_VERIFY") == "1";
    if (p.writer >= 0) p.io = std::thread([&p] {
      std::unique_lock lock(p.mutex);
      while (!p.stopping) {
        p.changed.wait_for(lock, std::chrono::seconds(5), [&] { return p.stopping; });
        lock.unlock();
        try { p.flush(); } catch (const std::exception& e) { WARN("Pipeline cache write failed: ", e.what()); }
        lock.lock();
      }
    });
  } catch (const std::exception& e) { WARN("Pipeline cache unavailable: ", e.what()); }
#endif
}
WMT::Reference<WMT::RenderPipelineState> PipelineStore::create(
    WMT::Device device, WMTRenderPipelineInfo info, WMT::Reference<WMT::Error>& error) {
  return create_impl(device, info, error);
}
WMT::Reference<WMT::RenderPipelineState> PipelineStore::create(
    WMT::Device device, WMTMeshRenderPipelineInfo info, WMT::Reference<WMT::Error>& error) {
  return create_impl(device, info, error);
}
WMT::Reference<WMT::ComputePipelineState> PipelineStore::create(
    WMT::Device device, WMTComputePipelineInfo info, WMT::Reference<WMT::Error>& error) {
  return create_impl(device, info, error);
}
PipelineStore::~PipelineStore() { stop(); }
bool PipelineStore::enabled() const { return !impl_->generation.empty(); }
void PipelineStore::stop() {
  { std::lock_guard lock(impl_->mutex); impl_->stopping = true; }
  impl_->changed.notify_all();
  if (impl_->io.joinable()) {
    impl_->io.join(); checkpoint();
    try { impl_->publish_archives(false, true); } catch (const std::exception& e) { WARN("Pipeline archive write failed: ", e.what()); }
  }
}
void PipelineStore::prepared(bool complete) {
  checkpoint();
  try { impl_->publish_archives(true, complete); } catch (const std::exception& e) { WARN("Pipeline archive write failed: ", e.what()); }
}
bool PipelineStore::checkpoint() {
  try { impl_->flush(); return true; }
  catch (const std::exception& e) { WARN("Pipeline checkpoint failed: ", e.what()); return false; }
}
void PipelineStore::blob(Sha1Digest digest, std::span<const uint8_t> bytes) {
  if (!enabled() || bytes.size() > max_blob) return;
  std::lock_guard lock(impl_->mutex);
  if (impl_->blobs.size() >= max_records * 6 || impl_->blobs.contains(digest.string()) || impl_->blob_bytes + bytes.size() > max_file * 3 / 4) return;
  impl_->blobs.emplace(digest.string(), std::make_shared<const std::vector<uint8_t>>(bytes.begin(), bytes.end()));
  impl_->blob_bytes += bytes.size(); impl_->dirty = true;
}
std::vector<uint8_t> PipelineStore::blob(Sha1Digest digest) {
  std::lock_guard lock(impl_->mutex);
  auto it = impl_->blobs.find(digest.string()); return it == impl_->blobs.end() ? std::vector<uint8_t>{} : *it->second;
}
Sha1Digest PipelineStore::request(RecordedPipelineKind kind, const PipelineBytes& description, bool supported) {
  PipelineBytes key; key.put(uint32_t(kind)); append(key, description.bytes); auto digest = hash(key.bytes);
  if (!enabled() || description.bytes.size() > max_description) return digest;
  std::lock_guard lock(impl_->mutex);
  if (impl_->entries.size() < max_records && impl_->record_bytes + description.bytes.size() <= max_file / 8 &&
      !impl_->entries.contains(digest.string())) {
    try {
      auto in = description;
      for (unsigned i = 0; i < (kind == RecordedPipelineKind::Compute ? 1u : 5u); ++i) {
        auto present = in.get();
        if (present > 1) throw std::runtime_error("invalid shader presence");
        if (present && !impl_->blobs.contains(in.digest().string())) supported = false;
      }
    } catch (...) { supported = false; }
    impl_->record_bytes += description.bytes.size();
    impl_->entries.emplace(digest.string(), PipelineRecord{kind,
      supported ? PipelineResult::Requested : PipelineResult::Unsupported, description}); impl_->dirty = true;
  }
  return digest;
}
void PipelineStore::complete(Sha1Digest key, bool success) {
  std::lock_guard lock(impl_->mutex);
  auto it = impl_->entries.find(key.string());
  if (it != impl_->entries.end() && it->second.result != PipelineResult::Unsupported) {
    auto result = success ? PipelineResult::Compiled : PipelineResult::Failed;
    if (it->second.result != result) { it->second.result = result; impl_->dirty = true; }
  }
}
std::vector<PipelineRecord> PipelineStore::records() {
  std::lock_guard lock(impl_->mutex); std::vector<PipelineRecord> out;
  for (auto& [key, record] : impl_->entries) out.push_back(record);
  return out;
}
} // namespace dxmt
