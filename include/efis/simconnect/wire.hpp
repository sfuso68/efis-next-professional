#pragma once

#include "efis/simconnect/variables.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace efis::simconnect {

// Il datagramma del ponte.
//
// Un pacchetto UDP per fotogramma, con dentro tutte le grandezze dello schema.
// La scelta alternativa sarebbe stata mandare solo cio' che cambia, con nome e
// valore: piu' piccolo, e sbagliato qui. Un pacchetto perso diventerebbe uno
// stato perso fino al cambiamento successivo, e un consumatore che si ricollega
// a meta' volo resterebbe cieco su tutto cio' che in quel momento e' fermo —
// che in crociera e' quasi tutto. Mandando l'intero stato ogni volta, un
// pacchetto perso e' un fotogramma perso e basta, e chi arriva tardi e' allineato
// al primo pacchetto che riceve. A cinquantaquattro grandezze il datagramma sta
// in mezzo chilobyte: si paga banda, che su una rete locale non manca, per non
// pagare in ambiguita', che e' la cosa che qui costa.
//
// Ordine dei byte: little-endian dichiarato, non quello della macchina. Le due
// parti del ponte girano su processori che oggi sono entrambi little-endian,
// ma scrivere "l'ordine della macchina" in un formato di trasporto significa
// scrivere un guasto che si manifesta il giorno in cui una delle due parti
// cambia, molto dopo che chi l'ha scritto se n'e' andato.

inline constexpr std::uint32_t wire_magic = 0x43534645u;  // 'E','F','S','C'
inline constexpr std::uint16_t wire_version = 1;

inline constexpr std::size_t wire_header_bytes = 32;
inline constexpr std::size_t wire_bitmap_bytes = (field_count + 7) / 8;
inline constexpr std::size_t wire_datagram_bytes =
    wire_header_bytes + wire_bitmap_bytes + field_count * sizeof(double);

// Lo stato di un fotogramma, decodificato o da codificare.
struct Frame final {
    // Monotona e crescente dal mittente. Serve a due cose: scartare i
    // datagrammi fuori ordine, che UDP consegna come gli pare, e contare quelli
    // perduti senza doverli vedere.
    std::uint64_t sequence{};

    // Millisecondi dall'avvio del ponte, misurati sulla macchina che esegue il
    // simulatore. Non e' l'ora UTC e non pretende di esserlo: serve a sapere
    // quanto tempo del simulatore separa due fotogrammi, che in presenza di
    // pausa o di rallentamento non coincide con il tempo di parete.
    std::uint64_t sim_time_ms{};

    std::array<double, field_count> values{};

    // Un bit per grandezza. Falso significa "questa grandezza non c'e' in
    // questo istante", e non zero: la turbina su un motore a pistoni, la
    // variabile che il simulatore ha rifiutato di definire.
    std::array<bool, field_count> available{};

    void set(Field field, double value) noexcept {
        values[index_of(field)] = value;
        available[index_of(field)] = true;
    }

    void clear(Field field) noexcept { available[index_of(field)] = false; }

    [[nodiscard]] bool has(Field field) const noexcept {
        return available[index_of(field)];
    }

    // Valore solo se disponibile. Il chiamante deve decidere cosa fare
    // dell'assenza, e il tipo lo costringe a farlo.
    [[nodiscard]] std::optional<double> get(Field field) const noexcept {
        if (!available[index_of(field)]) return std::nullopt;
        return values[index_of(field)];
    }
};

// Spegne le grandezze che il motore dichiarato non possiede.
//
// Flight Simulator non sa dire "non disponibile": alla temperatura fra turbine
// di un motore a pistoni risponde zero, che e' un numero. Questa funzione e'
// il punto in cui quello zero smette di essere un valore e torna a essere
// un'assenza, e sta nella libreria invece che dentro il ponte perche' e' la
// regola che ADR-004 chiede di rispettare, e una regola che non si puo' provare
// non si sa se e' rispettata.
//
// Senza un tipo di motore dichiarato non passa nessuna grandezza condizionata:
// non sapere che motore sia e' una ragione sufficiente per non affermare nulla
// sulle sue temperature.
void apply_engine_type_availability(Frame& frame) noexcept;

// Scrive il datagramma. Restituisce i byte scritti, zero se lo spazio non basta.
[[nodiscard]] std::size_t encode(const Frame& frame, std::span<std::byte> out) noexcept;

enum class DecodeStatus : std::uint8_t {
    ok,
    too_short,
    bad_magic,
    unsupported_version,
    field_count_mismatch,
    schema_mismatch
};

struct DecodeResult final {
    DecodeStatus status{DecodeStatus::too_short};
    Frame frame{};

    [[nodiscard]] bool ok() const noexcept { return status == DecodeStatus::ok; }
};

// Legge il datagramma, o dice perche' non lo ha letto.
//
// Il motivo non e' un lusso diagnostico: `bad_magic` significa che sulla porta
// arriva altro traffico, `schema_mismatch` che le due parti del ponte hanno
// versioni diverse, e sono due interventi completamente diversi. Un booleano
// costringerebbe a indovinare quale dei due.
[[nodiscard]] DecodeResult decode(std::span<const std::byte> input) noexcept;

[[nodiscard]] const char* decode_status_name(DecodeStatus status) noexcept;

}  // namespace efis::simconnect
