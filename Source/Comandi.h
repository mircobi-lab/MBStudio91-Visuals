#pragma once
#include <juce_core/juce_core.h>

class MBVisualsProcessor;

/*  Comandi scritti (barra Comandi, Ctrl/Cmd+K): le stesse frasi di MBVX nel browser.
    "tunnel, palette ambra, strobo sul 4, fx eco 60%, scena 3"... separate da virgola, "e" o "poi". */
namespace mbv
{
struct ComandoEsito { juce::StringArray fatto, errori; };

ComandoEsito eseguiComandi (MBVisualsProcessor&, const juce::String& testo);
const juce::StringArray& esempiComandi();
juce::StringArray suggerimentiComandi (MBVisualsProcessor&, const juce::String& testo, int max = 8);
}
