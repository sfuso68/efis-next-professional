# Ponte SimConnect — specifica V1

Stato: realizzato il 16 novembre 2026. Ricevitore e prove costruiti e verificati
su Windows/MSVC e su Linux/GCC (Raspberry Pi 5, ARM64); trasmettitore costruito
su Windows contro l'SDK 1.8.1 di Flight Simulator 2024. Verifica con il
simulatore acceso: **da fare**, e il paragrafo 8 dice quale.

## 1. Che cos'e', e perche' non e' un secondo motore di volo

`ADR-008` ha deciso un motore di volo scritto in casa, e il punto 11.1 di
[FLIGHT_MODEL_ENGINE_V1](FLIGHT_MODEL_ENGINE_V1.md) ne ha dichiarato il seguito:
un ponte che porti Flight Simulator 2024 sullo stesso bus. Questo documento e'
quel seguito.

Il ponte non aggiunge fisica. Prende le variabili che il simulatore gia'
calcola, le impacchetta in un datagramma e le consegna al banco, che le
pubblica attraverso le stesse interfacce — `FlightSource` e `EngineSource` —
da cui arriva tutto il resto. Il guadagno e' in cio' che il simulatore ha e il
banco no: terreno, meteo, traffico, aeroporti, e un volo che si pilota invece
di scriversi.

Il guadagno di tenerli separati, invece, e' in cio' che il banco ha e il
simulatore no, ed e' il motivo per cui il ponte non sostituisce nulla: **in
Flight Simulator le variabili sono la verita' del modello**. Non esiste uno
strato di sensori, e la velocita' indicata e' la calibrata corretta per un
errore di posizione dichiarato nella configurazione, non una misura con rumore,
ritardo e possibilita' di guasto. Un EFIS alimentato dal ponte si prova contro
uno scenario ricco; un EFIS alimentato dal banco si prova contro un sensore che
mente. `ADR-004` chiede la seconda cosa, e nessun ponte puo' darla.

Da cui la divisione del lavoro, che vale la pena fissare:

| Domanda | Strumento |
|---|---|
| Il percorso dati si comporta come l'altra volta? | `efis-simulator`, copione a scenari |
| Lo strumento dice la verita' in questa condizione? | `efis-fdm`, banco con sensori |
| Lo strumento regge uno scenario che non ho scritto io? | **questo ponte** |

## 2. Forma

Due pezzi che non si somigliano, e un filo fra loro.

```
  macchina Windows                        macchina del banco (Linux o Windows)
  ┌─────────────────────────┐             ┌──────────────────────────────────┐
  │ Flight Simulator 2024   │             │ SimConnectLink                   │
  │          │              │   UDP       │   decodifica, sequenza, statistiche
  │   SimConnect (locale)   │  ────────▶  │          │                       │
  │          │              │  496 byte   │   SimConnectFlightSource         │
  │ efis-simconnect-bridge  │             │   SimConnectEngineSource         │
  └─────────────────────────┘             │          │                       │
                                          │   FlightSourceRouter → EFIS      │
                                          └──────────────────────────────────┘
```

`efis_simconnect` e' la libreria del lato banco: schema, formato del filo,
socket, sorgenti. **Non include nulla di Flight Simulator** e si costruisce
dove si costruisce il resto del progetto. Dipende dal nucleo e non dal motore
di volo: il ricevitore produce gli stessi snapshot, e passare dal modello per
arrivarci sarebbe una dipendenza pagata per niente.

`efis-simconnect-bridge` e' il trasmettitore, e vive solo dove vive il
simulatore: si costruisce su Windows e solo se l'SDK e' installato. CMake lo
cerca da se' nei posti soliti e si puo' indicare con
`-DEFIS_SIMCONNECT_SDK_DIR=...`; se non lo trova dice che non lo costruisce e
tutto il resto si costruisce comunque. Una dipendenza da un prodotto
commerciale non deve rendere incostruibile un banco Linux.

`efis-simconnect-listen` e' l'ascoltatore diagnostico, portabile, e usa lo
stesso `SimConnectLink` dell'EFIS. Deliberatamente lo stesso: uno strumento
diagnostico che segue una strada propria finisce per dire che va tutto bene
mentre il quadro resta vuoto.

## 3. Verso unico

Dal simulatore al banco, mai il contrario. Nessun evento, nessun comando,
nessuna scrittura di variabile: il trasmettitore apre SimConnect, sottoscrive,
impacchetta e spedisce.

Non e' una semplificazione, e' il confine che il progetto si e' dato altrove e
per la stessa ragione. `docs/SYSTEM-SIMULATOR.md` vieta la trasmissione MAVLink
e qualunque percorso di controllo verso l'autopilota; qui vale identico, perche'
uno strumento di sviluppo che puo' muovere l'aeroplano e' un aeroplano che un
giorno si muove da solo. Sul lato banco la conseguenza visibile e' che guida e
navigazione restano **indisponibili** nello snapshot: Flight Simulator ha un
pilota automatico e ha le radio, questo ponte non li trasporta, e dichiararlo
e' l'unica risposta vera.

## 4. Lo schema, e perche' e' congelato

`include/efis/simconnect/variables.hpp` elenca **57 grandezze** in un ordine che
non si cambia: nome come il simulatore lo vuole, unita' richiesta, e a quale
motore la grandezza si applica. L'ordine e' il formato del filo, e le aggiunte
vanno in coda, con la stessa regola di `SignalId`.

E' una copia dei nomi che il banco pubblica in `efis/fdm/sim_vars`, non un
riferimento a quelli, e la ripetizione e' voluta. Il bus del banco cresce quando
serve una grandezza nuova; questo elenco no, perche' ogni modifica invalida i
ricevitori gia' installati. Sono due cose che si assomigliano e hanno regole
opposte.

Spostare una riga non rompe la compilazione: rompe il banco di chi ha
aggiornato una sola delle due parti, e lo rompe in silenzio, mostrando la quota
al posto della velocita'. Per questo nell'intestazione del datagramma viaggia
l'**impronta dello schema** — FNV-1a a 32 bit su nome e unita' di ogni campo, in
ordine — e il ricevitore rifiuta un datagramma la cui impronta non e' la sua
invece di leggerlo storto. Oggi vale `0xccc28077`, lo stesso numero su
Windows/MSVC e su Linux/GCC-ARM64, e `tests/simconnect_tests.cpp` lo ripete in
chiaro: una modifica all'elenco fa cadere quella prova prima che il ponte venga
installato su due macchine con due idee diverse di cosa sia il terzo valore.

Tre grandezze meritano una nota, perche' sono li' per una ragione e non per
completezza.

**Le tre accelerazioni nel riferimento corpo** viaggiano tutte. Su quale sia
l'asse laterale fra X e Y le fonti non concordano, e l'SDK installato elenca i
nomi senza dichiarare la convenzione. Il ricevitore prende la laterale da X, che
e' la convenzione documentata; con tutte e tre sul filo la questione si chiude
in volo livellato invece che a parole — la verticale vale circa uno, la laterale
circa zero. Sbagliare quell'asse non si vedrebbe subito: la pallina resterebbe a
fondo scala con tutti gli altri numeri giusti.

**`VELOCITY WORLD Y`**, la velocita' verticale nel riferimento mondo, e' meta' di
un confronto incrociato: non passa dalla presa statica, quindi non si guasta
insieme al variometro barometrico, ed e' per questo che il modello dati tiene i
due segnali distinti.

**`ENGINE TYPE`** non finisce su nessun indicatore. Serve al paragrafo seguente.

## 5. L'assenza non e' lo zero, e qui c'e' un nemico in piu'

La regola del progetto e' che una grandezza assente si dichiara assente e non si
riempie di zeri. Il datagramma la rispetta con un bit per grandezza: il valore
viaggia comunque, azzerato, e il bit accanto dice che non significa niente.

Il nemico in piu' e' che **Flight Simulator non sa dire "non disponibile"**.
Chiesta la temperatura fra turbine a un motore a pistoni risponde zero, che e'
un numero. Zero gradi fra le turbine e' un dato plausibile, ed e' falso: e'
esattamente la cosa che `ADR-004` chiede di non produrre.

Il ponte lo risolve in due punti.

Alla sottoscrizione: ogni variabile e' definita con una chiamata propria e il
trasmettitore si ricorda l'identificativo del pacchetto inviato, cosi' quando il
simulatore rifiuta un nome che non riconosce — l'eccezione arriva dopo e per
conto suo — sa **quale** riga e' stata rifiutata, e quella grandezza resta
spenta per sempre. Un nome sbagliato degrada a "assente" invece che a un numero
sbagliato, e questo e' anche il motivo per cui qui non serve la distinzione fra
nome confermato e nome documentato che il bus del banco porta con se': li' non
c'era modo di chiedere al simulatore, qui il simulatore risponde.

Alla trasmissione: `apply_engine_type_availability()` spegne le grandezze che il
motore dichiarato non possiede — aspirazione e teste di cilindro su una turbina,
N1 e temperatura fra turbine su un pistoni. Sta nella libreria e non dentro il
trasmettitore perche' una regola che non si puo' provare non si sa se e'
rispettata. **Senza un tipo di motore dichiarato non passa nessuna grandezza
condizionata**: non sapere che motore sia e' una ragione sufficiente per non
affermare nulla sulle sue temperature.

Un terzo caso resta, dichiarato: Flight Simulator espone **una** temperatura
testa e **una** di scarico per motore, non quattro per cilindro. Il primo
cilindro le riceve, gli altri tre sono dichiarati assenti. Ripetere lo stesso
numero su quattro indicatori darebbe l'impressione di quattro misure concordi,
che e' il contrario di cio' che un quadro motore serve a mostrare.

## 6. Il filo

Un datagramma UDP per fotogramma, **496 byte**, ordine dei byte little-endian
dichiarato e non quello della macchina.

```
intestazione, 32 byte
   0  u32  preambolo 0x43534645 ('E','F','S','C')
   4  u16  versione del filo = 1
   6  u16  numero di grandezze = 57
   8  u32  impronta dello schema
  12  u32  riservato, azzerato
  16  u64  sequenza, monotona dal mittente
  24  u64  millisecondi dall'avvio del ponte, misurati sul simulatore
bitmap di disponibilita', 8 byte   (un bit per grandezza)
valori, 57 x 8 byte                (IEEE-754 little-endian)
```

**Perche' UDP.** Lo stato corrente si trasmette a cadenza fissa, e uno stato
vecchio non serve a nessuno: TCP ritrasmetterebbe il fotogramma perduto facendo
aspettare quelli dopo, che su un quadro di volo e' il contrario di cio' che si
vuole. Meglio un buco di un fotogramma che una coda che cresce.

**Perche' tutto lo stato ogni volta, e non soltanto cio' che cambia.** Un
pacchetto perso diventerebbe uno stato perso fino al cambiamento successivo, e
chi si ricollega a meta' volo resterebbe cieco su tutto cio' che in quel momento
e' fermo — in crociera, quasi tutto. Mandando l'intero stato, un pacchetto perso
e' un fotogramma perso e basta, e chi arriva tardi e' allineato al primo
pacchetto che riceve. A sessanta fotogrammi al secondo sono poco piu' di
ventinove kilobyte al secondo: si paga banda, che su una rete locale non manca,
per non pagare in ambiguita'.

**Perche' il motivo del rifiuto e' un'enumerazione e non un booleano.**
`bad_magic` significa che sulla porta arriva altro traffico, `schema_mismatch`
che le due parti hanno versioni diverse, `too_short` che un datagramma e' stato
troncato per strada. Sono tre interventi diversi, e un booleano costringerebbe a
indovinare quale.

## 7. Il lato banco

`SimConnectLink` ascolta, decodifica, tiene l'ultimo stato e conta cio' che non
va: accettati, scartati con il motivo dell'ultimo, fuori ordine, persi.

Due cose che non fa, e sarebbe facile farle.

**Non interpola e non estrapola.** Fra un datagramma e l'altro lo stato resta
quello ricevuto. Inventare la posizione intermedia renderebbe il quadro piu'
fluido e il banco inutile: un EFIS provato contro valori inventati dal suo
stesso ricevitore non e' stato provato.

**Non decide quando un dato e' vecchio.** Timbra ogni campione con l'istante in
cui il datagramma e' arrivato davvero e lascia giudicare a `FlightModel`, dove
l'invecchiamento e' gia' scritto. Una seconda soglia qui vorrebbe dire due
numeri da tenere d'accordo, e un giorno non lo sarebbero piu'. Il silenzio del
simulatore diventa cosi' visibile da solo, senza una riga di codice che lo
sorvegli.

Tre dettagli di comportamento che hanno una prova ciascuno. Il ciclo svuota la
coda del socket invece di leggerne un datagramma per giro, perche' se il
simulatore trasmette piu' in fretta di quanto il quadro giri un datagramma per
volta accumulerebbe un ritardo senza limite. I fuori ordine e i doppi si
scartano, perche' accettare un fotogramma piu' vecchio di quello in mano farebbe
tornare indietro il quadro. Un mittente **riavviato**, che riparte da uno, viene
seguito: trattarlo come un fuori ordine bloccherebbe il collegamento per sempre,
e il banco resterebbe fermo su un volo finito senza dire perche'.

Nessuna delle due sorgenti svuota il socket: leggono soltanto l'ultimo stato, e
chi possiede il ciclo chiama `SimConnectLink::poll()` una volta per fotogramma.
E' la regola del banco, e qui morde di piu': volo e motore condividono il
collegamento, e se entrambe leggessero dalla rete la prima interrogata
consumerebbe i datagrammi e il quadro mostrerebbe un motore che non appartiene
all'aeroplano disegnato accanto.

### Provenienza

Ogni campione porta `Validity::simulated` e `origin.simulated`, come quelli del
banco e per lo stesso vincolo. Il fatto che arrivino da un prodotto commerciale
non li rende meno simulati; se mai di piu', perche' sono i numeri piu' credibili
che questo progetto vedra'.

La provenienza invece e' nuova: `SourceId::flight_simulator`, aggiunta in coda
all'enumerazione perche' gli identificativi gia' scritti nelle registrazioni non
si spostano. Serve perche' banco e simulatore possono essere collegati insieme, e
l'arbitrato deve poterli nominare: sapere che una grandezza e' passata dall'uno
all'altro e' il tipo di evento che si legge dopo, in una registrazione, e che
senza un identificativo proprio non si distinguerebbe da un cambio di nulla.
Resta una sola eccezione, la stessa del banco: la regolazione barometrica e'
`SourceId::pilot_setting`, perche' non e' una misura.

## 8. Uso

Sulla macchina del simulatore, con un volo caricato:

```bash
# elenca lo schema e la sua impronta, senza toccare il simulatore
efis-simconnect-bridge --list-fields

# trasmette al banco
efis-simconnect-bridge --host 192.168.1.45 --port 49500 --verbose

# un fotogramma del simulatore su cinque, per una rete lenta
efis-simconnect-bridge --host 192.168.1.45 --interval 4
```

Sul banco:

```bash
# le grandezze come arrivano
efis-simconnect-listen --port 49500

# gli snapshot come li vedra' l'EFIS, con le assenze dichiarate
efis-simconnect-listen --port 49500 --snapshot
```

Dentro il programma, il ponte si registra come qualunque altra sorgente:

```cpp
auto link = std::make_shared<efis::simconnect::SimConnectLink>();
std::string error;
if (!link->open(49500, {}, error)) { /* dirlo, non proseguire in silenzio */ }

efis::FlightSourceRouter router;
router.add_source(std::make_shared<efis::simconnect::SimConnectFlightSource>(link));

// una volta per fotogramma, prima di interrogare le sorgenti
link->poll(now);
const efis::FlightSnapshot snapshot = router.poll(now, elapsed);
```

## 9. Verifica

`tests/simconnect_tests.cpp`, eseguibile `efis_simconnect_tests`, 15 gruppi.
**Nessuna prova apre un socket**: il collegamento si alimenta con `ingest()`,
che e' la stessa strada dei datagrammi veri senza la rete in mezzo. Una prova
che pretendesse due macchine e un simulatore acceso non verrebbe eseguita, e una
prova che non si esegue non dice niente.

Quattro contano piu' delle altre.

**L'impronta dello schema e' un numero in chiaro nel file di prova.** E' il
punto in cui una modifica all'elenco smette di essere silenziosa.

**L'assenza sopravvive al filo.** Una grandezza spenta si rilegge spenta, e
chiederla non restituisce un numero; sul filo il suo valore e' azzerato, non il
valore vero di un istante passato.

**Il traffico che non e' nostro si riconosce, e per il motivo giusto.** Rumore,
frammento, datagramma troncato, versione diversa, schema diverso: cinque esiti
distinti, ciascuno con la sua causa.

**Senza tipo di motore non passa nessuna grandezza condizionata.** E' la
traduzione diretta di `ADR-004` nel ponte, e se qualcuno un giorno decidesse di
"riempire i buchi" questa prova cadrebbe.

Risultati di questa versione:

- Windows, MSVC 19.51, `/W4 /permissive-`: libreria, prove e **trasmettitore**
  costruiti contro l'SDK 1.8.1 di Flight Simulator 2024, nessun avviso nei file
  nuovi. 15 gruppi di prove superati.
- Linux ARM64, Raspberry Pi 5, GCC 14.2 con
  `-Wall -Wextra -Wpedantic -Wconversion`: libreria, prove e ascoltatore
  compilati **senza un solo avviso**; prove superate; impronta dello schema
  identica a quella di Windows, che e' la verifica che il formato non dipende
  dal compilatore.
- Giro completo su socket vero, in locale sul Raspberry Pi: quattro datagrammi
  inviati e quattro accettati, zero scartati, zero fuori ordine, zero persi;
  velocita' 99,50 kt marcata `simulato`, e le grandezze mai impostate
  dall'altra parte dichiarate `assente`. L'assenza attraversa la rete.

### Quello che non e' verificato

**Il ponte non e' mai stato acceso con Flight Simulator in esecuzione.** Il
trasmettitore compila e collega contro l'SDK vero, e questo e' tutto cio' che si
puo' dire. Restano da vedere tre cose, in questo ordine:

1. **quali nomi il simulatore rifiuta.** Il meccanismo delle eccezioni e'
   scritto e non e' stato esercitato; il numero stampato all'avvio — "definite N
   grandezze su 57" — e' la prima cosa da guardare;
2. **quale sia l'asse laterale.** In volo livellato, `ACCELERATION BODY X` deve
   valere circa zero e `Y` circa uno. Se fosse il contrario, il ricevitore
   cambia un campo e il bus del banco va corretto di conseguenza, perche'
   `efis/fdm/sim_vars` pubblica oggi la laterale sotto `ACCELERATION BODY Y`;
3. **se il blocco dei dati sia allineato.** Il trasmettitore confronta il numero
   di valori ricevuti con quello delle grandezze accettate e, se non
   corrispondono, lo dice e **non trasmette**: un disallineamento di una
   posizione produce numeri plausibili nelle caselle sbagliate, che e' il guasto
   piu' difficile da vedere di tutti.

## 10. Che cosa questo ponte non fa

- Non trasporta guida ne' navigazione, e non le inventa.
- Non scrive niente verso il simulatore: nessun evento, nessun comando.
- Non ha uno strato di sensori, e non puo' averlo: cio' che arriva e' la
  verita' del modello di Flight Simulator. I guasti dei sensori restano del
  banco.
- Non porta il tempo UTC: il campo del datagramma e' il tempo del simulatore
  dall'avvio del ponte, e i campioni restano con `utc_unavailable`.
- Un motore solo. Le variabili sono tutte con indice `:1`, e un bimotore
  richiederebbe una seconda serie — in coda all'elenco, con una nuova impronta.
- Nessun secondo serbatoio reale: le quantita' sinistra e destra arrivano come
  il simulatore le da', ma il ponte non le somma ne' le controlla.

## 11. Seguito possibile

1. **I sensori del banco applicati allo scenario del simulatore.** E' il seguito
   che vale piu' di tutti, e anche il piu' delicato: il datagramma porta gia' le
   grandezze di verita' che servono — velocita' vera, quota, assetto, posizione,
   incidenza, temperatura, vento — e darle in pasto a `SensorSuite` darebbe
   terreno e meteo del simulatore con il rumore, il ritardo e i guasti del banco.
   Il punto delicato e' che `SensorSuite` vuole un `VehicleState`, cioe' una
   verita' completa: i campi che il ponte non trasporta andrebbero dichiarati
   mancanti e non riempiti, altrimenti si costruisce un aeroplano finto per
   alimentare sensori veri.
2. **Due motori**, con la seconda serie di variabili indicizzate.
3. **Registrazione del filo**, per rigiocare un volo di Flight Simulator senza
   Flight Simulator: i datagrammi sono a lunghezza fissa e autodescritti, quindi
   un file di datagrammi e' gia' un formato di registrazione.
4. **Vento e temperatura verso il banco**, per far volare il modello di casa
   nelle condizioni meteo del simulatore e confrontare i due a parita' di aria.
