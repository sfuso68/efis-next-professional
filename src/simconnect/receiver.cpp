#include "efis/simconnect/receiver.hpp"

namespace efis::simconnect {
namespace {

// Campione che viene dal simulatore.
//
// Porta Validity::simulated e origin.simulated come quello del banco, e per lo
// stesso motivo: il paragrafo 19 dell'handoff vieta che un valore simulato
// possa presentarsi come reale, e il fatto che questo arrivi da un prodotto
// commerciale invece che dal nostro modello non lo rende meno simulato. Se
// mai, di piu': i numeri di Flight Simulator sono i piu' credibili che questo
// banco vedra', ed e' esattamente la ragione per cui devono restare marcati.
//
// `sampled_at` e' l'istante di arrivo del datagramma, non adesso. E' quello che
// fa invecchiare il dato da solo quando il simulatore tace, senza che qui ci
// sia una soglia da scegliere.
[[nodiscard]] Sample<double> measured(double value, SignalId signal, Unit unit,
                                      MonoTime sampled_at, MonoTime now,
                                      std::uint64_t sequence) {
    Sample<double> sample{value,   SourceId::flight_simulator, sampled_at, now,
                          Quality::high, Validity::simulated,  sequence};
    sample.origin.signal = signal;
    sample.origin.unit = unit;
    sample.origin.simulated = true;
    sample.raw = value;
    return sample;
}

[[nodiscard]] Sample<double> absent(SignalId signal, Unit unit, MonoTime now,
                                    std::uint64_t sequence) {
    Sample<double> sample{0.0,           SourceId::flight_simulator, now, now,
                          Quality::unknown, Validity::unavailable,   sequence};
    sample.origin.signal = signal;
    sample.origin.unit = unit;
    sample.origin.simulated = true;
    sample.raw = 0.0;
    return sample;
}

// Un campo del datagramma diventa un campione, o un'assenza dichiarata. E' qui
// che la regola del progetto si applica una volta sola invece che in
// cinquanta punti: il bit di disponibilita' comanda, e lo zero non entra mai
// al posto di un dato che non c'e'.
[[nodiscard]] Sample<double> field_sample(const Frame& frame, bool have_frame,
                                          Field field, SignalId signal, Unit unit,
                                          MonoTime sampled_at, MonoTime now,
                                          std::uint64_t sequence) {
    if (!have_frame || !frame.has(field)) {
        return absent(signal, unit, now, sequence);
    }
    return measured(frame.values[index_of(field)], signal, unit, sampled_at, now,
                    sequence);
}

[[nodiscard]] SignalId cylinder_signal(SignalId first, std::size_t index) {
    return static_cast<SignalId>(
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(first) +
                                   static_cast<std::uint16_t>(index)));
}

}  // namespace

bool SimConnectLink::open(std::uint16_t port, const std::string& bind_address,
                          std::string& error) {
    return socket_.open(port, bind_address, error);
}

void SimConnectLink::ingest(std::span<const std::byte> datagram, MonoTime now) {
    const DecodeResult decoded = decode(datagram);
    if (!decoded.ok()) {
        ++stats_.rejected;
        stats_.last_rejection = decoded.status;
        return;
    }

    // Piu' vecchio o uguale a quello che gia' abbiamo: e' un duplicato o un
    // sorpasso della rete. Si conta e si butta. L'uguale si butta anche quando
    // il contenuto fosse diverso, perche' due datagrammi con lo stesso numero
    // sono un mittente che si e' riavviato, e in quel caso il numero riparte da
    // zero ed e' il ramo sotto a prenderlo.
    if (has_frame_ && decoded.frame.sequence <= last_sequence_) {
        // Un mittente riavviato riparte da uno: il salto all'indietro e'
        // grande, e trattarlo come fuori ordine bloccherebbe il ponte per
        // sempre. Si riparte con lui.
        const bool restarted = decoded.frame.sequence + 1 < last_sequence_ &&
                               decoded.frame.sequence <= 1;
        if (!restarted) {
            ++stats_.out_of_order;
            return;
        }
        last_sequence_ = 0;
    }

    if (has_frame_ && decoded.frame.sequence > last_sequence_ + 1) {
        stats_.lost += decoded.frame.sequence - last_sequence_ - 1;
    }

    frame_ = decoded.frame;
    last_sequence_ = decoded.frame.sequence;
    received_at_ = now;
    has_frame_ = true;
    ++stats_.accepted;
}

void SimConnectLink::poll(MonoTime now) {
    if (!socket_.is_open()) return;
    for (;;) {
        const std::size_t received = socket_.receive(buffer_);
        if (received == 0) break;
        ingest(std::span<const std::byte>(buffer_.data(), received), now);
    }
}

FlightSnapshot SimConnectLink::flight_snapshot(MonoTime now) const {
    const std::uint64_t sequence = frame_.sequence;
    const MonoTime sampled_at = has_frame_ ? received_at_ : now;

    FlightSnapshot out{};
    out.sequence = sequence;
    out.timestamp = now;

    const auto take = [&](Field field, SignalId signal, Unit unit) {
        return field_sample(frame_, has_frame_, field, signal, unit, sampled_at, now,
                            sequence);
    };

    out.attitude.roll_deg = take(Field::bank, SignalId::roll, Unit::degree);
    out.attitude.pitch_deg = take(Field::pitch, SignalId::pitch, Unit::degree);
    out.attitude.heading_deg =
        take(Field::heading_magnetic, SignalId::heading, Unit::degree);
    out.attitude.turn_rate_deg_s =
        take(Field::turn_rate, SignalId::turn_rate, Unit::degree_per_second);

    // L'asse laterale e' X nel riferimento corpo del simulatore, non Y.
    // Sbagliarlo non si vede subito: in volo livellato l'asse verticale vale
    // circa uno, e la pallina resterebbe incollata a fondo scala con tutti gli
    // altri numeri giusti. Viaggiano tutte e tre proprio per poterlo verificare
    // sul simulatore acceso invece che discuterne.
    out.attitude.lateral_acceleration_g = take(
        Field::acceleration_body_x, SignalId::lateral_acceleration, Unit::gravity);

    out.air_data.indicated_airspeed_kt =
        take(Field::airspeed_indicated, SignalId::indicated_airspeed, Unit::knot);
    out.air_data.pressure_altitude_ft =
        take(Field::pressure_altitude, SignalId::pressure_altitude, Unit::foot);
    out.air_data.vertical_speed_fpm =
        take(Field::vertical_speed, SignalId::vertical_speed, Unit::foot_per_minute);
    out.air_data.indicated_altitude_ft =
        take(Field::indicated_altitude, SignalId::indicated_altitude, Unit::foot);

    // La regolazione barometrica e' un'impostazione, non una misura, anche
    // quando arriva dal simulatore: li' l'ha girata qualcuno, qui la provenienza
    // lo dice. Un millibar e un ettopascal sono la stessa cosa, e il nome della
    // variabile di Flight Simulator conserva il termine vecchio.
    out.air_data.baro_setting_hpa =
        take(Field::kohlsman_mb, SignalId::baro_setting, Unit::hectopascal);
    out.air_data.baro_setting_hpa.source = SourceId::pilot_setting;

    out.position.latitude_deg = take(Field::latitude, SignalId::latitude, Unit::degree);
    out.position.longitude_deg =
        take(Field::longitude, SignalId::longitude, Unit::degree);
    out.position.ground_speed_kt =
        take(Field::gps_ground_speed, SignalId::ground_speed, Unit::knot);
    out.position.gnss_vertical_speed_fpm = take(
        Field::velocity_world_y, SignalId::gnss_vertical_speed, Unit::foot_per_minute);

    // Guida e navigazione restano indisponibili. Flight Simulator ha un pilota
    // automatico e ha le radio, ma questo ponte non li trasporta: il confine
    // del progetto dice che dalla simulazione non arriva un percorso di
    // controllo, e una barra di comando ricevuta dalla rete e' l'inizio di uno.
    // Dichiararle assenti e' la risposta vera finche' non lo sono.
    return out;
}

engine::EngineSnapshot SimConnectLink::engine_snapshot(MonoTime now) const {
    const std::uint64_t sequence = frame_.sequence;
    const MonoTime sampled_at = has_frame_ ? received_at_ : now;

    engine::EngineSnapshot out{};
    out.sequence = sequence;
    out.timestamp = now;

    // Nessun guasto iniettato e nessun giudizio di salute: il simulatore non
    // dichiara di avere un guasto, e dedurlo dai valori sarebbe il lavoro del
    // motore di allarmi, che viene dopo e ha le sue soglie.
    out.health = engine::EngineHealth::normal;
    out.injected_fault = engine::EngineFault::none;

    const auto take = [&](Field field, SignalId signal, Unit unit) {
        return field_sample(frame_, has_frame_, field, signal, unit, sampled_at, now,
                            sequence);
    };

    out.rpm = take(Field::engine_rpm, SignalId::engine_rpm, Unit::revolutions_per_minute);
    out.manifold_pressure_inhg =
        take(Field::manifold_pressure, SignalId::manifold_pressure, Unit::inch_mercury);
    out.oil_pressure_psi =
        take(Field::oil_pressure, SignalId::oil_pressure, Unit::pound_per_square_inch);
    out.oil_temperature_c =
        take(Field::oil_temperature, SignalId::oil_temperature, Unit::celsius);
    out.fuel_pressure_psi =
        take(Field::fuel_pressure, SignalId::fuel_pressure, Unit::pound_per_square_inch);
    out.fuel_flow_gph =
        take(Field::fuel_flow_gph, SignalId::fuel_flow, Unit::gallon_per_hour);
    out.fuel_left_gal =
        take(Field::fuel_left_gal, SignalId::fuel_quantity_left, Unit::gallon);
    out.fuel_right_gal =
        take(Field::fuel_right_gal, SignalId::fuel_quantity_right, Unit::gallon);
    out.bus_voltage_v = take(Field::bus_voltage, SignalId::bus_voltage, Unit::volt);
    out.alternator_current_a =
        take(Field::alternator_amps, SignalId::alternator_current, Unit::ampere);

    // Flight Simulator espone una temperatura testa e una di scarico per
    // motore, non quattro per cilindro. Il primo cilindro le riceve, gli altri
    // tre restano dichiarati assenti: ripetere lo stesso numero su quattro
    // indicatori darebbe l'impressione di quattro misure concordi, che e' il
    // contrario di cio' che un quadro motore serve a mostrare.
    for (std::size_t index = 0; index < out.cht_c.size(); ++index) {
        const SignalId cht = cylinder_signal(SignalId::cylinder_head_temperature_1, index);
        const SignalId egt = cylinder_signal(SignalId::exhaust_gas_temperature_1, index);
        if (index == 0) {
            out.cht_c[index] =
                take(Field::cylinder_head_temperature, cht, Unit::celsius);
            out.egt_c[index] =
                take(Field::exhaust_gas_temperature, egt, Unit::celsius);
        } else {
            out.cht_c[index] = absent(cht, Unit::celsius, now, sequence);
            out.egt_c[index] = absent(egt, Unit::celsius, now, sequence);
        }
    }
    return out;
}

// Nessuna delle due sorgenti svuota il socket: leggono soltanto l'ultimo stato.
//
// E' la stessa regola del banco, e per una ragione che qui morde anche di piu'.
// Volo e motore condividono il collegamento; se entrambe leggessero dalla rete,
// la prima interrogata consumerebbe i datagrammi e la seconda vedrebbe uno
// stato piu' avanti, oppure nulla. Il quadro mostrerebbe un motore che non
// appartiene all'aeroplano disegnato accanto. Chi possiede il ciclo chiama
// SimConnectLink::poll() una volta per fotogramma, prima di interrogare le
// sorgenti.
FlightSnapshot SimConnectFlightSource::poll(MonoTime now,
                                            std::chrono::milliseconds elapsed) {
    (void)elapsed;
    return link_->flight_snapshot(now);
}

engine::EngineSnapshot SimConnectEngineSource::poll(MonoTime now,
                                                    std::chrono::milliseconds elapsed) {
    (void)elapsed;
    return link_->engine_snapshot(now);
}

}  // namespace efis::simconnect
