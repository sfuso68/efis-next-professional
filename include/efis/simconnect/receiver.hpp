#pragma once

#include "efis/core/engine_source.hpp"
#include "efis/core/flight_source.hpp"
#include "efis/engine/engine_snapshot.hpp"
#include "efis/simconnect/udp.hpp"
#include "efis/simconnect/wire.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace efis::simconnect {

// Il lato banco del ponte: ascolta, decodifica, e tiene l'ultimo stato.
//
// Due cose che questo oggetto non fa, e vale la pena dirle perche' sarebbe
// facile farle e sbagliato.
//
// Non interpola e non estrapola. Fra un datagramma e l'altro lo stato resta
// quello ricevuto, e invecchia. Inventare la posizione intermedia renderebbe il
// quadro piu' fluido e il banco inutile: un EFIS provato contro valori
// inventati dal suo stesso ricevitore non e' stato provato.
//
// Non decide quando un dato e' vecchio. Timbra ogni campione con l'istante in
// cui il datagramma e' arrivato davvero, e lascia che a giudicarlo sia
// FlightModel, che e' dove l'invecchiamento e' gia' scritto e dove deve
// restare. Un secondo meccanismo di scadenza qui vorrebbe dire due soglie da
// tenere d'accordo, e un giorno non lo sarebbero piu'.

struct LinkStatistics final {
    std::uint64_t accepted{};

    // Datagrammi arrivati e scartati, con il motivo dell'ultimo. Il motivo
    // conta: uno schema diverso si risolve aggiornando una delle due parti,
    // traffico estraneo sulla porta si risolve cambiando porta, e senza saperlo
    // si cambia quella sbagliata.
    std::uint64_t rejected{};
    DecodeStatus last_rejection{DecodeStatus::ok};

    // Arrivati fuori ordine o doppi, quindi ignorati. UDP non promette
    // l'ordine, e accettare un fotogramma piu' vecchio di quello gia' in mano
    // farebbe tornare indietro il quadro.
    std::uint64_t out_of_order{};

    // Buchi nella numerazione. Non sono un guasto finche' restano pochi: sono
    // la misura di quanto la rete sta reggendo, ed e' un numero che al banco
    // si guarda prima di dare la colpa al modello.
    std::uint64_t lost{};
};

class SimConnectLink final {
public:
    [[nodiscard]] bool open(std::uint16_t port, const std::string& bind_address,
                            std::string& error);
    void close() noexcept { socket_.close(); }
    [[nodiscard]] bool is_open() const noexcept { return socket_.is_open(); }

    // Svuota la coda del socket e tiene l'ultimo datagramma valido.
    //
    // Svuotarla tutta, e non leggerne uno per giro, e' deliberato: se il
    // simulatore trasmette piu' in fretta di quanto il quadro giri, leggerne
    // uno per volta accumulerebbe un ritardo che cresce senza limite, e dopo
    // dieci minuti il quadro mostrerebbe un volo di dieci minuti fa.
    void poll(MonoTime now);

    // Stessa strada della rete, senza rete. Esiste per le prove: un ponte che
    // si puo' provare solo con un simulatore acceso e due macchine collegate
    // non si prova, e quindi non si sa se funziona.
    void ingest(std::span<const std::byte> datagram, MonoTime now);

    [[nodiscard]] bool has_frame() const noexcept { return has_frame_; }
    [[nodiscard]] const Frame& frame() const noexcept { return frame_; }
    [[nodiscard]] MonoTime frame_received_at() const noexcept { return received_at_; }
    [[nodiscard]] const LinkStatistics& statistics() const noexcept { return stats_; }

    [[nodiscard]] FlightSnapshot flight_snapshot(MonoTime now) const;
    [[nodiscard]] engine::EngineSnapshot engine_snapshot(MonoTime now) const;

private:
    UdpReceiver socket_;
    Frame frame_{};
    MonoTime received_at_{};
    bool has_frame_{};
    std::uint64_t last_sequence_{};
    LinkStatistics stats_{};
    std::array<std::byte, wire_datagram_bytes> buffer_{};
};

// Il ponte visto come sorgente di volo, con la stessa forma del banco: legge
// l'ultimo stato e non lo fa avanzare. Il tempo appartiene al simulatore che
// sta dall'altra parte, e qui non si puo' ne' accelerare ne' rallentare.
class SimConnectFlightSource final : public FlightSource {
public:
    explicit SimConnectFlightSource(std::shared_ptr<SimConnectLink> link) noexcept
        : link_(std::move(link)) {}

    [[nodiscard]] SourceId source() const noexcept override {
        return SourceId::flight_simulator;
    }

    [[nodiscard]] FlightSnapshot poll(MonoTime now,
                                      std::chrono::milliseconds elapsed) override;

private:
    std::shared_ptr<SimConnectLink> link_;
};

class SimConnectEngineSource final : public EngineSource {
public:
    explicit SimConnectEngineSource(std::shared_ptr<SimConnectLink> link) noexcept
        : link_(std::move(link)) {}

    [[nodiscard]] SourceId source() const noexcept override {
        return SourceId::flight_simulator;
    }

    [[nodiscard]] engine::EngineSnapshot poll(
        MonoTime now, std::chrono::milliseconds elapsed) override;

private:
    std::shared_ptr<SimConnectLink> link_;
};

}  // namespace efis::simconnect
