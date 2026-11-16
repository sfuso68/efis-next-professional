#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace efis::simconnect {

// Lo schema del ponte: quali variabili di Flight Simulator viaggiano sul filo,
// in quale ordine e con quale unita'.
//
// Questo elenco e' un contratto di trasporto, non una comodita'. Due programmi
// diversi, su due macchine diverse, interpretano gli stessi byte soltanto se
// concordano su questa tabella: per questo l'ordine e' congelato e le aggiunte
// vanno in coda, con la stessa regola di SignalId. Spostare una riga non rompe
// la compilazione, rompe il banco di chi ha aggiornato una sola delle due
// parti, e lo rompe in silenzio mostrando la quota al posto della velocita'.
// Perche' il silenzio non duri c'e' schema_fingerprint(), che viaggia
// nell'intestazione del datagramma e si confronta prima di leggere i valori.
//
// E' deliberatamente una copia dei nomi che il banco pubblica in
// `efis/fdm/sim_vars`, non un riferimento a quelli. Il bus del banco cresce
// quando serve una grandezza nuova; questo elenco no, perche' ogni modifica
// invalida i ricevitori gia' installati. Sono due cose che si assomigliano e
// hanno regole opposte, e tenerle separate costa una ripetizione e risparmia un
// guasto difficile da trovare.

// A quale motore la grandezza si applica.
//
// Serve a una sola cosa, e importante: Flight Simulator non sa dire "non
// disponibile". Chiesta la temperatura fra turbine a un motore a pistoni
// risponde zero, che e' un numero e non un'assenza. Il ponte spegne il bit di
// disponibilita' di quelle grandezze in base al tipo di motore dichiarato dal
// simulatore, perche' uno zero che arriva fino al quadro e' esattamente il dato
// plausibile e falso che ADR-004 chiede di non produrre.
enum class Applies : std::uint8_t { always, piston_only, turbine_only };

// Indice della grandezza sul filo. I valori non si spostano mai.
enum class Field : std::uint16_t {
    airspeed_indicated = 0,
    airspeed_true,
    airspeed_mach,
    indicated_altitude,
    pressure_altitude,
    vertical_speed,
    kohlsman_mb,
    kohlsman_hg,
    ambient_pressure,
    ambient_temperature,
    total_air_temperature,
    wind_velocity,
    wind_direction,
    pitch,
    bank,
    heading_magnetic,
    heading_true,
    turn_rate,
    g_force,
    acceleration_body_y,
    alpha,
    beta,
    stall_warning,
    on_ground,
    latitude,
    longitude,
    altitude_msl,
    gps_ground_speed,
    gps_track,
    ground_velocity,
    throttle_percent,
    elevator_trim_percent,
    flaps_handle_percent,
    gear_handle,
    combustion,
    engine_rpm,
    propeller_rpm,
    manifold_pressure,
    oil_pressure,
    oil_temperature,
    fuel_pressure,
    fuel_flow_gph,
    turbine_n1,
    turbine_itt,
    turbine_torque_percent,
    bus_voltage,
    alternator_amps,
    fuel_total_gal,
    fuel_left_gal,
    fuel_right_gal,
    fuel_total_kg,

    // Da qui in poi: grandezze che il bus del banco non pubblica sotto un nome
    // di Flight Simulator, ma che al ponte servono. Aggiunte in coda.
    engine_type,
    cylinder_head_temperature,
    exhaust_gas_temperature,

    // Le altre due accelerazioni nel riferimento corpo.
    //
    // Viaggiano tutte e tre perche' su quale sia l'asse laterale fra X e Y le
    // fonti non concordano, e l'SDK installato elenca i nomi senza dichiarare
    // la convenzione. Con tutte e tre sul filo la domanda si chiude in volo
    // livellato invece che a parole: quella verticale vale circa uno, la
    // laterale circa zero. Sedici byte per non indovinare l'asse della pallina
    // sono un buon affare.
    acceleration_body_x,
    acceleration_body_z,

    // Velocita' verticale nel riferimento mondo, che e' quella che il
    // satellitare ricava e non quella che la presa statica misura. Viaggia
    // perche' e' meta' di un confronto incrociato: due catene fisicamente
    // indipendenti che misurano la stessa cosa sono cio' che permette a
    // ADR-004 di accorgersi quando una delle due mente.
    velocity_world_y,

    count
};

struct FieldSpec final {
    // Nome della variabile come il simulatore lo vuole, suffisso d'indice
    // compreso. Il ponte lo passa tale e quale a SimConnect.
    std::string_view name;

    // Unita' richiesta. In Flight Simulator l'unita' fa parte della domanda e
    // non della variabile: e' il motivo per cui qui viaggia accanto al nome e
    // non e' una scelta del ricevitore.
    std::string_view unit;

    Applies applies{Applies::always};
};

inline constexpr std::size_t field_count = static_cast<std::size_t>(Field::count);

[[nodiscard]] constexpr std::size_t index_of(Field field) noexcept {
    return static_cast<std::size_t>(field);
}

// La tabella, nell'ordine del filo.
[[nodiscard]] std::span<const FieldSpec> schema() noexcept;

[[nodiscard]] const FieldSpec& spec(Field field) noexcept;

// Impronta dello schema: FNV-1a a 32 bit su nome e unita' di ogni campo, in
// ordine. Due parti che non hanno la stessa tabella ottengono due impronte
// diverse, e il ricevitore rifiuta il datagramma invece di leggerlo storto.
[[nodiscard]] std::uint32_t schema_fingerprint() noexcept;

}  // namespace efis::simconnect
