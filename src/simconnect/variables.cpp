#include "efis/simconnect/variables.hpp"

#include <array>

namespace efis::simconnect {
namespace {

// L'ordine di questa tabella e' il formato del filo. Non riordinare per
// leggibilita': l'indice di ogni riga e' il valore di Field, ed e' scritto nei
// datagrammi gia' trasmessi e nelle registrazioni che ne derivano.
constexpr std::array<FieldSpec, field_count> table{{
    {"AIRSPEED INDICATED", "knots", Applies::always},
    {"AIRSPEED TRUE", "knots", Applies::always},
    {"AIRSPEED MACH", "mach", Applies::always},
    {"INDICATED ALTITUDE", "feet", Applies::always},
    {"PRESSURE ALTITUDE", "feet", Applies::always},
    {"VERTICAL SPEED", "feet per minute", Applies::always},
    {"KOHLSMAN SETTING MB", "millibars", Applies::always},
    {"KOHLSMAN SETTING HG", "inHg", Applies::always},
    {"AMBIENT PRESSURE", "inHg", Applies::always},
    {"AMBIENT TEMPERATURE", "celsius", Applies::always},
    {"TOTAL AIR TEMPERATURE", "celsius", Applies::always},
    {"AMBIENT WIND VELOCITY", "knots", Applies::always},
    {"AMBIENT WIND DIRECTION", "degrees", Applies::always},
    {"PLANE PITCH DEGREES", "degrees", Applies::always},
    {"PLANE BANK DEGREES", "degrees", Applies::always},
    {"PLANE HEADING DEGREES MAGNETIC", "degrees", Applies::always},
    {"PLANE HEADING DEGREES TRUE", "degrees", Applies::always},
    {"TURN INDICATOR RATE", "degrees per second", Applies::always},
    {"G FORCE", "gforce", Applies::always},
    {"ACCELERATION BODY Y", "gforce", Applies::always},
    {"INCIDENCE ALPHA", "degrees", Applies::always},
    {"INCIDENCE BETA", "degrees", Applies::always},
    {"STALL WARNING", "bool", Applies::always},
    {"SIM ON GROUND", "bool", Applies::always},
    {"PLANE LATITUDE", "degrees", Applies::always},
    {"PLANE LONGITUDE", "degrees", Applies::always},
    {"PLANE ALTITUDE", "feet", Applies::always},
    {"GPS GROUND SPEED", "knots", Applies::always},
    {"GPS GROUND TRUE TRACK", "degrees", Applies::always},
    {"GROUND VELOCITY", "knots", Applies::always},
    {"GENERAL ENG THROTTLE LEVER POSITION:1", "percent", Applies::always},
    {"ELEVATOR TRIM PCT", "percent", Applies::always},
    {"FLAPS HANDLE PERCENT", "percent", Applies::always},
    {"GEAR HANDLE POSITION", "bool", Applies::always},
    {"GENERAL ENG COMBUSTION:1", "bool", Applies::always},
    {"GENERAL ENG RPM:1", "rpm", Applies::always},
    {"PROP RPM:1", "rpm", Applies::always},
    {"GENERAL ENG MANIFOLD PRESSURE:1", "inHg", Applies::piston_only},
    {"GENERAL ENG OIL PRESSURE:1", "psi", Applies::always},
    {"GENERAL ENG OIL TEMPERATURE:1", "celsius", Applies::always},
    {"GENERAL ENG FUEL PRESSURE:1", "psi", Applies::always},
    {"ENG FUEL FLOW GPH:1", "gallons per hour", Applies::always},
    {"TURB ENG N1:1", "percent", Applies::turbine_only},
    {"TURB ENG ITT:1", "celsius", Applies::turbine_only},
    {"TURB ENG MAX TORQUE PERCENT:1", "percent", Applies::turbine_only},
    {"ELECTRICAL MAIN BUS VOLTAGE:1", "volts", Applies::always},
    {"ELECTRICAL GENALT BUS AMPS:1", "amperes", Applies::always},
    {"FUEL TOTAL QUANTITY", "gallons", Applies::always},
    {"FUEL LEFT QUANTITY", "gallons", Applies::always},
    {"FUEL RIGHT QUANTITY", "gallons", Applies::always},
    {"FUEL TOTAL QUANTITY WEIGHT", "kilograms", Applies::always},
    {"ENGINE TYPE", "enum", Applies::always},
    {"ENG CYLINDER HEAD TEMPERATURE:1", "celsius", Applies::piston_only},
    {"ENG EXHAUST GAS TEMPERATURE:1", "celsius", Applies::piston_only},
    {"ACCELERATION BODY X", "gforce", Applies::always},
    {"ACCELERATION BODY Z", "gforce", Applies::always},
    {"VELOCITY WORLD Y", "feet per minute", Applies::always},
}};

}  // namespace

std::span<const FieldSpec> schema() noexcept {
    return std::span<const FieldSpec>(table);
}

const FieldSpec& spec(Field field) noexcept {
    return table[index_of(field)];
}

std::uint32_t schema_fingerprint() noexcept {
    // FNV-1a a 32 bit. Scelta perche' sta in sei righe e si riscrive identica
    // in qualunque linguaggio: un giorno il mittente potrebbe non essere questo
    // programma, e l'impronta deve restare verificabile da fuori.
    std::uint32_t hash = 2166136261u;
    const auto mix = [&hash](std::string_view text) {
        for (const char character : text) {
            hash ^= static_cast<std::uint32_t>(static_cast<unsigned char>(character));
            hash *= 16777619u;
        }
    };
    // Il separatore e' un byte nullo esplicito: senza di esso due tabelle
    // diverse potrebbero dare la stessa impronta spostando un carattere dal
    // nome all'unita'.
    const std::string_view separator("\0", 1);
    for (const FieldSpec& entry : table) {
        mix(entry.name);
        mix(separator);
        mix(entry.unit);
        mix("\n");
    }
    return hash;
}

}  // namespace efis::simconnect
