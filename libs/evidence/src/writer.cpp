#include "zg/evidence/writer.hpp"
#include "zg/evidence/sha256.hpp"
#include "zg/evidence/event.hpp"
#include <fstream>
#include <string>

namespace zg::evidence {

// ---------------------------------------------------------------------------
// Pimpl implementation
// ---------------------------------------------------------------------------
struct EvidenceWriter::Impl {
    std::string    file_path;
    std::ofstream  file;
    std::string    last_hash;   // event_hash of the last written event
    size_t         count{0};

    static constexpr const char* GENESIS_HASH =
        "0000000000000000000000000000000000000000000000000000000000000000";

    explicit Impl(const std::string& path)
        : file_path(path)
        , last_hash(GENESIS_HASH)
    {
        // Open in append mode so an existing file keeps its prior chain
        file.open(path, std::ios::out | std::ios::app);
    }

    [[nodiscard]] bool is_open() const { return file.is_open(); }
};

// ---------------------------------------------------------------------------
// EvidenceWriter
// ---------------------------------------------------------------------------
EvidenceWriter::EvidenceWriter(std::string file_path)
    : impl_(std::make_unique<Impl>(std::move(file_path)))
{
}

EvidenceWriter::~EvidenceWriter() {
    if (impl_) {
        close();
    }
}

EvidenceWriter::EvidenceWriter(EvidenceWriter&&) noexcept = default;
EvidenceWriter& EvidenceWriter::operator=(EvidenceWriter&&) noexcept = default;

bool EvidenceWriter::append(EvidenceEvent event) {
    if (!impl_ || !impl_->is_open()) return false;

    // Set the chain link
    event.previous_event_hash = impl_->last_hash;

    // Compute payload_hash if payload_json is non-empty and hash not set
    if (event.payload_hash.empty()) {
        event.payload_hash = sha256_hex(event.payload_json);
    }

    // Compute event_hash over canonical form without event_hash field
    const std::string canonical_for_hash = canonical_serialize_for_hash(event);
    event.event_hash = sha256_hex(canonical_for_hash);

    // Serialize full record (includes event_hash)
    const std::string line = canonical_serialize(event);

    impl_->file << line << '\n';
    if (!impl_->file) return false;
    impl_->file.flush();

    impl_->last_hash = event.event_hash;
    ++impl_->count;
    return true;
}

void EvidenceWriter::close() {
    if (impl_ && impl_->file.is_open()) {
        impl_->file.flush();
        impl_->file.close();
    }
}

size_t EvidenceWriter::event_count() const {
    return impl_ ? impl_->count : 0u;
}

const std::string& EvidenceWriter::last_event_hash() const {
    static const std::string empty{Impl::GENESIS_HASH};
    return impl_ ? impl_->last_hash : empty;
}

}  // namespace zg::evidence
