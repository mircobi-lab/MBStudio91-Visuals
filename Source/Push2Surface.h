#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <array>
#include <map>

class MBVisualsProcessor;
class Push2Display;

/*  Ableton Push 2 come pannello completo di MBStudio91 Visuals (stesso stile di Sample Forge e BellafrateArranger).
    Apre direttamente le porte MIDI del Push (porta User), lo mette in modalità User, accende tutti i 65 tasti e
    i 64 pad con una funzione e disegna sul display 960x160 le pagine con i valori dei rotativi.
    Numeri dei controlli: Ableton push-interface, doc/Push2-map.json e manuale MIDI/Display.
    Il tasto User restituisce il Push ad Ableton Live; premuto di nuovo lo riprende. */
class Push2Surface : private juce::MidiInputCallback, private juce::Timer
{
public:
    explicit Push2Surface (MBVisualsProcessor&);
    ~Push2Surface() override;

    bool connected() const noexcept        { return out != nullptr; }
    bool inputOpen() const noexcept        { return in != nullptr; }
    juce::String status() const;
    static juce::File logFile();

    // prove senza hardware
    void inject (const juce::MidiMessage& m) { handle (m); }
    std::function<void (const juce::MidiMessage&)> sendHook;
    void startIntroForTest()               { startIntro(); }
    bool introRunning() const noexcept     { return intro; }
    void refreshNow()                      { leds (true); }
    juce::Image renderPage() const;
    juce::Image renderIntro (double t) const;
    int currentPage() const noexcept       { return page; }

    static constexpr int numPages = 8;
    static const char* pageName (int);

private:
    MBVisualsProcessor& proc;
    std::unique_ptr<juce::MidiInput> in;
    std::unique_ptr<juce::MidiOutput> out, liveOut;
    juce::String name, lastSeen;
    std::unique_ptr<Push2Display> display;
    std::map<int, int> sent;                 // chiave LED (nota, o 1000 + CC) -> colore mandato
    int scanTicks = 1000, pageTicks = 0, fullRefresh = 0;

    // avvio
    bool intro = false, paletteSet = false, suspended = false;
    double introStart = 0;
    uint32_t paletteGot = 0;
    std::array<std::array<uint8_t, 4>, 17> paletteBackup {};

    // stato del pannello
    int page = 0, bank = 0, sceneSel = 0;
    bool shift = false, select = false, deleteHeld = false, stripTouched = false;
    double encAccum[12] {};
    juce::String flashText; double flashUntil = 0;

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void timerCallback() override;
    void open();
    void close();
    bool isPort (const juce::String& n, bool input, bool userPort) const;
    void sendPushMode (bool user);
    void send (const juce::MidiMessage&);
    void sendSysEx (const std::vector<uint8_t>& withF0F7);
    void log (const juce::String&);
    void excludeFromHost();

    void startIntro();
    void tickIntro();
    void endIntro();
    void setIntroPalette();
    void writeStandardPalette();
    void restorePalette();
    void parseSysEx (const juce::MidiMessage&);
    void suspend();
    void resume();

    void handle (const juce::MidiMessage&);
    void button (int cc, bool down);
    void pad (int row, int col, bool down);
    void encoder (int index, int delta);
    void leds (bool force);
    void flash (const juce::String&);
    void updatePage();

    // aiuti
    int visibleDeck() const;
    int numPresets() const;
    int numBanks() const;
    void loadPreset (int deck, int index, bool fade);
    void setParam (const juce::String& id, float plainValue);
    void toggleParam (const juce::String& id, const juce::String& label);
    float param (const juce::String& id) const;
    juce::String encoderParam (int index) const;         // id del parametro del rotativo nella pagina corrente
    juce::String encoderLabel (int index) const;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Push2Surface)
};
