// Prove del ponte SimConnect.
//
// Il ponte e' trasporto, e il trasporto si sbaglia in modi suoi: non produce
// numeri assurdi, sposta quelli giusti nella casella sbagliata. Un campo in
// piu' da una parte sola, un ordine invertito, un datagramma arrivato tardi
// accettato come se fosse l'ultimo: tutti guasti che danno un quadro
// perfettamente credibile e completamente falso. Sono questi che le prove qui
// cercano.
//
// Tre proprieta' contano piu' delle altre.
//
// Lo schema e' congelato. L'impronta e' un numero scritto in chiaro in questo
// file: se qualcuno aggiunge una variabile in mezzo all'elenco invece che in
// coda, questa prova cade prima che il ponte venga installato su due macchine
// con due idee diverse di cosa sia il terzo valore.
//
// L'assenza non e' lo zero. E' la regola del progetto, e qui ha un nemico in
// piu': Flight Simulator risponde a tutto, anche a cio' che l'aeroplano non ha.
//
// Niente arriva al quadro senza il marchio di simulato. Vale per il banco, e a
// maggior ragione per un simulatore commerciale, i cui numeri sono i piu'
// credibili che questo progetto vedra'.
//
// Nessuna prova apre un socket. Il ponte si prova attraverso ingest(), che e'
// la stessa strada dei datagrammi veri senza la rete in mezzo: una prova che
// pretende due macchine e un simulatore acceso non si esegue, e una prova che
// non si esegue non dice niente.

#include "efis/simconnect/receiver.hpp"
#include "efis/simconnect/variables.hpp"
#include "efis/simconnect/wire.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace efis;
using namespace efis::simconnect;

// Aggiornare insieme all'elenco delle grandezze, mai da solo.
constexpr std::uint32_t expected_fingerprint = 0xCCC28077u;

int failures = 0;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

void require_near(double value, double expected, double tolerance,
                  const char* message) {
    if (!(std::abs(value - expected) <= tolerance)) {
        std::cerr << "FAILED: " << message << " (atteso " << expected << " +/- "
                  << tolerance << ", ottenuto " << value << ")\n";
        ++failures;
    }
}

// Un fotogramma plausibile: un piccolo aeroplano a pistoni in crociera.
[[nodiscard]] Frame cruising_piston_frame() {
    Frame frame{};
    frame.sequence = 1;
    frame.sim_time_ms = 1000;
    for (std::size_t i = 0; i < field_count; ++i) {
        frame.set(static_cast<Field>(i), 0.0);
    }
    frame.set(Field::airspeed_indicated, 108.0);
    frame.set(Field::airspeed_true, 113.0);
    frame.set(Field::indicated_altitude, 3000.0);
    frame.set(Field::pressure_altitude, 2980.0);
    frame.set(Field::vertical_speed, -20.0);
    frame.set(Field::kohlsman_mb, 1015.0);
    frame.set(Field::pitch, 2.5);
    frame.set(Field::bank, -1.5);
    frame.set(Field::heading_magnetic, 273.0);
    frame.set(Field::heading_true, 275.0);
    frame.set(Field::turn_rate, 0.2);
    frame.set(Field::g_force, 1.0);
    frame.set(Field::acceleration_body_x, 0.03);
    frame.set(Field::acceleration_body_z, 0.01);
    frame.set(Field::latitude, 45.5);
    frame.set(Field::longitude, 9.2);
    frame.set(Field::gps_ground_speed, 110.0);
    frame.set(Field::velocity_world_y, -25.0);
    frame.set(Field::engine_rpm, 2400.0);
    frame.set(Field::manifold_pressure, 24.0);
    frame.set(Field::oil_pressure, 62.0);
    frame.set(Field::oil_temperature, 88.0);
    frame.set(Field::fuel_pressure, 4.2);
    frame.set(Field::fuel_flow_gph, 7.9);
    frame.set(Field::fuel_left_gal, 12.0);
    frame.set(Field::fuel_right_gal, 11.5);
    frame.set(Field::bus_voltage, 13.8);
    frame.set(Field::alternator_amps, 9.0);
    frame.set(Field::cylinder_head_temperature, 182.0);
    frame.set(Field::exhaust_gas_temperature, 690.0);
    frame.set(Field::turbine_n1, 0.0);
    frame.set(Field::turbine_itt, 0.0);
    frame.set(Field::turbine_torque_percent, 0.0);
    frame.set(Field::engine_type, 0.0);  // pistoni
    return frame;
}

[[nodiscard]] std::vector<std::byte> encoded(const Frame& frame) {
    std::vector<std::byte> bytes(wire_datagram_bytes);
    const std::size_t written = encode(frame, bytes);
    bytes.resize(written);
    return bytes;
}

// --- Lo schema ---------------------------------------------------------------

void test_schema_is_frozen() {
    require(field_count == 57, "lo schema ha il numero di grandezze atteso");
    require(schema().size() == field_count,
            "la tabella e l'enumerazione hanno la stessa lunghezza");

    // Estremi dell'elenco: se qualcuno inserisce in testa o in mezzo invece che
    // in coda, almeno uno dei due cambia.
    require(spec(Field::airspeed_indicated).name == "AIRSPEED INDICATED",
            "la prima grandezza e' quella attesa");
    require(spec(Field::velocity_world_y).name == "VELOCITY WORLD Y",
            "l'ultima grandezza e' quella attesa");

    // L'impronta che viaggia nell'intestazione, scritta qui in chiaro.
    //
    // Non e' una ripetizione del codice: e' il punto in cui una modifica
    // all'elenco smette di essere silenziosa. Cambiare lo schema e' legittimo,
    // e questa riga obbliga chi lo cambia a dichiararlo — e a ricordarsi che
    // dall'altra parte del ponte c'e' un programma da aggiornare insieme.
    if (schema_fingerprint() != expected_fingerprint) {
        std::cerr << "FAILED: l'impronta dello schema e' cambiata (attesa 0x"
                  << std::hex << expected_fingerprint << ", ottenuta 0x"
                  << schema_fingerprint() << std::dec
                  << "). Se il cambiamento e' voluto, aggiorna le due parti del "
                     "ponte e questa costante.\n";
        ++failures;
    }

    // Il datagramma ha la dimensione che l'elenco impone.
    require(wire_datagram_bytes == wire_header_bytes + wire_bitmap_bytes +
                                       field_count * sizeof(double),
            "la dimensione del datagramma segue l'elenco");
}

// --- Il filo -----------------------------------------------------------------

void test_round_trip() {
    const Frame original = cruising_piston_frame();
    const std::vector<std::byte> bytes = encoded(original);
    require(bytes.size() == wire_datagram_bytes, "il datagramma ha la lunghezza attesa");

    const DecodeResult decoded = decode(bytes);
    require(decoded.ok(), "il datagramma si rilegge");
    require(decoded.frame.sequence == original.sequence, "la sequenza sopravvive");
    require(decoded.frame.sim_time_ms == original.sim_time_ms,
            "il tempo del simulatore sopravvive");

    for (std::size_t i = 0; i < field_count; ++i) {
        const auto field = static_cast<Field>(i);
        require(decoded.frame.has(field) == original.has(field),
                "la disponibilita' sopravvive");
        if (original.has(field)) {
            require_near(decoded.frame.values[i], original.values[i], 0.0,
                         "il valore sopravvive esattamente");
        }
    }
}

void test_absence_is_not_zero() {
    Frame frame = cruising_piston_frame();
    frame.set(Field::turbine_itt, 742.0);
    frame.clear(Field::turbine_itt);

    const DecodeResult decoded = decode(encoded(frame));
    require(decoded.ok(), "il datagramma si rilegge");
    require(!decoded.frame.has(Field::turbine_itt),
            "la grandezza spenta resta spenta dall'altra parte");
    require(!decoded.frame.get(Field::turbine_itt).has_value(),
            "chiedere una grandezza assente non restituisce un numero");

    // E il valore sul filo e' azzerato, non il 742 di prima: un ricevitore
    // scritto male leggerebbe comunque qualcosa, e non deve essere il valore
    // vero di un istante passato.
    require_near(decoded.frame.values[index_of(Field::turbine_itt)], 0.0, 0.0,
                 "il valore di una grandezza assente non viaggia");
}

void test_foreign_traffic_is_rejected() {
    // Qualcun altro che parla sulla stessa porta.
    const std::array<std::byte, 64> noise{};
    require(decode(noise).status == DecodeStatus::bad_magic,
            "il traffico estraneo si riconosce dal preambolo");

    // Troppo corto per contenere anche solo l'intestazione.
    const std::array<std::byte, 4> tiny{};
    require(decode(tiny).status == DecodeStatus::too_short,
            "un frammento si riconosce dalla lunghezza");

    std::vector<std::byte> good = encoded(cruising_piston_frame());

    // Intestazione buona, corpo mozzo.
    std::vector<std::byte> truncated(good.begin(), good.begin() + 40);
    require(decode(truncated).status == DecodeStatus::too_short,
            "un datagramma troncato non si legge a meta'");

    // Versione del filo diversa.
    std::vector<std::byte> other_version = good;
    other_version[4] = static_cast<std::byte>(wire_version + 1);
    require(decode(other_version).status == DecodeStatus::unsupported_version,
            "una versione diversa si rifiuta invece di interpretarla");

    // Schema diverso: e' il guasto che questo ponte teme di piu', perche' senza
    // impronta darebbe numeri giusti nelle caselle sbagliate.
    std::vector<std::byte> other_schema = good;
    other_schema[8] ^= std::byte{0xFF};
    require(decode(other_schema).status == DecodeStatus::schema_mismatch,
            "uno schema diverso si rifiuta");
}

// --- Il collegamento ---------------------------------------------------------

void test_out_of_order_is_ignored() {
    SimConnectLink link;
    const MonoTime now = MonoClock::now();

    Frame fifth = cruising_piston_frame();
    fifth.sequence = 5;
    fifth.set(Field::airspeed_indicated, 108.0);
    link.ingest(encoded(fifth), now);

    Frame fourth = cruising_piston_frame();
    fourth.sequence = 4;
    fourth.set(Field::airspeed_indicated, 60.0);
    link.ingest(encoded(fourth), now);

    require(link.frame().sequence == 5, "il fotogramma piu' vecchio non sostituisce");
    require(link.statistics().out_of_order == 1, "il fuori ordine si conta");
    require_near(link.frame().values[index_of(Field::airspeed_indicated)], 108.0, 0.0,
                 "il valore resta quello del fotogramma piu' recente");
}

void test_losses_are_counted() {
    SimConnectLink link;
    const MonoTime now = MonoClock::now();

    Frame first = cruising_piston_frame();
    first.sequence = 1;
    link.ingest(encoded(first), now);

    Frame fourth = cruising_piston_frame();
    fourth.sequence = 4;
    link.ingest(encoded(fourth), now);

    require(link.statistics().accepted == 2, "i due arrivati si contano");
    require(link.statistics().lost == 2, "i due mancanti si contano");
}

void test_restart_is_followed() {
    SimConnectLink link;
    const MonoTime now = MonoClock::now();

    Frame late = cruising_piston_frame();
    late.sequence = 100;
    link.ingest(encoded(late), now);

    // Il ponte si riavvia e riparte da uno. Trattarlo come un fuori ordine
    // bloccherebbe il collegamento per sempre, e il banco resterebbe fermo su
    // un volo finito senza dire perche'.
    Frame restarted = cruising_piston_frame();
    restarted.sequence = 1;
    restarted.set(Field::airspeed_indicated, 0.0);
    link.ingest(encoded(restarted), now);

    require(link.frame().sequence == 1, "il mittente riavviato viene seguito");
    require(link.statistics().accepted == 2, "il fotogramma dopo il riavvio si accetta");
}

void test_nothing_received_is_all_absent() {
    SimConnectLink link;
    const MonoTime now = MonoClock::now();
    require(!link.has_frame(), "un collegamento appena nato non ha stato");

    const FlightSnapshot flight = link.flight_snapshot(now);
    require(flight.air_data.indicated_airspeed_kt.validity == Validity::unavailable,
            "senza datagrammi la velocita' e' dichiarata assente");
    require(flight.attitude.roll_deg.validity == Validity::unavailable,
            "senza datagrammi l'assetto e' dichiarato assente");
    require(flight.position.latitude_deg.validity == Validity::unavailable,
            "senza datagrammi la posizione e' dichiarata assente");
    require_near(flight.position.latitude_deg.value, 0.0, 0.0,
                 "il valore e' nullo, ed e' la validita' a dirlo");

    const engine::EngineSnapshot motore = link.engine_snapshot(now);
    require(motore.rpm.validity == Validity::unavailable,
            "senza datagrammi i giri sono dichiarati assenti");
}

void test_every_sample_is_marked_simulated() {
    SimConnectLink link;
    const MonoTime now = MonoClock::now();
    link.ingest(encoded(cruising_piston_frame()), now);

    const FlightSnapshot flight = link.flight_snapshot(now);
    const engine::EngineSnapshot motore = link.engine_snapshot(now);

    const auto check = [](const Sample<double>& sample, const char* name) {
        require(sample.origin.simulated, name);
        require(sample.is_simulated(), name);
    };

    check(flight.attitude.roll_deg, "rollio marcato simulato");
    check(flight.attitude.pitch_deg, "beccheggio marcato simulato");
    check(flight.attitude.heading_deg, "prua marcata simulata");
    check(flight.attitude.turn_rate_deg_s, "rateo di virata marcato simulato");
    check(flight.attitude.lateral_acceleration_g, "accelerazione laterale marcata");
    check(flight.air_data.indicated_airspeed_kt, "velocita' marcata simulata");
    check(flight.air_data.pressure_altitude_ft, "quota di pressione marcata");
    check(flight.air_data.vertical_speed_fpm, "variometro marcato simulato");
    check(flight.air_data.indicated_altitude_ft, "quota indicata marcata");
    check(flight.air_data.baro_setting_hpa, "regolazione marcata simulata");
    check(flight.position.latitude_deg, "latitudine marcata simulata");
    check(flight.position.longitude_deg, "longitudine marcata simulata");
    check(flight.position.ground_speed_kt, "velocita' al suolo marcata");
    check(flight.position.gnss_vertical_speed_fpm, "vs satellitare marcata");
    check(motore.rpm, "giri marcati simulati");
    check(motore.oil_pressure_psi, "pressione olio marcata");
    check(motore.bus_voltage_v, "tensione marcata simulata");
    for (std::size_t i = 0; i < motore.cht_c.size(); ++i) {
        check(motore.cht_c[i], "temperatura testa marcata");
        check(motore.egt_c[i], "temperatura scarico marcata");
    }

    // La provenienza distingue il simulatore commerciale dal banco: sono due
    // cose simulate diverse, e in una registrazione devono restare leggibili
    // come tali.
    require(flight.attitude.roll_deg.source == SourceId::flight_simulator,
            "la provenienza e' il simulatore");
    require(motore.rpm.source == SourceId::flight_simulator,
            "anche il motore dichiara la provenienza");

    // Con una eccezione, la stessa del banco: la regolazione barometrica non e'
    // una misura, e' un valore impostato.
    require(flight.air_data.baro_setting_hpa.source == SourceId::pilot_setting,
            "la regolazione barometrica resta un'impostazione");
}

void test_samples_age_from_arrival() {
    SimConnectLink link;
    const MonoTime arrival = MonoClock::now();
    link.ingest(encoded(cruising_piston_frame()), arrival);

    // Due secondi dopo, senza nuovi datagrammi: il campione deve risultare
    // vecchio di due secondi, non fresco. E' cosi' che il silenzio del ponte
    // diventa visibile senza una soglia scritta qui dentro.
    const MonoTime later = arrival + std::chrono::seconds(2);
    const FlightSnapshot flight = link.flight_snapshot(later);
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(
        later - flight.air_data.indicated_airspeed_kt.sampled_at);
    require(age >= std::chrono::milliseconds(1990) &&
                age <= std::chrono::milliseconds(2010),
            "il campione invecchia dall'istante di arrivo");

    // Il valore resta quello ricevuto: il ricevitore non estrapola.
    require_near(flight.air_data.indicated_airspeed_kt.value, 108.0, 0.0,
                 "il valore non viene estrapolato nel frattempo");
}

void test_engine_type_hides_what_the_engine_lacks() {
    Frame piston = cruising_piston_frame();
    piston.set(Field::turbine_itt, 0.0);
    piston.set(Field::turbine_n1, 0.0);
    piston.set(Field::engine_type, 0.0);
    apply_engine_type_availability(piston);

    require(!piston.has(Field::turbine_itt),
            "su un pistoni la temperatura fra turbine non e' disponibile");
    require(!piston.has(Field::turbine_n1), "su un pistoni N1 non e' disponibile");
    require(piston.has(Field::manifold_pressure),
            "su un pistoni la pressione di aspirazione resta");
    require(piston.has(Field::cylinder_head_temperature),
            "su un pistoni la temperatura testa resta");

    Frame turboprop = cruising_piston_frame();
    turboprop.set(Field::turbine_itt, 742.0);
    turboprop.set(Field::engine_type, 5.0);
    apply_engine_type_availability(turboprop);

    require(turboprop.has(Field::turbine_itt),
            "su una turboelica la temperatura fra turbine c'e'");
    require(!turboprop.has(Field::manifold_pressure),
            "su una turboelica la pressione di aspirazione non esiste");
    require(!turboprop.has(Field::cylinder_head_temperature),
            "su una turboelica non ci sono teste di cilindro");

    // Nessun tipo dichiarato: non si afferma niente. E' il caso del simulatore
    // che non risponde a quella variabile, e un ponte che tirasse a indovinare
    // qui produrrebbe esattamente il dato plausibile e falso che il progetto
    // vieta.
    Frame unknown = cruising_piston_frame();
    unknown.clear(Field::engine_type);
    apply_engine_type_availability(unknown);
    require(!unknown.has(Field::turbine_itt),
            "senza tipo di motore la turbina resta assente");
    require(!unknown.has(Field::manifold_pressure),
            "senza tipo di motore l'aspirazione resta assente");
}

void test_mapping_picks_the_right_fields() {
    SimConnectLink link;
    const MonoTime now = MonoClock::now();

    Frame frame = cruising_piston_frame();
    // Valori distinti fra loro, per accorgersi di uno scambio di casella.
    frame.set(Field::bank, -12.0);
    frame.set(Field::pitch, 3.0);
    frame.set(Field::heading_magnetic, 271.0);
    frame.set(Field::heading_true, 273.0);
    frame.set(Field::acceleration_body_x, 0.07);
    frame.set(Field::acceleration_body_z, 0.98);
    frame.set(Field::indicated_altitude, 3100.0);
    frame.set(Field::pressure_altitude, 2900.0);
    frame.set(Field::kohlsman_mb, 1021.0);
    link.ingest(encoded(frame), now);

    const FlightSnapshot flight = link.flight_snapshot(now);

    // Il rollio viene da PLANE BANK, non da PLANE PITCH: sono i due campi piu'
    // facili da scambiare e i piu' difficili da riconoscere scambiati, perche'
    // in crociera valgono entrambi pochi gradi.
    require_near(flight.attitude.roll_deg.value, -12.0, 0.0,
                 "il rollio viene dall'inclinazione");
    require_near(flight.attitude.pitch_deg.value, 3.0, 0.0,
                 "il beccheggio viene dal beccheggio");

    // La prua e' quella magnetica: il quadro mostra la bussola, non il nord
    // vero.
    require_near(flight.attitude.heading_deg.value, 271.0, 0.0,
                 "la prua e' quella magnetica");

    // La pallina segue l'asse laterale del riferimento corpo, che nel
    // simulatore e' X.
    require_near(flight.attitude.lateral_acceleration_g.value, 0.07, 0.0,
                 "l'accelerazione laterale viene dall'asse X");

    require_near(flight.air_data.indicated_altitude_ft.value, 3100.0, 0.0,
                 "la quota indicata e' quella indicata");
    require_near(flight.air_data.pressure_altitude_ft.value, 2900.0, 0.0,
                 "la quota di pressione e' quella di pressione");
    require_near(flight.air_data.baro_setting_hpa.value, 1021.0, 0.0,
                 "la regolazione arriva in ettopascal");
}

void test_cylinders_beyond_the_first_are_absent() {
    SimConnectLink link;
    const MonoTime now = MonoClock::now();
    link.ingest(encoded(cruising_piston_frame()), now);

    const engine::EngineSnapshot motore = link.engine_snapshot(now);
    require(motore.cht_c[0].validity == Validity::simulated,
            "il primo cilindro ha la sua temperatura");
    require_near(motore.cht_c[0].value, 182.0, 0.0, "e il valore e' quello ricevuto");
    for (std::size_t i = 1; i < motore.cht_c.size(); ++i) {
        require(motore.cht_c[i].validity == Validity::unavailable,
                "gli altri cilindri sono dichiarati assenti");
        require(motore.egt_c[i].validity == Validity::unavailable,
                "e cosi' i loro scarichi");
    }
}

void test_guidance_stays_unavailable() {
    SimConnectLink link;
    const MonoTime now = MonoClock::now();
    link.ingest(encoded(cruising_piston_frame()), now);

    // Il ponte non trasporta guida ne' navigazione, e non deve far finta. Un
    // percorso di controllo che arrivi dalla rete e' il confine che il progetto
    // non attraversa.
    const FlightSnapshot flight = link.flight_snapshot(now);
    require(flight.guidance.commanded_roll_deg.validity == Validity::unavailable,
            "la barra di comando resta indisponibile");
    require(flight.navigation.cdi_deviation_dots.validity == Validity::unavailable,
            "la deviazione di rotta resta indisponibile");
}

void test_sources_read_without_advancing() {
    auto link = std::make_shared<SimConnectLink>();
    const MonoTime now = MonoClock::now();
    link->ingest(encoded(cruising_piston_frame()), now);

    SimConnectFlightSource flight_source(link);
    SimConnectEngineSource engine_source(link);

    require(flight_source.source() == SourceId::flight_simulator,
            "la sorgente di volo dichiara il simulatore");
    require(engine_source.source() == SourceId::flight_simulator,
            "la sorgente motore dichiara il simulatore");

    const FlightSnapshot first = flight_source.poll(now, std::chrono::milliseconds{20});
    const FlightSnapshot second = flight_source.poll(now, std::chrono::milliseconds{20});
    require(first.sequence == second.sequence,
            "interrogare due volte non consuma lo stato");

    const engine::EngineSnapshot motore =
        engine_source.poll(now, std::chrono::milliseconds{20});
    require(motore.sequence == first.sequence,
            "volo e motore vengono dallo stesso fotogramma");
}

}  // namespace

int main() {
    test_schema_is_frozen();
    test_round_trip();
    test_absence_is_not_zero();
    test_foreign_traffic_is_rejected();
    test_out_of_order_is_ignored();
    test_losses_are_counted();
    test_restart_is_followed();
    test_nothing_received_is_all_absent();
    test_every_sample_is_marked_simulated();
    test_samples_age_from_arrival();
    test_engine_type_hides_what_the_engine_lacks();
    test_mapping_picks_the_right_fields();
    test_cylinders_beyond_the_first_are_absent();
    test_guidance_stays_unavailable();
    test_sources_read_without_advancing();

    if (failures != 0) {
        std::cerr << failures << " prove fallite\n";
        return EXIT_FAILURE;
    }
    std::cout << "simconnect_tests: tutte le prove superate\n";
    return EXIT_SUCCESS;
}
