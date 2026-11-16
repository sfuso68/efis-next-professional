// Il lato Windows del ponte: sottoscrive le variabili di Flight Simulator e le
// trasmette al banco.
//
// Gira sulla macchina che esegue il simulatore, perche' SimConnect e' un
// collegamento locale e perche' la macchina Linux del banco non ha Flight
// Simulator. Di suo non fa niente: apre, sottoscrive, impacchetta, spedisce. Il
// senso e' tutto nella direzione, che e' una sola — dal simulatore al banco, mai
// il contrario. Nessun evento, nessun comando, nessuna scrittura di variabile:
// uno strumento di sviluppo che puo' muovere l'aeroplano e' un aeroplano che un
// giorno si muove da solo, ed e' lo stesso confine che il simulatore a scenari
// si da' con MAVLink.

#include "efis/simconnect/udp.hpp"
#include "efis/simconnect/variables.hpp"
#include "efis/simconnect/wire.hpp"

#include <windows.h>

#include <SimConnect.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using namespace efis::simconnect;

constexpr SIMCONNECT_DATA_DEFINITION_ID definition_id = 1;
constexpr SIMCONNECT_DATA_REQUEST_ID request_id = 1;

volatile bool running = true;

BOOL WINAPI console_handler(DWORD signal) {
    if (signal == CTRL_C_EVENT || signal == CTRL_BREAK_EVENT ||
        signal == CTRL_CLOSE_EVENT) {
        running = false;
        return TRUE;
    }
    return FALSE;
}

struct Options final {
    std::string host{"127.0.0.1"};
    std::uint16_t port{49500};
    // Ogni quanti fotogrammi del simulatore trasmettere. Zero significa tutti:
    // a sessanta fotogrammi al secondo sono poco piu' di ventisette kilobyte al
    // secondo, che su una rete locale non si notano.
    DWORD interval{0};
    bool verbose{false};
    bool list_fields{false};
};

void print_usage() {
    std::printf(
        "efis-simconnect-bridge - trasmette lo stato di Flight Simulator al banco\n"
        "\n"
        "  --host <nome|indirizzo>  destinazione (predefinito 127.0.0.1)\n"
        "  --port <numero>          porta UDP di destinazione (predefinito 49500)\n"
        "  --interval <n>           trasmetti un fotogramma del simulatore su n+1\n"
        "  --list-fields            elenca lo schema e la sua impronta, poi esci\n"
        "  --verbose                una riga di stato al secondo\n"
        "  --help                   questo testo\n"
        "\n"
        "Il ponte legge e basta: non invia eventi ne' comandi al simulatore.\n");
}

void print_fields() {
    std::printf("schema del ponte: %zu grandezze, impronta 0x%08lx\n", field_count,
                static_cast<unsigned long>(schema_fingerprint()));
    std::printf("datagramma: %zu byte\n\n", wire_datagram_bytes);
    std::size_t index = 0;
    for (const FieldSpec& entry : schema()) {
        const char* applies = entry.applies == Applies::piston_only  ? " [solo pistoni]"
                              : entry.applies == Applies::turbine_only ? " [solo turbina]"
                                                                       : "";
        std::printf("%3zu  %-40s %-20s%s\n", index,
                    std::string(entry.name).c_str(), std::string(entry.unit).c_str(),
                    applies);
        ++index;
    }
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
        } else if (argument == "--verbose") {
            options.verbose = true;
        } else if (argument == "--host") {
            const char* value = next("--host");
            if (value == nullptr) return false;
            options.host = value;
        } else if (argument == "--port") {
            const char* value = next("--port");
            if (value == nullptr) return false;
            options.port = static_cast<std::uint16_t>(std::atoi(value));
        } else if (argument == "--interval") {
            const char* value = next("--interval");
            if (value == nullptr) return false;
            options.interval = static_cast<DWORD>(std::atoi(value));
        } else {
            std::fprintf(stderr, "argomento sconosciuto: %s\n", argument.c_str());
            print_usage();
            return false;
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse_options(argc, argv, options)) {
        return 1;
    }
    if (options.list_fields) {
        print_fields();
        return 0;
    }

    ::SetConsoleCtrlHandler(console_handler, TRUE);

    UdpSender sender;
    std::string error;
    if (!sender.open(options.host, options.port, error)) {
        std::fprintf(stderr, "non si apre il socket: %s\n", error.c_str());
        return 1;
    }

    HANDLE simconnect = nullptr;
    if (FAILED(::SimConnect_Open(&simconnect, "EFIS Next bridge", nullptr, 0, nullptr,
                                 0))) {
        std::fprintf(stderr,
                     "Flight Simulator non risponde. Il simulatore deve essere in "
                     "esecuzione, con un volo caricato.\n");
        return 1;
    }

    // Una definizione per grandezza, nell'ordine dello schema. L'identificativo
    // del pacchetto inviato serve a ricollegare l'eventuale eccezione alla riga
    // che l'ha provocata: le eccezioni arrivano dopo e per conto loro, e senza
    // questa mappa si saprebbe che una definizione e' stata rifiutata ma non
    // quale.
    std::unordered_map<DWORD, std::size_t> pending;
    std::vector<bool> accepted(field_count, true);
    {
        std::size_t index = 0;
        for (const FieldSpec& entry : schema()) {
            const std::string name(entry.name);
            const std::string unit(entry.unit);
            ::SimConnect_AddToDataDefinition(simconnect, definition_id, name.c_str(),
                                             unit.c_str(), SIMCONNECT_DATATYPE_FLOAT64);
            DWORD sent = 0;
            if (SUCCEEDED(::SimConnect_GetLastSentPacketID(simconnect, &sent))) {
                pending[sent] = index;
            }
            ++index;
        }
    }

    // Si lascia al simulatore un momento per rifiutare cio' che non riconosce,
    // prima di chiedere i dati. Una variabile rifiutata non compare nel blocco
    // che arrivera', e leggerlo senza saperlo sposterebbe di una posizione tutti
    // i valori successivi: la velocita' finirebbe nella casella della quota.
    const DWORD settle_deadline = ::GetTickCount() + 500;
    while (::GetTickCount() < settle_deadline) {
        SIMCONNECT_RECV* received = nullptr;
        DWORD size = 0;
        while (SUCCEEDED(::SimConnect_GetNextDispatch(simconnect, &received, &size))) {
            if (received->dwID != SIMCONNECT_RECV_ID_EXCEPTION) continue;
            const auto* exception =
                reinterpret_cast<const SIMCONNECT_RECV_EXCEPTION*>(received);
            const auto found = pending.find(exception->dwSendID);
            if (found == pending.end()) continue;
            accepted[found->second] = false;
            std::fprintf(stderr, "il simulatore rifiuta \"%s\": eccezione %lu\n",
                         std::string(schema()[found->second].name).c_str(),
                         static_cast<unsigned long>(exception->dwException));
        }
        ::Sleep(10);
    }

    std::vector<std::size_t> defined;
    defined.reserve(field_count);
    for (std::size_t i = 0; i < field_count; ++i) {
        if (accepted[i]) defined.push_back(i);
    }
    std::printf("definite %zu grandezze su %zu, verso %s:%u\n", defined.size(),
                field_count, options.host.c_str(),
                static_cast<unsigned>(options.port));

    if (FAILED(::SimConnect_RequestDataOnSimObject(
            simconnect, request_id, definition_id, SIMCONNECT_OBJECT_ID_USER,
            SIMCONNECT_PERIOD_SIM_FRAME, SIMCONNECT_DATA_REQUEST_FLAG_DEFAULT, 0,
            options.interval, 0))) {
        std::fprintf(stderr, "il simulatore non accetta la richiesta dei dati\n");
        ::SimConnect_Close(simconnect);
        return 1;
    }

    const auto started = std::chrono::steady_clock::now();
    std::array<std::byte, wire_datagram_bytes> datagram{};
    std::uint64_t sequence = 0;
    std::uint64_t sent_count = 0;
    std::uint64_t send_failures = 0;
    bool layout_reported = false;
    auto last_report = started;

    while (running) {
        SIMCONNECT_RECV* received = nullptr;
        DWORD size = 0;
        bool idle = true;
        while (SUCCEEDED(::SimConnect_GetNextDispatch(simconnect, &received, &size))) {
            idle = false;
            if (received->dwID == SIMCONNECT_RECV_ID_QUIT) {
                running = false;
                break;
            }
            if (received->dwID == SIMCONNECT_RECV_ID_EXCEPTION) {
                const auto* exception =
                    reinterpret_cast<const SIMCONNECT_RECV_EXCEPTION*>(received);
                std::fprintf(stderr, "eccezione %lu dal simulatore\n",
                             static_cast<unsigned long>(exception->dwException));
                continue;
            }
            if (received->dwID != SIMCONNECT_RECV_ID_SIMOBJECT_DATA) continue;

            const auto* block =
                reinterpret_cast<const SIMCONNECT_RECV_SIMOBJECT_DATA*>(received);
            if (block->dwRequestID != request_id) continue;

            // Il blocco deve contenere esattamente le grandezze accettate. Se
            // non e' cosi' non si indovina: si dice e non si trasmette. Un
            // disallineamento di una posizione produce numeri perfettamente
            // plausibili nelle caselle sbagliate, che e' il guasto piu'
            // difficile da vedere di tutti.
            if (block->dwDefineCount != defined.size()) {
                if (!layout_reported) {
                    std::fprintf(stderr,
                                 "il simulatore risponde con %lu valori invece di "
                                 "%zu: non trasmetto\n",
                                 static_cast<unsigned long>(block->dwDefineCount),
                                 defined.size());
                    layout_reported = true;
                }
                continue;
            }

            const auto* values = reinterpret_cast<const double*>(&block->dwData);
            Frame frame{};
            for (std::size_t i = 0; i < defined.size(); ++i) {
                frame.set(static_cast<Field>(defined[i]), values[i]);
            }
            apply_engine_type_availability(frame);

            frame.sequence = ++sequence;
            frame.sim_time_ms = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - started)
                    .count());

            const std::size_t written = encode(frame, datagram);
            if (written == 0 || !sender.send(std::span<const std::byte>(
                                    datagram.data(), written))) {
                ++send_failures;
            } else {
                ++sent_count;
            }
        }

        if (options.verbose) {
            const auto now = std::chrono::steady_clock::now();
            if (now - last_report >= std::chrono::seconds(1)) {
                std::printf("inviati %llu, falliti %llu\n",
                            static_cast<unsigned long long>(sent_count),
                            static_cast<unsigned long long>(send_failures));
                std::fflush(stdout);
                last_report = now;
            }
        }
        if (idle) {
            // Un millisecondo: abbastanza per non consumare un processore
            // intero ad aspettare, troppo poco per perdere un fotogramma anche
            // alla cadenza piu' alta del simulatore.
            ::Sleep(1);
        }
    }

    ::SimConnect_Close(simconnect);
    std::printf("chiuso. inviati %llu datagrammi, falliti %llu\n",
                static_cast<unsigned long long>(sent_count),
                static_cast<unsigned long long>(send_failures));
    return 0;
}
