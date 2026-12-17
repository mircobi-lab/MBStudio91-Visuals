#pragma once
#include <juce_core/juce_core.h>

/*  Rete effetti: una catena di nodi applicata all'uscita del mix (dopo palette e strobo, prima del Pixel).
    Stesso modello e stessi shader di MBVX nel browser (web/mbvx.html), riscritti in GLSL 1.50.
    La catena si modifica dal thread dei messaggi; il renderer ne legge una copia a ogni fotogramma. */
namespace mbv
{
struct FxType
{
    const char* id;        // nome breve (eco, glitch...), uguale a MBVX web
    const char* name;      // nome mostrato
    const char* param;     // nome del parametro del nodo
    const char* hint;
    const char* body;      // corpo GLSL: legge c, uv, px, P, scrive r
    bool hist;             // usa il proprio fotogramma precedente (uPrev)
};

const std::vector<FxType>& fxTypes();
int fxTypeIndex (const juce::String& id);          // -1 se non esiste
const juce::StringArray& fxModNames();             // fisso, battito, bassi, medi, alti, livello

struct FxNode
{
    juce::String type;
    bool on = true;
    float amt = 1.f, p = .5f;
    int mod = 0;                                   // indice in fxModNames()
};

class FxChain
{
public:
    static constexpr int maxNodes = 12;

    std::vector<FxNode> get() const                { const juce::ScopedLock sl (lock); return nodes; }
    void set (std::vector<FxNode> n);
    bool add (const juce::String& type, float amt = 1.f);
    void remove (int i);
    void move (int from, int to);
    void update (int i, const FxNode& n);          // cambia quantità/parametro/modulazione senza toccare l'ordine
    void clear()                                   { set ({}); }

    std::atomic<bool> bypass { false };
    int version() const                            { return ver.load(); }      // cambia quando cambia l'ordine o il numero dei nodi
    int revision() const                           { return rev.load(); }      // cambia a ogni modifica (per l'interfaccia)

    juce::var toVar() const;
    void fromVar (const juce::var&);
    static std::vector<FxNode> nodesFromVar (const juce::var&);
    static juce::var nodesToVar (const std::vector<FxNode>&);

private:
    mutable juce::CriticalSection lock;
    std::vector<FxNode> nodes;
    std::atomic<int> ver { 0 }, rev { 0 };
};
}
