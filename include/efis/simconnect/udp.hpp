#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace efis::simconnect {

// Il trasporto: un socket UDP, aperto in scrittura da una parte e in lettura
// dall'altra.
//
// Perche' UDP e non TCP. Il ponte trasmette lo stato corrente a cadenza fissa,
// e uno stato vecchio non serve a nessuno: TCP ritrasmetterebbe il fotogramma
// perduto facendo aspettare quelli dopo, che e' esattamente il contrario di
// cio' che si vuole su un quadro di volo. Meglio un buco di un fotogramma che
// una coda che si accumula. Si paga con la mancanza di garanzie, e le
// conseguenze sono gestite dove si vedono: numero di sequenza per i fuori
// ordine, impronta dello schema per i mittenti sbagliati, invecchiamento del
// campione per il silenzio.
//
// Verso unico, per scelta. Da qui non si scrive nulla verso il simulatore:
// niente comandi, niente eventi, nessun percorso di controllo. Lo stesso
// vincolo che il simulatore a scenari si da' con MAVLink, e per la stessa
// ragione: uno strumento di sviluppo che puo' muovere l'aeroplano e' un
// aeroplano che un giorno si muove da solo.

class UdpSender final {
public:
    UdpSender() = default;
    UdpSender(const UdpSender&) = delete;
    UdpSender& operator=(const UdpSender&) = delete;
    UdpSender(UdpSender&& other) noexcept;
    UdpSender& operator=(UdpSender&& other) noexcept;
    ~UdpSender();

    // Apre verso host e porta. In caso di errore restituisce falso e riempie
    // `error` con un messaggio leggibile da chi sta al banco, non con un
    // codice.
    [[nodiscard]] bool open(const std::string& host, std::uint16_t port,
                            std::string& error);

    [[nodiscard]] bool is_open() const noexcept;
    void close() noexcept;

    // Spedisce il datagramma. Falso significa che il sistema lo ha rifiutato
    // subito; non significa che sia arrivato, perche' UDP non lo sa dire.
    [[nodiscard]] bool send(std::span<const std::byte> datagram) noexcept;

private:
    std::intptr_t socket_{-1};
    // Indirizzo di destinazione gia' risolto, conservato come blocco opaco per
    // non far entrare le intestazioni di sistema in questo file.
    alignas(8) unsigned char destination_[32]{};
    std::size_t destination_size_{};
};

class UdpReceiver final {
public:
    UdpReceiver() = default;
    UdpReceiver(const UdpReceiver&) = delete;
    UdpReceiver& operator=(const UdpReceiver&) = delete;
    UdpReceiver(UdpReceiver&& other) noexcept;
    UdpReceiver& operator=(UdpReceiver&& other) noexcept;
    ~UdpReceiver();

    // Si mette in ascolto sulla porta. `bind_address` vuoto significa tutte le
    // interfacce.
    [[nodiscard]] bool open(std::uint16_t port, const std::string& bind_address,
                            std::string& error);

    [[nodiscard]] bool is_open() const noexcept;
    void close() noexcept;

    // Legge un datagramma senza bloccare. Zero significa "per ora niente", che
    // e' la condizione normale fra un fotogramma e l'altro e non un errore: il
    // ciclo del quadro chiama questa funzione a ogni giro e non puo' fermarsi
    // ad aspettare il simulatore.
    [[nodiscard]] std::size_t receive(std::span<std::byte> out) noexcept;

private:
    std::intptr_t socket_{-1};
};

}  // namespace efis::simconnect
