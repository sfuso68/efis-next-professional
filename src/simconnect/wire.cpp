#include "efis/simconnect/wire.hpp"

#include <bit>

namespace efis::simconnect {
namespace {

// Scrittura e lettura byte per byte, senza sovrapporre strutture alla memoria.
// Un `memcpy` di una struct sarebbe piu' corto e porterebbe con se' il
// riempimento scelto dal compilatore e l'ordine dei byte della macchina: due
// cose che non appartengono a un formato di trasporto.
void put_u16(std::byte* out, std::uint16_t value) noexcept {
    out[0] = static_cast<std::byte>(value & 0xFFu);
    out[1] = static_cast<std::byte>((value >> 8) & 0xFFu);
}

void put_u32(std::byte* out, std::uint32_t value) noexcept {
    for (std::size_t i = 0; i < 4; ++i) {
        out[i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
    }
}

void put_u64(std::byte* out, std::uint64_t value) noexcept {
    for (std::size_t i = 0; i < 8; ++i) {
        out[i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
    }
}

[[nodiscard]] std::uint16_t read_u16(const std::byte* in) noexcept {
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(in[0]) |
                                      static_cast<std::uint16_t>(
                                          static_cast<std::uint16_t>(in[1]) << 8));
}

[[nodiscard]] std::uint32_t read_u32(const std::byte* in) noexcept {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value |= static_cast<std::uint32_t>(in[i]) << (8 * i);
    }
    return value;
}

[[nodiscard]] std::uint64_t read_u64(const std::byte* in) noexcept {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        value |= static_cast<std::uint64_t>(in[i]) << (8 * i);
    }
    return value;
}

// Valori dell'enumerazione ENGINE TYPE del simulatore.
constexpr double engine_type_piston = 0.0;
constexpr double engine_type_jet = 1.0;
constexpr double engine_type_helo_turbine = 3.0;
constexpr double engine_type_turboprop = 5.0;

}  // namespace

void apply_engine_type_availability(Frame& frame) noexcept {
    const std::optional<double> declared = frame.get(Field::engine_type);
    const bool known = declared.has_value();
    const double type = declared.value_or(-1.0);
    const bool piston = known && type == engine_type_piston;
    const bool turbine = known && (type == engine_type_jet ||
                                   type == engine_type_helo_turbine ||
                                   type == engine_type_turboprop);

    std::size_t index = 0;
    for (const FieldSpec& entry : schema()) {
        const auto field = static_cast<Field>(index);
        if (entry.applies == Applies::piston_only && !piston) {
            frame.clear(field);
        } else if (entry.applies == Applies::turbine_only && !turbine) {
            frame.clear(field);
        }
        ++index;
    }
}

std::size_t encode(const Frame& frame, std::span<std::byte> out) noexcept {
    if (out.size() < wire_datagram_bytes) {
        return 0;
    }
    std::byte* cursor = out.data();
    put_u32(cursor, wire_magic);
    put_u16(cursor + 4, wire_version);
    put_u16(cursor + 6, static_cast<std::uint16_t>(field_count));
    put_u32(cursor + 8, schema_fingerprint());

    // Dodici-quindici riservati e azzerati. Servono a tenere i due interi a
    // sessantaquattro bit allineati e a lasciare un posto dove mettere qualcosa
    // un giorno senza spostare nulla.
    put_u32(cursor + 12, 0);
    put_u64(cursor + 16, frame.sequence);
    put_u64(cursor + 24, frame.sim_time_ms);

    std::byte* bitmap = cursor + wire_header_bytes;
    for (std::size_t i = 0; i < wire_bitmap_bytes; ++i) {
        bitmap[i] = std::byte{0};
    }
    for (std::size_t i = 0; i < field_count; ++i) {
        if (!frame.available[i]) continue;
        const std::size_t byte_index = i / 8;
        const std::size_t bit_index = i % 8;
        bitmap[byte_index] |= static_cast<std::byte>(1u << bit_index);
    }

    std::byte* payload = bitmap + wire_bitmap_bytes;
    for (std::size_t i = 0; i < field_count; ++i) {
        // Il valore di una grandezza assente viaggia comunque, azzerato. Lo
        // zero non significa niente, perche' il bit accanto dice che non c'e':
        // mandare un pacchetto di lunghezza variabile per risparmiare quei byte
        // renderebbe il formato dipendente dal contenuto, e un formato che
        // cambia lunghezza e' un formato che si sbaglia a leggere.
        const double value = frame.available[i] ? frame.values[i] : 0.0;
        put_u64(payload + i * sizeof(double), std::bit_cast<std::uint64_t>(value));
    }
    return wire_datagram_bytes;
}

DecodeResult decode(std::span<const std::byte> input) noexcept {
    DecodeResult result{};
    if (input.size() < wire_header_bytes) {
        result.status = DecodeStatus::too_short;
        return result;
    }
    const std::byte* cursor = input.data();
    if (read_u32(cursor) != wire_magic) {
        result.status = DecodeStatus::bad_magic;
        return result;
    }
    if (read_u16(cursor + 4) != wire_version) {
        result.status = DecodeStatus::unsupported_version;
        return result;
    }
    if (read_u16(cursor + 6) != static_cast<std::uint16_t>(field_count)) {
        result.status = DecodeStatus::field_count_mismatch;
        return result;
    }
    if (read_u32(cursor + 8) != schema_fingerprint()) {
        result.status = DecodeStatus::schema_mismatch;
        return result;
    }
    if (input.size() < wire_datagram_bytes) {
        // Intestazione buona e corpo mozzo: lo dichiariamo corto, non
        // malformato, perche' e' cio' che succede quando un datagramma viene
        // troncato per strada e non quando arriva dal programma sbagliato.
        result.status = DecodeStatus::too_short;
        return result;
    }

    result.frame.sequence = read_u64(cursor + 16);
    result.frame.sim_time_ms = read_u64(cursor + 24);

    const std::byte* bitmap = cursor + wire_header_bytes;
    const std::byte* payload = bitmap + wire_bitmap_bytes;
    for (std::size_t i = 0; i < field_count; ++i) {
        const std::size_t byte_index = i / 8;
        const std::size_t bit_index = i % 8;
        const auto mask = static_cast<std::byte>(1u << bit_index);
        result.frame.available[i] = (bitmap[byte_index] & mask) != std::byte{0};
        result.frame.values[i] =
            std::bit_cast<double>(read_u64(payload + i * sizeof(double)));
    }
    result.status = DecodeStatus::ok;
    return result;
}

const char* decode_status_name(DecodeStatus status) noexcept {
    switch (status) {
        case DecodeStatus::ok: return "ok";
        case DecodeStatus::too_short: return "troncato";
        case DecodeStatus::bad_magic: return "non e' un datagramma del ponte";
        case DecodeStatus::unsupported_version: return "versione del filo diversa";
        case DecodeStatus::field_count_mismatch: return "numero di grandezze diverso";
        case DecodeStatus::schema_mismatch: return "schema diverso";
    }
    return "sconosciuto";
}

}  // namespace efis::simconnect
