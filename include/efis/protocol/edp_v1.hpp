#pragma once

#include "efis/core/freshness_budget.hpp"

#include "efis/engine/engine_snapshot.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace efis::protocol::edp {

inline constexpr std::uint16_t schema_version = 1;
inline constexpr std::size_t envelope_size = 42;
inline constexpr std::size_t engine_sample_count = 18;

enum class DecodeError : std::uint8_t {
  none,
  truncated,
  bad_magic,
  unsupported_schema,
  invalid_identity,
  length_mismatch,
  crc_mismatch,
  malformed_payload,
  duplicate_sequence,
  reversed_sequence
};

[[nodiscard]] constexpr std::string_view
decode_error_name(DecodeError error) noexcept {
  switch (error) {
  case DecodeError::none: return "NONE";
  case DecodeError::truncated: return "TRUNCATED";
  case DecodeError::bad_magic: return "BAD_MAGIC";
  case DecodeError::unsupported_schema: return "UNSUPPORTED_SCHEMA";
  case DecodeError::invalid_identity: return "INVALID_IDENTITY";
  case DecodeError::length_mismatch: return "LENGTH_MISMATCH";
  case DecodeError::crc_mismatch: return "CRC_MISMATCH";
  case DecodeError::malformed_payload: return "MALFORMED_PAYLOAD";
  case DecodeError::duplicate_sequence: return "DUPLICATE_SEQUENCE";
  case DecodeError::reversed_sequence: return "REVERSED_SEQUENCE";
  }
  return "UNKNOWN";
}

struct Envelope final {
  std::uint32_t source_node{};
  std::uint64_t publisher_instance{};
  std::uint64_t sequence{};
  std::uint64_t monotonic_us{};
  std::uint32_t payload_length{};
  std::uint32_t payload_crc32c{};
};

struct Message final {
  Envelope envelope{};
  engine::EngineSnapshot snapshot{};
};

struct DecodeResult final {
  DecodeError error{DecodeError::none};
  Message message{};
  [[nodiscard]] explicit operator bool() const noexcept {
    return error == DecodeError::none;
  }
};

[[nodiscard]] std::vector<std::uint8_t>
encode_snapshot(const engine::EngineSnapshot &snapshot,
                std::uint32_t source_node, std::uint64_t publisher_instance,
                std::uint64_t sequence, MonoTime published_at);
[[nodiscard]] DecodeResult decode_snapshot(std::span<const std::uint8_t> bytes,
                                           MonoTime received_at);

enum class LinkState : std::uint8_t { waiting, live, stale, lost };

[[nodiscard]] constexpr std::string_view
link_state_name(LinkState state) noexcept {
  switch (state) {
  case LinkState::waiting:
    return "WAITING";
  case LinkState::live:
    return "LIVE";
  case LinkState::stale:
    return "STALE";
  case LinkState::lost:
    return "LOST";
  }
  return "LOST";
}

struct LinkStatus final {
  LinkState state{LinkState::waiting};
  std::optional<std::chrono::milliseconds> age{};
};

struct PublisherConfig final {
  std::uint32_t source_node{};
  std::uint64_t publisher_instance{};
  std::uint64_t first_sequence{1};
};

class Publisher final {
public:
  explicit Publisher(PublisherConfig config);
  [[nodiscard]] std::vector<std::uint8_t>
  publish(const engine::EngineSnapshot &snapshot, MonoTime now);

private:
  PublisherConfig config_;
  std::uint64_t next_sequence_{};
};

struct ConsumerPolicy final {
  std::chrono::milliseconds stale_after{FreshnessBudget::transport_stale};
  std::chrono::milliseconds lost_after{FreshnessBudget::transport_lost};
  std::uint32_t expected_source_node{};
};

struct ConsumerMetrics final {
  std::uint64_t datagrams{}, accepted{}, decode_rejected{}, crc_rejected{};
  std::uint64_t identity_rejected{}, duplicates{}, reversed{}, sequence_gaps{};
  std::uint64_t publisher_restarts{};
};

// Read-only snapshot for maintenance and bench evidence.  It deliberately
// contains no mutator and no network control: the display may explain which
// publisher is authoritative, but cannot change that authority.
struct ConsumerDiagnostics final {
  LinkStatus link{};
  ConsumerPolicy policy{};
  ConsumerMetrics metrics{};
  std::uint32_t source_node{};
  std::uint64_t publisher_instance{};
  std::uint64_t sequence{};
  DecodeError last_rejection{DecodeError::none};
  std::optional<std::chrono::milliseconds> last_rejection_age{};
};

[[nodiscard]] inline bool rejection_is_recent(
    const ConsumerDiagnostics &diagnostics,
    std::chrono::milliseconds window = std::chrono::seconds(5)) noexcept {
  return window >= std::chrono::milliseconds::zero() &&
         diagnostics.last_rejection != DecodeError::none &&
         diagnostics.last_rejection_age &&
         *diagnostics.last_rejection_age <= window;
}

class Consumer final {
public:
  explicit Consumer(ConsumerPolicy policy = {});
  [[nodiscard]] DecodeError consume(std::span<const std::uint8_t> datagram,
                                    MonoTime received_at);
  [[nodiscard]] LinkState state(MonoTime now) const noexcept;
  [[nodiscard]] std::optional<std::chrono::milliseconds>
  age(MonoTime now) const noexcept;
  [[nodiscard]] LinkStatus status(MonoTime now) const noexcept;
  [[nodiscard]] ConsumerDiagnostics diagnostics(MonoTime now) const noexcept;
  [[nodiscard]] const engine::EngineSnapshot *latest() const noexcept;
  [[nodiscard]] const ConsumerMetrics &metrics() const noexcept {
    return metrics_;
  }

private:
  // Vedi ddp::SequenceGate: un'istanza ritirata torna corrente solo dopo
  // kReinstateAfter datagrammi consecutivi senza traffico dall'istanza corrente.
  static constexpr std::uint32_t kReinstateAfter = 5;
  static constexpr std::size_t kMaxTrackedInstances = 8;
  struct SequenceState final {
    std::uint32_t node{};
    std::uint64_t instance{};
    std::uint64_t sequence{};
    bool current{};
    std::uint32_t reinstate_votes{};
  };
  ConsumerPolicy policy_;
  ConsumerMetrics metrics_{};
  std::vector<SequenceState> sequences_;
  Envelope last_{};
  engine::EngineSnapshot latest_{};
  MonoTime last_received_{};
  MonoTime last_rejected_at_{};
  DecodeError last_rejection_{DecodeError::none};
  bool has_snapshot_{};
  bool has_rejection_{};
};

} // namespace efis::protocol::edp
