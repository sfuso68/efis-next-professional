# EFIS NEXT system simulator

The simulator is a deterministic, non-flight test source for the complete EFIS
data path. Every generated sample retains `Validity::simulated` and
`origin.simulated=true`. Its output must never be used for calibration, engine
hour accounting or flight decisions.

## Scenarios

| Scenario | Purpose |
|---|---|
| `full-flight` | Cold-and-dark through shutdown, Treviso–Belluno route |
| `engine-emergency` | Low oil pressure followed by high CHT |
| `electrical-failure` | Alternator loss, low bus voltage and zero alternator current |
| `sensor-degradation` | Sequential airspeed, altitude and navigation loss/recovery |

The 10-minute timeline covers engine start, taxi, takeoff, climb, cruise,
descent, approach, landing and shutdown. It also drives RPM, manifold pressure,
fuel flow, fuel pump, pitot heat, gear locks, flap detents, simulated METAR/TAF
and weather-radar severity.

## Running

```sh
./efis-simulator --scenario full-flight --step-ms 1000 --duration-s 600 \
  --output full-flight.jsonl
```

The JSONL stream uses schema `efis-next.system-simulation.v1`; every row is
explicitly marked `"simulated":true`. Short targeted runs can jump through the
timeline by choosing a larger step. The simulator runs faster than real time so
the complete regression can be checked in seconds.

## Touch console on the PFD

Press `Ctrl+6` during desktop development, or launch the PFD with
`--simulator-preview`, to open the full-screen system test console. The console
selects a scenario, starts or pauses it, seeks anywhere on the ten-minute
timeline and selects 0.5x, 1x, 5x or 20x execution. The PFD, navigation and EMS
page consume the same synchronized frame while it is active. Closing the
console leaves the scenario running; `STOP` returns the display to its normal
source router.

## Safety boundary

- No MAVLink transmission and no autopilot control path.
- No access to serial ports or CAN interfaces.
- No update of authoritative engine-hour state.
- Simulation data remains visibly and structurally distinguishable from live data.
- Intended for software tests and display demonstrations only.

## Three simulators, three questions

Since 26 October 2026 the project also contains a six-degree-of-freedom flight
model with a sensor layer, `efis-fdm` (see `docs/design/FLIGHT_MODEL_ENGINE_V1.md`
and ADR-008), and since 16 November 2026 a bridge that carries Flight Simulator
2024 onto the same interfaces (`docs/design/SIMCONNECT_BRIDGE_V1.md`). Neither
replaces this scenario simulator; the three answer different questions.

| | `efis-simulator` (this document) | `efis-fdm` | SimConnect bridge |
|---|---|---|---|
| Produces | A scripted ten-minute timeline | An integrated trajectory | Whatever the pilot flies in FS 2024 |
| Repeatable | Sample by sample | Run by run, not sample by sample across code changes | Not at all |
| Truth vs indication | One value per quantity | Truth and sensor indication, side by side | Truth only: FS has no sensor layer |
| Faults | Replace or remove a value | Act on the physical condition | None available |
| Scenery and weather | None | Uniform wind, flat ground | Terrain, weather, airports, traffic |
| Answers | Does the data path behave as last time? | Does the instrument tell the truth in this condition? | Does the display hold up in a flight I did not write? |

Use this one for transport regressions, the flight model for tuning a threshold
or exercising the ADR-004 surveillances, and the bridge when the scenario itself
is what you need. The surveillances cannot be exercised through the bridge: its
values are the simulator's own truth, so there is nothing for a cross-check to
disagree with. All three mark every sample simulated, the bridge under its own
`SourceId::flight_simulator`, and none may be used for calibration, engine-hour
accounting or flight decisions. The bridge is one-way by construction: it
receives from FS and sends nothing back, which is the same boundary this
document draws against MAVLink transmission.
