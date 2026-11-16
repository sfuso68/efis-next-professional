// Il lato banco del ponte, in forma di strumento da riga di comando.
//
// Serve a tre cose, in ordine di frequenza con cui capitano: vedere se i
// datagrammi arrivano, vedere se arrivano giusti, e avere qualcosa da guardare
// quando il quadro non mostra cio' che si aspettava. E' deliberatamente lo
// stesso codice che alimenta l'EFIS — stesso SimConnectLink, stessa
// decodifica, stesse regole di disponibilita' — perche' uno strumento
// diagnostico che segue una strada propria finisce per dire che va tutto bene
// mentre il quadro resta vuoto.

#include "efis/simconnect/receiver.hpp"
#include "efis/simconnect/variables.hpp"
#include "efis/simconnect/wire.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

namespace {

using namespace efis;
using namespace efis::simconnect;

struct Options final {
    std::uint16_t port{49500};
    std::string bind_address{};
    double seconds{0.0};  // zero: finche' non lo si ferma
    bool snapshot{false};
    bool list_fields{false};
};

void print_usage() {
    std::printf(
        "efis-simconnect-listen - ascolta il ponte e mostra cio' che arriva\n"
        "\n"
        "  --port <numero>      porta UDP di ascolto (predefinito 49500)\n"
        "  --bind <indirizzo>   interfaccia su cui ascoltare (predefinito tutte)\n"
        "  --seconds <n>        durata; zero o assente significa senza fine\n"
        "  --snapshot           mostra lo snapshot di volo invece delle grandezze\n"
        "  --list-fields        elenca lo schema e la sua impronta, poi esci\n"
        "  --help               questo testo\n");
}

[[nodiscard]] bool parse_options(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        const auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "manca il valore di %s\n", name);
                return nullptr;
            }
            return argv[++i];
        };
        if (argument == "--help" || argument == "-h") {
            print_usage();
            return false;
        } else if (argument == "--list-fields") {
            options.list_fields = true;
        } else if (argument == "--snapshot") {
            options.snapshot = true;
        } else if (argument == "--port") {
            const char* value = next("--port");
            if (value == nullptr) return false;
            options.port = static_cast<std::uint16_t>(std::atoi(value));
        } else if (argument == "--bind") {
            const char* value = next("--bind");
            if (value == nullptr) return false;
            options.bind_address = value;
        } else if (argument == "--seconds") {
            const char* value = next("--seconds");
            if (value == nullptr) return false;
            options.seconds = std::atof(value);
        } else {
            std::fprintf(stderr, "argomento sconosciuto: %s\n", argument.c_str());
            print_usage();
            return false;
        }
    }
    return true;
}

[[nodiscard]] const char* validity_label(Validity validity) {
    switch (validity) {
        case Validity::valid: return "valido";
        case Validity::stale: return "scaduto";
        case Validity::unavailable: return "assente";
        case Validity::out_of_range: return "fuori scala";
        case Validity::disagree: return "in disaccordo";
        case Validity::simulated: return "simulato";
        case Validity::degraded: return "degradato";
    }
    return "?";
}

void print_sample(const char* name, const Sample<double>& sample) {
    if (sample.validity == Validity::unavailable) {
        std::printf("  %-24s        --   %s\n", name, validity_label(sample.validity));
        return;
    }
    std::printf("  %-24s %9.2f   %s\n", name, sample.value,
                validity_label(sample.validity));
}

void print_frame(const Frame& frame) {
    std::printf("fotogramma %llu, tempo del simulatore %llu ms\n",
                static_cast<unsigned long long>(frame.sequence),
                static_cast<unsigned long long>(frame.sim_time_ms));
    std::size_t index = 0;
    for (const FieldSpec& entry : schema()) {
        const auto field = static_cast<Field>(index);
        if (frame.has(field)) {
            std::printf("  %-40s %12.4f %s\n", std::string(entry.name).c_str(),
                        frame.values[index], std::string(entry.unit).c_str());
        } else {
            std::printf("  %-40s %12s %s\n", std::string(entry.name).c_str(), "assente",
                        std::string(entry.unit).c_str());
        }
        ++index;
    }
}

void print_snapshot(const FlightSnapshot& flight, const engine::EngineSnapshot& motore) {
    std::printf("volo, sequenza %llu\n",
                static_cast<unsigned long long>(flight.sequence));
    print_sample("rollio deg", flight.attitude.roll_deg);
    print_sample("beccheggio deg", flight.attitude.pitch_deg);
    print_sample("prua mag deg", flight.attitude.heading_deg);
    print_sample("rateo virata deg/s", flight.attitude.turn_rate_deg_s);
    print_sample("acc laterale g", flight.attitude.lateral_acceleration_g);
    print_sample("IAS kt", flight.air_data.indicated_airspeed_kt);
    print_sample("quota press ft", flight.air_data.pressure_altitude_ft);
    print_sample("quota ind ft", flight.air_data.indicated_altitude_ft);
    print_sample("variometro fpm", flight.air_data.vertical_speed_fpm);
    print_sample("QNH hPa", flight.air_data.baro_setting_hpa);
    print_sample("latitudine deg", flight.position.latitude_deg);
    print_sample("longitudine deg", flight.position.longitude_deg);
    print_sample("velocita' suolo kt", flight.position.ground_speed_kt);
    print_sample("vs satellitare fpm", flight.position.gnss_vertical_speed_fpm);
    std::printf("motore, sequenza %llu\n",
                static_cast<unsigned long long>(motore.sequence));
    print_sample("giri rpm", motore.rpm);
    print_sample("aspirazione inHg", motore.manifold_pressure_inhg);
    print_sample("press olio psi", motore.oil_pressure_psi);
    print_sample("temp olio C", motore.oil_temperature_c);
    print_sample("press benzina psi", motore.fuel_pressure_psi);
    print_sample("consumo gph", motore.fuel_flow_gph);
    print_sample("tensione V", motore.bus_voltage_v);
    print_sample("cht 1 C", motore.cht_c[0]);
    print_sample("egt 1 C", motore.egt_c[0]);
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse_options(argc, argv, options)) {
        return 1;
    }
    if (options.list_fields) {
        std::printf("schema del ponte: %zu grandezze, impronta 0x%08lx\n", field_count,
                    static_cast<unsigned long>(schema_fingerprint()));
        std::printf("datagramma: %zu byte\n", wire_datagram_bytes);
        return 0;
    }

    SimConnectLink link;
    std::string error;
    if (!link.open(options.port, options.bind_address, error)) {
        std::fprintf(stderr, "non si apre l'ascolto: %s\n", error.c_str());
        return 1;
    }
    std::printf("in ascolto sulla porta %u, impronta dello schema 0x%08lx\n",
                static_cast<unsigned>(options.port),
                static_cast<unsigned long>(schema_fingerprint()));

    const auto started = MonoClock::now();
    std::uint64_t shown = 0;
    auto last_print = started;

    for (;;) {
        const auto now = MonoClock::now();
        if (options.seconds > 0.0) {
            const auto elapsed = std::chrono::duration<double>(now - started).count();
            if (elapsed >= options.seconds) break;
        }
        link.poll(now);

        if (link.has_frame() && now - last_print >= std::chrono::seconds(1)) {
            last_print = now;
            ++shown;
            std::printf("\n");
            if (options.snapshot) {
                print_snapshot(link.flight_snapshot(now), link.engine_snapshot(now));
            } else {
                print_frame(link.frame());
            }
            const LinkStatistics& stats = link.statistics();
            std::printf(
                "accettati %llu, scartati %llu (%s), fuori ordine %llu, persi %llu\n",
                static_cast<unsigned long long>(stats.accepted),
                static_cast<unsigned long long>(stats.rejected),
                decode_status_name(stats.last_rejection),
                static_cast<unsigned long long>(stats.out_of_order),
                static_cast<unsigned long long>(stats.lost));
            std::fflush(stdout);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    if (shown == 0) {
        std::printf(
            "nessun datagramma. Il ponte gira sulla macchina del simulatore? La porta "
            "e' quella giusta? Il firewall la lascia passare?\n");
    }
    return 0;
}
