#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "FxChain.h"

class MBVisualsProcessor;

/*  Scaletta: scene a battute (come in MBVX web). Ogni scena è un preset con i suoi parametri, gli effetti del
    mix e (se c'era) la rete effetti, più una durata in battute e il tipo di passaggio. Un battito prima della
    fine la scena successiva va sul deck nascosto; il crossfader parte esattamente sulla battuta grazie
    all'appuntamento in VisualEngine. Tutto sul thread dei messaggi (timer del processore). */
namespace mbv
{
// Imposta un parametro in unità "vere" (gradi, indici delle scelte, 0/1 per i pulsanti)
void setPlain (juce::AudioProcessorValueTreeState&, const juce::String& id, float value);
float getPlain (juce::AudioProcessorValueTreeState&, const juce::String& id);

struct Cue
{
    juce::String name, preset;                       // preset per nome (gli indici cambiano se la cartella utente cambia)
    float p1 = .5f, p2 = .5f, speed = 1.f, react = 1.f;
    int palette = 0, kalGrid = 0;
    float hue = 0, kaleido = 0, feedback = 0, zoom = 0;
    bool mirror = false, invert = false;
    bool hasFx = false; std::vector<FxNode> fx;
    int bars = 8;
    juce::String trans = "b4";                       // cut, b1, b4, b8, b16 (battiti di sfumatura)
};

class Scaletta
{
public:
    explicit Scaletta (MBVisualsProcessor& p) : proc (p) {}

    static const juce::Array<int>& barChoices();     // 1 2 4 8 16 32 64
    static const juce::StringArray& transIds();      // cut b1 b4 b8 b16
    static const juce::StringArray& transNames();

    std::vector<Cue> cues;
    bool loop = true;

    Cue capture (const juce::String& name = {}) const;   // dal deck che si vede
    void add (const Cue& c)                          { if (cues.size() < 99) cues.push_back (c); changed(); }
    void removeAt (int i);
    void swap (int i, int j);
    bool go (int i);                                 // vai subito alla scena
    void play (bool on);
    bool next();
    void tick();                                     // dal timer del processore
    void changed()                                   { ++rev; }

    bool playing() const                             { return isPlaying; }
    int current() const                              { return idx; }
    int revision() const                             { return rev; }
    juce::String status() const;
    float progress() const;                          // 0..1 nella scena corrente

    juce::var toVar() const;
    void fromVar (const juce::var&);

private:
    int visibleDeck() const;
    void prepare (int i, int deck);
    void applyMix (const Cue&);
    double fadeSeconds (const Cue&) const;
    int nextIndex() const                            { const int n = idx + 1; return n < (int) cues.size() ? n : (loop ? 0 : -1); }

    MBVisualsProcessor& proc;
    bool isPlaying = false;
    int idx = -1, prepared = -1, prepDeck = -1, pendingShow = -1, pendingId = 0, nextId = 0, rev = 0;
    double endBar = 0;
};
}
