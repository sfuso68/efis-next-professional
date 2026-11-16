cmake_minimum_required(VERSION 3.24)
project(efis_next VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(EFIS_BUILD_TESTS "Build EFIS Next tests" ON)
option(EFIS_BUILD_QT_RENDERER "Build the Qt Quick PFD when Qt is available" ON)
option(EFIS_REQUIRE_QT_RENDERER "Fail configuration if the Qt Quick PFD cannot be built" OFF)

add_library(efis_core
    src/core/alert_engine.cpp
    src/core/flight_model.cpp
    src/core/node_health.cpp
    src/core/snapshot_arbitrator.cpp
    src/core/flight_source.cpp
    src/core/engine_source.cpp
    src/core/engine_runtime.cpp
    src/core/engine_runtime_store.cpp
    src/core/stasis_monitor.cpp
    src/core/cross_check.cpp
    src/recording/flight_record.cpp
    src/recording/snapshot_recorder.cpp
    src/recording/segmented_recorder.cpp
    src/recording/recorder_status.cpp
    src/display/display_model.cpp
    src/providers/simulation_provider.cpp
    src/providers/simulation_source.cpp
    src/providers/engine_simulation_provider.cpp
    src/simulation/system_simulator.cpp
    src/providers/mavlink_parser.cpp
    src/providers/mavlink_adapter.cpp
    src/providers/esp32_can_adapter.cpp
    src/io/can_source.cpp
    src/providers/dronecan.cpp
    src/io/socketcan_source.cpp
    src/ingest/mavlink_pipeline.cpp
    src/ingest/recording_session.cpp
    src/io/byte_source.cpp
    src/bench/sensor_bench.cpp
    src/core/altimetry.cpp
    src/core/flight_dynamics.cpp
    src/core/signal_access.cpp
    src/instruments/dial.cpp
    src/instruments/panel.cpp
    src/instruments/panel_store.cpp
    src/instruments/horizon.cpp
    src/instruments/svg_dial_renderer.cpp
)
target_include_directories(efis_core PUBLIC include)
target_compile_features(efis_core PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(efis_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(efis_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
endif()

add_executable(efis-core src/apps/efis_core_main.cpp)
target_link_libraries(efis-core PRIVATE efis_core)

add_executable(efis-can-monitor src/apps/efis_can_monitor_main.cpp)
target_link_libraries(efis-can-monitor PRIVATE efis_core)

add_executable(efis-recorder src/apps/efis_recorder_main.cpp)
target_link_libraries(efis-recorder PRIVATE efis_core)

add_executable(efis-simulator src/apps/efis_simulator_main.cpp)
target_link_libraries(efis-simulator PRIVATE efis_core)

# --- Motore di volo ----------------------------------------------------------
# Libreria propria e non parte di efis_core, per la ragione della ADR-002: e' un
# modulo, con un confine. Il nucleo non deve dipendere da essa -- il display e il
# nodo EMS non hanno nulla da fare con un modello aerodinamico -- mentre essa
# dipende dal nucleo, perche' pubblica i suoi snapshot e usa le sue relazioni di
# volo. La direzione della dipendenza e' la cosa che questo confine protegge.
add_library(efis_fdm
    src/fdm/atmosphere.cpp
    src/fdm/airframe.cpp
    src/fdm/propulsion.cpp
    src/fdm/dynamics.cpp
    src/fdm/sensors.cpp
    src/fdm/sim_vars.cpp
    src/fdm/scenario_pilot.cpp
    src/fdm/flight_bench.cpp
)
target_include_directories(efis_fdm PUBLIC include)
target_compile_features(efis_fdm PUBLIC cxx_std_20)
target_link_libraries(efis_fdm PUBLIC efis_core)

if(MSVC)
    target_compile_options(efis_fdm PRIVATE /W4 /permissive-)
else()
    target_compile_options(efis_fdm PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
endif()

add_executable(efis-fdm src/apps/efis_fdm_main.cpp)
target_link_libraries(efis-fdm PRIVATE efis_fdm)

# --- Ponte SimConnect -------------------------------------------------------
# Il collegamento con Flight Simulator, diviso in due pezzi che non si somigliano.
#
# Questa libreria e' il pezzo portabile: schema, formato del filo, socket e
# sorgenti. Non include nulla di Flight Simulator e si costruisce su Linux
# esattamente come su Windows, perche' e' il lato che gira sul banco. Dipende
# dal nucleo e non dal motore di volo: il ricevitore produce gli stessi
# snapshot, e passare dal modello per arrivarci sarebbe una dipendenza pagata
# per niente.
add_library(efis_simconnect
    src/simconnect/variables.cpp
    src/simconnect/wire.cpp
    src/simconnect/udp.cpp
    src/simconnect/receiver.cpp
)
target_include_directories(efis_simconnect PUBLIC include)
target_compile_features(efis_simconnect PUBLIC cxx_std_20)
target_link_libraries(efis_simconnect PUBLIC efis_core)
if(WIN32)
    target_link_libraries(efis_simconnect PUBLIC ws2_32)
endif()

if(MSVC)
    target_compile_options(efis_simconnect PRIVATE /W4 /permissive-)
else()
    target_compile_options(efis_simconnect PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
endif()

# L'ascoltatore diagnostico: stesso codice del ricevitore dell'EFIS, in forma
# visibile. Portabile, perche' serve soprattutto sul nodo che non ha il
# simulatore.
add_executable(efis-simconnect-listen src/apps/efis_simconnect_listen_main.cpp)
target_link_libraries(efis-simconnect-listen PRIVATE efis_simconnect)

# Il trasmettitore, invece, esiste solo dove esiste Flight Simulator. Si
# costruisce soltanto su Windows e soltanto se l'SDK e' installato: e' una
# dipendenza da un prodotto commerciale, e il resto del progetto non deve
# diventare incostruibile per la sua assenza.
set(EFIS_SIMCONNECT_SDK_DIR "" CACHE PATH
    "Cartella dell'SDK di SimConnect, quella che contiene include/SimConnect.h")

if(WIN32)
    find_path(EFIS_SIMCONNECT_INCLUDE_DIR
        NAMES SimConnect.h
        HINTS "${EFIS_SIMCONNECT_SDK_DIR}/include"
              "$ENV{MSFS_SDK}/SimConnect SDK/include"
              "$ENV{MSFS2024_SDK}/SimConnect SDK/include"
              "C:/MSFS SDK/SimConnect SDK/include"
              "C:/MSFS 2024 SDK/SimConnect SDK/include"
              "D:/MSFS SDK/SimConnect SDK/include"
              "D:/MSFS 2024 SDK/SimConnect SDK/include"
    )
    find_library(EFIS_SIMCONNECT_LIBRARY
        NAMES SimConnect
        HINTS "${EFIS_SIMCONNECT_SDK_DIR}/lib"
              "$ENV{MSFS_SDK}/SimConnect SDK/lib"
              "$ENV{MSFS2024_SDK}/SimConnect SDK/lib"
              "C:/MSFS SDK/SimConnect SDK/lib"
              "C:/MSFS 2024 SDK/SimConnect SDK/lib"
              "D:/MSFS SDK/SimConnect SDK/lib"
              "D:/MSFS 2024 SDK/SimConnect SDK/lib"
    )
endif()

if(WIN32 AND EFIS_SIMCONNECT_INCLUDE_DIR AND EFIS_SIMCONNECT_LIBRARY)
    add_executable(efis-simconnect-bridge src/apps/efis_simconnect_bridge_main.cpp)
    target_include_directories(efis-simconnect-bridge PRIVATE
        "${EFIS_SIMCONNECT_INCLUDE_DIR}")
    target_link_libraries(efis-simconnect-bridge PRIVATE
        efis_simconnect "${EFIS_SIMCONNECT_LIBRARY}")
    message(STATUS "Ponte SimConnect: SDK trovato in ${EFIS_SIMCONNECT_INCLUDE_DIR}")
else()
    message(STATUS
        "Ponte SimConnect: trasmettitore non costruito (serve Windows e l'SDK di "
        "SimConnect; indicarlo con -DEFIS_SIMCONNECT_SDK_DIR=...). Il ricevitore e "
        "le sue prove si costruiscono comunque.")
endif()

add_library(efis_reference_renderer src/display/svg_pfd_renderer.cpp)
target_include_directories(efis_reference_renderer PUBLIC include)
target_link_libraries(efis_reference_renderer PUBLIC efis_core)

add_executable(efis-render-pfd src/apps/render_pfd_main.cpp)
target_link_libraries(efis-render-pfd PRIVATE efis_reference_renderer)

# Produce quadranti in SVG per poterli guardare mentre si scrivono, e in
# seguito per confrontarli con le immagini di riferimento.
add_executable(efis-render-dials src/apps/render_dials_main.cpp)
target_link_libraries(efis-render-dials PRIVATE efis_core)

if(EFIS_BUILD_QT_RENDERER)
    set(EFIS_QT_COMPONENTS Core Gui Qml Quick Quick3D QuickControls2 Concurrent Network)
    find_package(Qt6 6.8 QUIET COMPONENTS ${EFIS_QT_COMPONENTS})
    if(Qt6_FOUND)
        qt_standard_project_setup(REQUIRES 6.8)
        qt_add_executable(efis-pfd-qt
            src/renderers/qt/main.cpp
            src/renderers/qt/pfd_controller.cpp
            src/renderers/qt/pfd_controller.hpp
            src/renderers/qt/gpu_map_item.cpp
            src/renderers/qt/gpu_map_item.hpp
            src/renderers/qt/synthetic_vision_item.cpp
            src/renderers/qt/synthetic_vision_item.hpp
            src/renderers/qt/circular_gauge_item.cpp
            src/renderers/qt/circular_gauge_item.hpp
            src/renderers/qt/connectivity_service.cpp
            src/renderers/qt/connectivity_service.hpp
            src/renderers/qt/weather_service.cpp
            src/renderers/qt/weather_service.hpp
            src/renderers/qt/sensor_bench_controller.cpp
            src/renderers/qt/sensor_bench_controller.hpp
        )
        qt_add_qml_module(efis-pfd-qt
            URI EfisNext
            VERSION 1.0
            QML_FILES
                qml/Main.qml
                qml/DataTape.qml
                qml/Hsi.qml
                qml/MaintenanceOverlay.qml
                qml/SensorBenchPanel.qml
                qml/FlightModeAnnunciator.qml
                qml/SystemStatusStrip.qml
                qml/HeadingTape.qml
                qml/SystemMfd.qml
                qml/CommandRail.qml
                qml/ContextLane.qml
                qml/MissionDock.qml
                qml/FlightCanvas.qml
                qml/AdaptivePfd.qml
                qml/PageSelector.qml
                qml/AdaptiveMissionView.qml
                qml/AdaptiveNavigationView.qml
                qml/AdaptiveFpvView.qml
                qml/AdaptiveShell.qml
                qml/AdaptiveEmsView.qml
                qml/EmsSetupOverlay.qml
                qml/Theme.qml
                qml/GpuMapSurface.qml
                qml/WeatherRadarOverlay.qml
                qml/ProfessionalTape.qml
                qml/ProfessionalFma.qml
                qml/ProfessionalVisionSurface.qml
                qml/Terrain3DSurface.qml
                qml/TerrainTile3D.qml
                qml/ProfessionalSystemsDeck.qml
                qml/ProfessionalCircularGauge.qml
                qml/EmsGaugeV3.qml
                qml/EngineTemperatureBars.qml
                qml/EmsVectorIcon.qml
                qml/AdaptiveCanvasView.qml
                qml/SystemSimulatorOverlay.qml
            RESOURCES
                qml/shaders/terrain_taws.frag
        )
        target_link_libraries(efis-pfd-qt PRIVATE
            efis_core efis_fdm Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Quick3D Qt6::QuickControls2 Qt6::Concurrent Qt6::Network)

        # Pagina analogica come applicazione a se'. Gli strumenti entreranno nel
        # selettore con la fase 3, quando esistera' la configurazione che li
        # dispone; fino ad allora serve poterli vedere sul display vero, che e'
        # l'unica prova valida per una modifica di interfaccia.
        qt_add_executable(efis-instruments-qt
            src/apps/instruments_qt_main.cpp
            src/renderers/qt/instrument_item.cpp
            src/renderers/qt/instrument_item.hpp
            src/renderers/qt/instrument_source.cpp
            src/renderers/qt/instrument_source.hpp
        )
        qt_add_qml_module(efis-instruments-qt
            URI EfisInstruments
            VERSION 1.0
            QML_FILES
                qml/InstrumentsMain.qml
                qml/AnalogSixPack.qml
        )
        target_include_directories(efis-instruments-qt PRIVATE src/renderers/qt)
        target_link_libraries(efis-instruments-qt PRIVATE
            efis_core Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)

    else()
        # Un fallimento silenzioso qui e' inaccettabile: senza questo target non
        # esiste alcuna interfaccia di volo, e una configurazione riuscita darebbe
        # l'impressione contraria. Si dichiara sempre quale componente manca.
        set(EFIS_QT_MISSING_COMPONENTS "")
        foreach(efis_qt_component IN LISTS EFIS_QT_COMPONENTS)
            find_package(Qt6${efis_qt_component} 6.8 QUIET)
            if(NOT Qt6${efis_qt_component}_FOUND)
                list(APPEND EFIS_QT_MISSING_COMPONENTS "Qt6${efis_qt_component}")
            endif()
        endforeach()

        if(EFIS_QT_MISSING_COMPONENTS)
            set(EFIS_QT_REASON "componenti mancanti nell'installazione Qt: ${EFIS_QT_MISSING_COMPONENTS}")
        else()
            set(EFIS_QT_REASON "Qt 6.8 o superiore non trovato; indicare l'installazione con -DCMAKE_PREFIX_PATH")
        endif()

        set(EFIS_QT_MESSAGE
            "efis-pfd-qt NON verra' costruito: ${EFIS_QT_REASON}. "
            "Gli eseguibili gia' presenti in build/ restano quelli di una configurazione precedente "
            "e non riflettono le modifiche a src/renderers/qt o a qml/. "
            "Installare i componenti mancanti (su Windows con il MaintenanceTool di Qt) "
            "oppure configurare con -DEFIS_BUILD_QT_RENDERER=OFF per una build del solo core.")

        if(EFIS_REQUIRE_QT_RENDERER)
            message(FATAL_ERROR ${EFIS_QT_MESSAGE})
        endif()
        message(WARNING ${EFIS_QT_MESSAGE})
    endif()
endif()

if(EFIS_BUILD_TESTS)
    enable_testing()
    add_executable(efis_core_tests tests/core_tests.cpp)
    target_include_directories(efis_core_tests PRIVATE tests)
    target_link_libraries(efis_core_tests PRIVATE efis_core efis_reference_renderer)
    # Le registrazioni di riferimento restano file binari sul disco invece di
    # essere trasformate in array C++: cosi' si possono riascoltare con gli
    # strumenti MAVLink e confrontare con l'hardware, che e' il motivo per cui
    # sono state acquisite.
    target_compile_definitions(efis_core_tests PRIVATE
        EFIS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME efis_core_tests COMMAND efis_core_tests)

    # Eseguibile separato: il banco prova si alimenta dalla registrazione reale
    # dell'hardware, e tenerlo distinto dai test del core rende evidente quale
    # dei due stia fallendo.
    add_executable(efis_bench_tests tests/bench_tests.cpp)
    target_link_libraries(efis_bench_tests PRIVATE efis_core)
    target_compile_definitions(efis_bench_tests PRIVATE
        EFIS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME efis_bench_tests COMMAND efis_bench_tests)

    # Le protezioni contro il dato plausibile ma falso hanno un eseguibile
    # proprio: verificano una categoria diversa dal calcolo, e tenerle separate
    # fa vedere subito quale delle due e' caduta.
    # DroneCAN ha un eseguibile proprio: verifica un protocollo e il suo
    # riassemblaggio multi-frame, categoria diversa dal calcolo di una grandezza.
    add_executable(efis_dronecan_tests tests/dronecan_tests.cpp)
    target_link_libraries(efis_dronecan_tests PRIVATE efis_core)
    target_compile_definitions(efis_dronecan_tests PRIVATE
        EFIS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME efis_dronecan_tests COMMAND efis_dronecan_tests)

    # La geometria degli strumenti analogici ha un eseguibile proprio: verifica
    # come un valore viene mostrato, non quanto vale. Una lancetta assente e una
    # ferma su zero contengono la stessa quantita' di inchiostro e due
    # informazioni opposte, e questa e' la categoria che se ne accorge.
    add_executable(efis_instrument_tests tests/instrument_tests.cpp)
    target_link_libraries(efis_instrument_tests PRIVATE efis_core)
    add_test(NAME efis_instrument_tests COMMAND efis_instrument_tests)

    add_executable(efis_safety_tests tests/safety_tests.cpp)
    target_link_libraries(efis_safety_tests PRIVATE efis_core)
    add_test(NAME efis_safety_tests COMMAND efis_safety_tests)

    add_executable(efis_ingest_tests tests/ingest_tests.cpp)
    target_link_libraries(efis_ingest_tests PRIVATE efis_core)
    target_compile_definitions(efis_ingest_tests PRIVATE
        EFIS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME efis_ingest_tests COMMAND efis_ingest_tests)

    add_executable(efis_esp32_tests tests/esp32_tests.cpp)
    target_link_libraries(efis_esp32_tests PRIVATE efis_core)
    add_test(NAME efis_esp32_tests COMMAND efis_esp32_tests)

    add_executable(efis_can_source_tests tests/can_source_tests.cpp)
    target_link_libraries(efis_can_source_tests PRIVATE efis_core)
    target_compile_definitions(efis_can_source_tests PRIVATE
        EFIS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME efis_can_source_tests COMMAND efis_can_source_tests)

    # L'arbitrato ha un eseguibile proprio per la stessa ragione: verifica quale
    # sorgente fornisce una grandezza, non quanto vale. Un guasto qui non sposta
    # un numero, cambia chi lo dice.
    add_executable(efis_arbitration_tests tests/arbitration_tests.cpp)
    target_link_libraries(efis_arbitration_tests PRIVATE efis_core)
    target_compile_definitions(efis_arbitration_tests PRIVATE
        EFIS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME efis_arbitration_tests COMMAND efis_arbitration_tests)

    add_executable(efis_system_simulator_tests tests/system_simulator_tests.cpp)
    target_link_libraries(efis_system_simulator_tests PRIVATE efis_core)
    add_test(NAME efis_system_simulator_tests COMMAND efis_system_simulator_tests)

    # Prove del motore di volo. Eseguibile proprio perche' verificano una
    # categoria diversa: non che il dato sia trasportato bene, ma che il moto,
    # l'atmosfera e i sensori simulati si comportino come la fisica e come
    # l'hardware.
    add_executable(efis_fdm_tests tests/fdm_tests.cpp)
    target_link_libraries(efis_fdm_tests PRIVATE efis_fdm)
    add_test(NAME efis_fdm_tests COMMAND efis_fdm_tests)

    # Prove del ponte. Non aprono nessun socket: il collegamento si alimenta
    # dalla stessa porta da cui entrano i datagrammi veri, senza la rete in
    # mezzo. Una prova che pretendesse due macchine e un simulatore acceso non
    # verrebbe eseguita, e una prova che non si esegue non dice niente.
    add_executable(efis_simconnect_tests tests/simconnect_tests.cpp)
    target_link_libraries(efis_simconnect_tests PRIVATE efis_simconnect)
    add_test(NAME efis_simconnect_tests COMMAND efis_simconnect_tests)
endif()

# --- Nodo EMS ---------------------------------------------------------------
# La sezione motore come processo a se', per il RPi4. Non e' una variante ridotta
# del PFD: e' il confine di modulo della ADR-002 portato a confine di processo.
# Da qui discendono i due vincoli di questo blocco. Primo, l'elenco dei
# componenti Qt e' suo e non tocca Quick3D, Network e Concurrent: un nodo motore
# non ha terreno da rasterizzare ne' meteo da scaricare, e chiederli lo
# renderebbe incostruibile dove servono di meno. Secondo, i file QML sono gli
# stessi del PFD, non copie: una modifica alla pagina motore fatta su questo nodo
# e' gia' nel display completo, che e' la ragione per cui il nodo esiste.
option(EFIS_BUILD_EMS_NODE "Build the standalone EMS engine node when Qt is available" ON)

if(EFIS_BUILD_EMS_NODE)
    set(EFIS_EMS_QT_COMPONENTS Core Gui Qml Quick QuickControls2)
    find_package(Qt6 6.8 QUIET COMPONENTS ${EFIS_EMS_QT_COMPONENTS})
    if(Qt6_FOUND)
        qt_standard_project_setup(REQUIRES 6.8)
        qt_add_executable(efis-ems-qt
            src/nodes/ems/main.cpp
            src/nodes/ems/ems_controller.cpp
            src/nodes/ems/ems_controller.hpp
            src/nodes/ems/capture_request.cpp
            src/nodes/ems/capture_request.hpp
            src/renderers/qt/circular_gauge_item.cpp
            src/renderers/qt/circular_gauge_item.hpp
        )
        qt_add_qml_module(efis-ems-qt
            URI EfisNextEms
            VERSION 1.0
            QML_FILES
                qml/EmsMain.qml
                qml/AdaptiveEmsView.qml
                qml/CommandRail.qml
                qml/ProfessionalCircularGauge.qml
                qml/EmsGaugeV3.qml
                qml/EngineTemperatureBars.qml
                qml/EmsVectorIcon.qml
                qml/EmsSetupOverlay.qml
                qml/Theme.qml
        )
        target_include_directories(efis-ems-qt PRIVATE
            src/nodes/ems src/renderers/qt)
        target_link_libraries(efis-ems-qt PRIVATE
            efis_core Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2)
    else()
        # Stesso principio del renderer completo: se il nodo non si costruisce va
        # detto, perche' un binario vecchio in build/ e una configurazione
        # riuscita insieme fanno credere che la modifica sia stata provata.
        message(WARNING
            "efis-ems-qt NON verra' costruito: Qt 6.8 con ${EFIS_EMS_QT_COMPONENTS} non trovato. "
            "Indicare l'installazione con -DCMAKE_PREFIX_PATH oppure configurare con "
            "-DEFIS_BUILD_EMS_NODE=OFF.")
    endif()
endif()

if(EFIS_BUILD_TESTS)
    # Le prove del motore hanno un eseguibile proprio perche' il nodo EMS e' un
    # processo proprio: quando cade, deve dire che e' caduta la sezione motore e
    # non "il core".
    add_executable(efis_engine_tests tests/engine_tests.cpp)
    target_link_libraries(efis_engine_tests PRIVATE efis_core)
    add_test(NAME efis_engine_tests COMMAND efis_engine_tests)

    add_executable(efis_engine_runtime_tests tests/engine_runtime_tests.cpp)
    target_link_libraries(efis_engine_runtime_tests PRIVATE efis_core)
    add_test(NAME efis_engine_runtime_tests COMMAND efis_engine_runtime_tests)

    add_executable(efis_engine_runtime_store_tests tests/engine_runtime_store_tests.cpp)
    target_link_libraries(efis_engine_runtime_store_tests PRIVATE efis_core)
    add_test(NAME efis_engine_runtime_store_tests COMMAND efis_engine_runtime_store_tests)
endif()
