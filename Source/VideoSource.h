#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <mutex>
#include <vector>

/*  Ingresso video di un deck (iChannel0). Un thread legge e decodifica la clip con le librerie di
    deckard-ffmpeg, la porta a BGRA (già capovolta per OpenGL e ridotta alla misura massima chiesta)
    e la tiene in loop alla sua velocità. Il thread GL prende l'ultimo fotogramma con takeFrame():
    è uno scambio di buffer sotto un mutex breve, senza copie né allocazioni a regime.
    Se il plugin è compilato senza deckard-ffmpeg (MBV_HAS_VIDEO=0), open() restituisce un errore. */
class VideoSource : private juce::Thread
{
public:
    VideoSource();
    ~VideoSource() override;

    static bool available();                         // false se la build non include il video

    // Thread dei messaggi. maxW/maxH: il fotogramma viene ridotto per starci dentro (mai ingrandito).
    bool open (const juce::File& file, int maxW, int maxH, juce::String& error);
    void close();
    bool isOpen() const                              { return opened.load(); }
    juce::File file() const;
    juce::String lastError() const;

    // Thread GL: se c'è un fotogramma più nuovo di lastSeq lo scambia con buf e aggiorna w, h, lastSeq.
    bool takeFrame (std::vector<juce::uint8>& buf, int& w, int& h, juce::uint64& lastSeq);

private:
    void run() override;

    mutable std::mutex m;
    std::vector<juce::uint8> ready;                  // ultimo fotogramma completo
    int readyW = 0, readyH = 0;
    juce::uint64 readySeq = 0;
    juce::File current;
    juce::String error;
    std::atomic<bool> opened { false };
    int limitW = 1920, limitH = 1080;
    juce::CriticalSection openLock;

    struct Impl;
    std::unique_ptr<Impl> impl;
};
