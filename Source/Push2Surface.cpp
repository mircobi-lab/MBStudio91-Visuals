#include "Push2Surface.h"
#include "PluginProcessor.h"
#if defined (JucePlugin_Build_Standalone) && JucePlugin_Build_Standalone
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/juce_audio_plugin_client.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif
#include "push2/Push2Display.h"
#include "push2/Push2Protocol.h"
#include "MBStudioLookAndFeel.h"
#include "MBStudioUIFonts.h"
#include <cmath>

/*  Mappa dei comandi (la stessa è scritta nel README, sezione "Ableton Push 2"):

    TASTI SOPRA IL DISPLAY (102-109): pagine MIX, DECK A, DECK B, COLORE, RETE, SCALETTA, TEMPO, AIUTO.
    ROTATIVI 71-78: gli 8 valori della pagina, con nome e valore sul display sopra ognuno. Shift o Select: piano.
    TEMPO (14): BPM (passa il clock su Interno)   SWING (15): crossfader   MASTER (79): master.
    STRISCIA: crossfader (barra dal basso, senza ritorno).
    PAD (riga 1 in alto): righe 1-4 i 32 preset del banco (verde = deck che si vede, blu = l'altro deck);
      nelle pagine MIX/COLORE/... vanno sul deck nascosto e sfumano, in DECK A / DECK B vanno su quel deck;
      Shift + pad = subito sul deck che si vede. Riga 5: palette 1-8 (Shift: Pantone, Monocolore).
      Riga 6: nodi della rete 1-8 (acceso/spento; vuoto = aggiunge un nodo; Delete tenuto = toglie).
      Riga 7: scene della scaletta (vai; la prima vuota cattura; Delete tenuto = cancella).
      Riga 8: VAI A, VAI B, STROBO (tenuto), BUIO, INVERTI, SPECCHIO, TAP, PRIMO BATTITO.
    TASTI SOTTO IL DISPLAY (20-27): BANCO 1-4 dei preset, CATTURA, DA CAPO, RETE ESCLUSA, PROIETTORE.
    COLONNA A DESTRA (43 in alto ... 36 in basso): strobo 1/beat, 2/beat, 4/beat, 1/battuta; caleidoscopi 1, 2, 4, 8.
    ALTRI TASTI: Play scaletta play/stop, Record cattura scena, Stop scaletta stop (Shift: buio), Automate BPM
      dall'audio, Tap Tempo tap, Metronome primo battito, Mute buio, Solo strobo tenuto, Convert specchio,
      Accent inverti, Repeat strobo fisso, Scale palette successiva, Double Loop BPM x2, Quantize BPM /2,
      Duplicate copia il deck che si vede sull'altro, New preset a caso, Fixed Length transizione taglio/1 s,
      Undo torna all'altro deck, Delete (tenuto) cancella, Setup qualità, Layout scambia DECK A/B,
      Add Device aggiunge un nodo, Add Track scena successiva, Octave su/giù banco preset, Page < > preset
      precedente/successivo sul deck che si vede, frecce sinistra/destra pagina, su/giù scena selezionata,
      Mix/Device/Clip/Browse/Master/Note/Session pagine MIX/RETE/SCALETTA/DECK/COLORE/TEMPO/AIUTO,
      Shift e Select modificatori, User restituisce il Push ad Ableton Live (di nuovo: lo riprende). */

using namespace mbv;
namespace ui = mbstudio::ui;

namespace
{
juce::String U (const char* s) { return juce::String::fromUTF8 (s); }

// tavolozza: 0 nero, 122 bianco, 124 grigio scuro, 125 blu, 126 verde, 127 rosso (documentati);
// 1-6 riscritti come in BellafrateArranger: blu tenue, verde tenue, bianco tenue, ambra, ambra tenue, rosso tenue
constexpr int black = 0, white = 122, greyDark = 124, blue = 125, green = 126, red = 127;
constexpr int dimBlue = 1, dimGreen = 2, dimWhite = 3, amber = 4, dimAmber = 5, dimRed = 6;
constexpr int wDim = 16, wOn = 127;
const juce::Colour paletteRgb[7] = { {}, juce::Colour (0, 22, 80), juce::Colour (0, 60, 12), juce::Colour (34, 34, 34),
                                     juce::Colour (255, 110, 0), juce::Colour (70, 26, 0), juce::Colour (80, 0, 0) };

const int allButtons[] = { 3, 9, 118, 119, 60, 61, 29, 35, 117, 116, 88, 87, 90, 89, 86, 85,
                           102, 103, 104, 105, 106, 107, 108, 109, 20, 21, 22, 23, 24, 25, 26, 27,
                           43, 42, 41, 40, 39, 38, 37, 36, 30, 59, 52, 53, 110, 112, 111, 113, 28,
                           46, 47, 44, 45, 56, 57, 58, 31, 50, 51, 55, 54, 62, 63, 49, 48 };

const char* pageNames[8] = { "MIX", "DECK A", "DECK B", "COLORE", "RETE", "SCALETTA", "TEMPO", "AIUTO" };
const char* rowActions[8] = { "VAI A", "VAI B", "STROBO", "BUIO", "INVERTI", "SPECCHIO", "TAP", "PRIMO" };
const char* lowerNames[8] = { "BANCO 1", "BANCO 2", "BANCO 3", "BANCO 4", "CATTURA", "DA CAPO", "RETE OFF", "PROIETTORE" };
constexpr int presetsPerBank = 32;

juce::File logFolder() { return juce::FileLogger::getSystemLogFileFolder().getChildFile ("MBStudio91"); }
}

// Valore leggibile: scelte e interruttori col loro nome, numeri a due decimali (interi se il passo è 1), con l'unità
static juce::String valueText (juce::RangedAudioParameter& p)
{
    if (dynamic_cast<juce::AudioParameterChoice*> (&p) != nullptr || dynamic_cast<juce::AudioParameterBool*> (&p) != nullptr)
        return ui::upper (p.getCurrentValueAsText());
    const float v = p.convertFrom0to1 (p.getValue());
    const auto& r = p.getNormalisableRange();
    juce::String t = r.interval >= 1.f ? juce::String (juce::roundToInt (v)) : juce::String (v, r.interval >= .1f ? 1 : 2);
    const auto unit = p.getLabel();
    return unit.isNotEmpty() ? t + " " + ui::upper (unit) : t;
}

const char* Push2Surface::pageName (int i) { return i >= 0 && i < numPages ? pageNames[i] : ""; }
juce::File Push2Surface::logFile() { return logFolder().getChildFile ("MBStudio91Visuals-Push2.log"); }

Push2Surface::Push2Surface (MBVisualsProcessor& p) : proc (p)
{
    startTimerHz (30);
}

Push2Surface::~Push2Surface()
{
    stopTimer();
    close();
}

juce::String Push2Surface::status() const
{
    if (out == nullptr) return "Push 2: non trovato (porta User)";
    if (suspended) return "Push 2: restituito ad Ableton Live (premi User per riprenderlo)";
    return "Push 2: collegato (" + name + ")" + (in == nullptr ? juce::String (", ingresso non ancora aperto") : juce::String());
}

void Push2Surface::log (const juce::String& line)
{
    auto f = logFile();
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 512 * 1024) f.deleteFile();
    f.appendText (juce::Time::getCurrentTime().toString (true, true, true, true) + "  " + line + "\n");
}

bool Push2Surface::isPort (const juce::String& n, bool input, bool userPort) const
{
    const auto s = n.toLowerCase();
    if (! (s.contains ("push 2") || s.contains ("push2"))) return false;
    if (! userPort) return true;
    // porta User: sul Mac "Ableton Push 2 User Port" oppure "Ableton Push 2 Port 2", su Windows MIDIIN2 / MIDIOUT2
    return s.contains ("user") || s.contains ("port 2") || s.contains (input ? "midiin2" : "midiout2");
}

void Push2Surface::sendPushMode (bool user)
{
    const auto bytes = push2::setMidiMode (user ? push2::midiModeUser : push2::midiModeLive);
    const auto msg = juce::MidiMessage::createSysExMessage (bytes.data() + 1, (int) bytes.size() - 2);
    send (msg);
    // il comando vale da tutte e due le porte: lo mandiamo anche dalla porta Live
    if (liveOut == nullptr && user)
        for (auto& d : juce::MidiOutput::getAvailableDevices())
            if (isPort (d.name, false, false) && ! isPort (d.name, false, true))
                if ((liveOut = juce::MidiOutput::openDevice (d.identifier)) != nullptr) { log ("porta Live aperta per il comando: " + d.name); break; }
    if (liveOut != nullptr) liveOut->sendMessageNow (msg);
    log (U ("modalità ") + (user ? "User" : "Live") + " mandata" + (liveOut != nullptr ? " (porta User e porta Live)" : ""));
    if (! user) liveOut.reset();
}

void Push2Surface::open()
{
    juce::StringArray seen;
    juce::MidiDeviceInfo inInfo, outInfo;
    for (auto& d : juce::MidiInput::getAvailableDevices()) { seen.add ("in: " + d.name); if (inInfo.identifier.isEmpty() && isPort (d.name, true, true)) inInfo = d; }
    for (auto& d : juce::MidiOutput::getAvailableDevices()) { seen.add ("out: " + d.name); if (outInfo.identifier.isEmpty() && isPort (d.name, false, true)) outInfo = d; }
    const auto seenText = seen.joinIntoString (" | ");
    if (seenText != lastSeen) { log ("porte MIDI: " + (seenText.isEmpty() ? juce::String ("nessuna") : seenText)); lastSeen = seenText; }
    if (in == nullptr && inInfo.identifier.isNotEmpty())
    {
        in = juce::MidiInput::openDevice (inInfo.identifier, this);
        log (in != nullptr ? "ingresso aperto: " + inInfo.name : "ingresso NON aperto: " + inInfo.name);
        if (in != nullptr) in->start();
    }
    if (out == nullptr && outInfo.identifier.isNotEmpty())
    {
        out = juce::MidiOutput::openDevice (outInfo.identifier);
        log (out != nullptr ? "uscita aperta: " + outInfo.name : "uscita NON aperta: " + outInfo.name);
        if (out != nullptr)
        {
            name = outInfo.name; sent.clear();
            sendPushMode (true);
            sendSysEx (push2::setTouchStripConfig (push2::stripModWheel));     // striscia = crossfader, senza ritorno al centro
            if (display == nullptr && juce::SystemStats::getEnvironmentVariable ("MBV_NO_PUSH_DISPLAY", {}).isEmpty())
            {
                display = std::make_unique<Push2Display>();
                display->onLog = [] (const juce::String& line) { logFile().appendText ("display: " + line + "\n"); };
            }
            if (juce::SystemStats::getEnvironmentVariable ("MBV_NO_PUSH_INTRO", {}).isEmpty()) startIntro();
            else { writeStandardPalette(); leds (true); }
        }
    }
    excludeFromHost();
}

void Push2Surface::close()
{
    if (out != nullptr)
    {
        // luci spente e Push restituito com'era: tavolozza di prima, striscia di serie, modalità Live
        for (int n = 36; n < 100; ++n) send (juce::MidiMessage::noteOn (1, n, (juce::uint8) 0));
        for (int cc : allButtons) send (juce::MidiMessage::controllerEvent (1, cc, 0));
        restorePalette();
        sendSysEx (push2::setTouchStripConfig (push2::stripPitchBend));
        if (! suspended) sendPushMode (false);
        juce::Thread::sleep (100);
        log ("chiuso " + name);
    }
    if (in != nullptr) in->stop();
    in.reset(); out.reset(); liveOut.reset();
    intro = false; suspended = false;
    if (display != nullptr) display->setResetOnClose (true);
    display.reset();     // libera il display e azzera l'USB: il Push riparte da solo
    sent.clear(); name.clear();
}

void Push2Surface::send (const juce::MidiMessage& m)
{
    if (sendHook) sendHook (m);
    if (out != nullptr) out->sendMessageNow (m);
}

void Push2Surface::sendSysEx (const std::vector<uint8_t>& b)
{
    if (b.size() >= 2) send (juce::MidiMessage::createSysExMessage (b.data() + 1, (int) b.size() - 2));
}

void Push2Surface::excludeFromHost()
{
    // Standalone: le porte del Push non devono arrivare a Visuals come MIDI normale (i pad C1-E1 farebbero
    // tap, primo battito, vai ad A/B e strobo due volte): si tolgono dagli ingressi delle impostazioni audio/MIDI.
   #if defined (JucePlugin_Build_Standalone) && JucePlugin_Build_Standalone
    if (proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone) return;
    auto* holder = juce::StandalonePluginHolder::getInstance();
    if (holder == nullptr) return;
    auto& dm = holder->deviceManager;
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (isPort (d.name, true, false) && dm.isMidiInputDeviceEnabled (d.identifier))
        {
            dm.setMidiInputDeviceEnabled (d.identifier, false);
            log ("standalone: tolto l'ingresso MIDI " + d.name + " (lo usa il pannello Push 2)");
        }
   #endif
}

void Push2Surface::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    if (! (m.isNoteOnOrOff() || m.isSysEx() || m.isController())) return;
    juce::MessageManager::callAsync ([w = juce::WeakReference<Push2Surface> (this), m] { if (auto* s = w.get()) s->handle (m); });
}

void Push2Surface::timerCallback()
{
    if (intro) { tickIntro(); return; }
    if (! suspended && display != nullptr && ++pageTicks >= 6) { pageTicks = 0; updatePage(); }   // 5 volte al secondo
    if (++scanTicks >= 60)                                                                         // ogni 2 secondi
    {
        scanTicks = 0;
        if (out != nullptr)
        {
            bool present = false;
            for (auto& d : juce::MidiOutput::getAvailableDevices()) present = present || d.name == name;
            if (! present) { log ("Push scollegato: " + name); close(); }
        }
        if (out == nullptr || in == nullptr) open();
        else excludeFromHost();
    }
    if (out != nullptr || sendHook) leds (false);
}

//==============================================================================
// Avvio come negli altri programmi MBStudio91 con il Push: onda blu-verde sui pad, logo, "premi un pad"

void Push2Surface::startIntro()
{
    intro = true; paletteSet = false; paletteGot = 0;
    introStart = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    sent.clear();
    for (int cc : allButtons) send (juce::MidiMessage::controllerEvent (1, cc, 0));
    // "Get LED Color Palette Entry": i colori di fabbrica 1-16, da rimettere all'uscita
    for (int i = 1; i <= 16; ++i)
    {
        const uint8_t get[] = { 0x00, 0x21, 0x1D, 0x01, 0x01, 0x04, (uint8_t) i };
        send (juce::MidiMessage::createSysExMessage (get, (int) sizeof (get)));
    }
}

void Push2Surface::parseSysEx (const juce::MidiMessage& m)
{
    const auto* d = m.getSysExData();
    if (m.getSysExDataSize() < 15 || d[0] != 0x00 || d[1] != 0x21 || d[2] != 0x1D || d[5] != 0x04) return;
    const int idx = d[6];
    if (idx < 1 || idx > 16) return;
    auto v = [&] (int k) { return (uint8_t) ((d[k] & 0x7F) | ((d[k + 1] & 0x01) << 7)); };
    paletteBackup[(size_t) idx] = { v (7), v (9), v (11), v (13) };
    paletteGot |= 1u << idx;
}

void Push2Surface::setIntroPalette()
{
    const juce::Colour stops[] = { juce::Colour (0, 10, 50), juce::Colour (0, 70, 210), juce::Colour (40, 150, 255),
                                   juce::Colour (20, 200, 170), juce::Colour (62, 224, 92) };
    for (int i = 1; i <= 16; ++i)
    {
        const float x = (float) (i - 1) / 15.f * 4.f;
        const int k = juce::jmin (3, (int) x);
        const auto c = stops[k].interpolatedWith (stops[k + 1], x - (float) k);
        sendSysEx (push2::setPaletteEntry (i, c.getRed(), c.getGreen(), c.getBlue(), 0));
    }
    sendSysEx (push2::reapplyPalette());
    paletteSet = true;
}

void Push2Surface::writeStandardPalette()
{
    for (int i = 1; i <= 6; ++i)
    {
        const auto& c = paletteRgb[i];
        sendSysEx (push2::setPaletteEntry (i, c.getRed(), c.getGreen(), c.getBlue(), i == dimWhite ? 24 : 0));
    }
    sendSysEx (push2::reapplyPalette());
    paletteSet = true;
    sent.clear();
}

void Push2Surface::restorePalette()
{
    if (! paletteSet) return;
    for (int i = 1; i <= 16; ++i)
        if (paletteGot & (1u << i))
        {
            const auto& b = paletteBackup[(size_t) i];
            sendSysEx (push2::setPaletteEntry (i, b[0], b[1], b[2], b[3]));
        }
    sendSysEx (push2::reapplyPalette());
    paletteSet = false;
}

static int introShade (int row, int col, double t)
{
    const double dist = std::hypot (col - 3.5, row - 3.5);
    const double v = 0.5 + 0.5 * std::sin (t * 3.2 - dist * 1.1);
    return 1 + juce::jlimit (0, 15, (int) std::lround (v * 15.0));
}

void Push2Surface::tickIntro()
{
    const double t = juce::Time::getMillisecondCounterHiRes() / 1000.0 - introStart;
    if (! paletteSet && (paletteGot == 0x1FFFEu || t > 0.4)) setIntroPalette();
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c)
            send (juce::MidiMessage::noteOn (1, push2::padNote (r, c), (juce::uint8) (paletteSet ? introShade (r, c, t) : 125)));
    if (display != nullptr) display->setImage (renderIntro (t));
}

void Push2Surface::endIntro()
{
    intro = false;
    writeStandardPalette();     // al posto dell'onda: blu, verde, bianco tenui, ambra, rosso tenue (i colori di fabbrica tornano all'uscita)
    leds (true);
    pageTicks = 0;
    updatePage();
}

juce::Image Push2Surface::renderIntro (double t) const
{
    juce::Image img (juce::Image::RGB, push2::displayWidth, push2::displayHeight, true);
    juce::Graphics g (img);
    g.fillAll (juce::Colours::black);
    const float cx = push2::displayWidth * 0.5f, cy = push2::displayHeight * 0.45f;
    juce::Random rnd (91);
    const juce::Colour cols[] = { juce::Colours::white, ui::colours::ledBlue, ui::colours::ledGreen, juce::Colour (110, 210, 255), juce::Colour (20, 200, 170) };
    for (int i = 0; i < 70; ++i)
    {
        const float ang = rnd.nextFloat() * juce::MathConstants<float>::twoPi;
        const float speed = 260.f + rnd.nextFloat() * 520.f;
        const float spin = (rnd.nextFloat() - 0.5f) * 9.f;
        const float size0 = 3.f + rnd.nextFloat() * 6.f;
        const float delay = rnd.nextFloat() * 0.45f;
        const auto col = cols[i % 5];
        const float tau = (float) t - delay;
        if (tau < 0) continue;
        const float r = speed * tau * (0.6f + tau);
        const float size = size0 * (1.f + tau * 9.f);
        const float x = cx + std::cos (ang) * r * 1.6f, y = cy + std::sin (ang) * r * 0.55f;
        if (x < -size * 2 || x > push2::displayWidth + size * 2 || y < -size * 2 || y > push2::displayHeight + size * 2) continue;
        juce::Path tri;
        tri.addTriangle (0, -size, size * 0.87f, size * 0.5f, -size * 0.87f, size * 0.5f);
        tri.applyTransform (juce::AffineTransform::rotation (ang + spin * tau).translated (x, y));
        g.setColour (col.withAlpha (juce::jlimit (0.f, 1.f, 1.2f - tau * 0.6f)));
        if (i % 3 == 0) g.strokePath (tri, juce::PathStrokeType (1.5f + tau * 2.f)); else g.fillPath (tri);
    }
    int size = 0;
    if (const char* data = MBStudioUIFonts::getNamedResource ("mbstudio91logo_png", size))
    {
        const auto logo = juce::ImageCache::getFromMemory (data, size);
        const float a = (float) juce::jlimit (0.0, 1.0, (t - 0.35) / 0.9);
        const float ease = 1.f - (1.f - a) * (1.f - a);
        const float w = 440.f * (1.35f - 0.35f * ease), h = w * (float) logo.getHeight() / (float) logo.getWidth();
        g.setOpacity (ease);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logo, juce::Rectangle<float> (cx - w * 0.5f, 50.f - h * 0.5f, w, h));
        g.setOpacity (1.f);
    }
    if (t > 1.0)
    {
        g.setColour (ui::colours::ledGreen.withAlpha ((float) juce::jmin (1.0, (t - 1.0) / 0.5)));
        g.setFont (ui::Fonts::display (20.f));
        g.drawText ("MBSTUDIO91 VISUALS", 0, 102, push2::displayWidth, 22, juce::Justification::centred, false);
    }
    if (t > 1.8)
    {
        const bool still = ui::systemReducesMotion();
        const float blink = still ? 1.f : (float) (0.55 + 0.45 * std::sin ((t - 1.8) * 4.0));
        g.setColour (juce::Colours::white.withAlpha (juce::jlimit (0.f, 1.f, blink * (float) juce::jmin (1.0, (t - 1.8) / 0.4))));
        g.setFont (ui::Fonts::display (24.f));
        g.drawText ("PREMI UN PAD PER CONTINUARE", 0, 130, push2::displayWidth, 26, juce::Justification::centred, false);
    }
    return img;
}

void Push2Surface::suspend()
{
    // tasto User: il Push torna ad Ableton Live, le porte restano aperte; il prossimo User lo riprende
    for (int n = 36; n < 100; ++n) send (juce::MidiMessage::noteOn (1, n, (juce::uint8) 0));
    for (int cc : allButtons) send (juce::MidiMessage::controllerEvent (1, cc, 0));
    restorePalette();
    sendSysEx (push2::setTouchStripConfig (push2::stripPitchBend));
    sendPushMode (false);
    if (display != nullptr) display->setResetOnClose (true);
    display.reset();
    suspended = true; intro = false; sent.clear();
    log ("Push restituito ad Ableton Live (tasto User)");
}

void Push2Surface::resume()
{
    suspended = false;
    sendPushMode (true);
    sendSysEx (push2::setTouchStripConfig (push2::stripModWheel));
    if (display == nullptr && juce::SystemStats::getEnvironmentVariable ("MBV_NO_PUSH_DISPLAY", {}).isEmpty())
        display = std::make_unique<Push2Display>();
    log ("Push ripreso (tasto User)");
    startIntro();
}

//==============================================================================
// Aiuti

int Push2Surface::visibleDeck() const
{
    if (proc.engine.uiXfRunning.load()) return proc.engine.uiXfTarget.load() ? 1 : 0;
    return param (ids::xf) < .5f ? 0 : 1;
}
int Push2Surface::numPresets() const { return juce::jmin (proc.library.size(), maxPresets); }
int Push2Surface::numBanks() const   { return juce::jlimit (1, 4, (numPresets() + presetsPerBank - 1) / presetsPerBank); }

float Push2Surface::param (const juce::String& id) const
{
    if (auto* p = proc.apvts.getRawParameterValue (id)) return p->load();
    return 0.f;
}

void Push2Surface::setParam (const juce::String& id, float v)
{
    if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
}

void Push2Surface::toggleParam (const juce::String& id, const juce::String& label)
{
    const bool on = param (id) < .5f;
    setParam (id, on ? 1.f : 0.f);
    flash (label + (on ? " ON" : " OFF"));
}

void Push2Surface::loadPreset (int deck, int index, bool fade)
{
    if (index < 0 || index >= numPresets()) return;
    if (proc.customCode (deck).isNotEmpty()) proc.setCustomCode (deck, {});
    setParam (ids::deck (deck, ids::preset), (float) index);
    if (fade) proc.engine.goTo (deck);
    flash (ui::upper (proc.library.get (index).name) + (deck ? " SU B" : " SU A") + (fade ? juce::String (", SFUMO") : juce::String()));
}

void Push2Surface::flash (const juce::String& t)
{
    flashText = t;
    flashUntil = juce::Time::getMillisecondCounterHiRes() / 1000.0 + 1.8;
}

juce::String Push2Surface::encoderParam (int i) const
{
    using namespace ids;
    switch (page)
    {
        case 0: case 7: { const char* m[8] = { xf, xfTime, mode, feedback, hue, zoom, kaleido, master }; return m[i]; }
        case 1: case 2:
        {
            const char* d[8] = { preset, p1, p2, speed, reactDeck, rot, spin, spinTempo };
            return deck (page - 1, d[i]);
        }
        case 3: { const char* m[8] = { palette, pixel, kalGrid, strobeRate, hue, kaleido, invert, mirror }; return m[i]; }
        case 6: { const char* m[8] = { clockSrc, bpm, beatOffset, react, quality, xfTime, mode, feedback }; return m[i]; }
        default: return {};
    }
}

juce::String Push2Surface::encoderLabel (int i) const
{
    if (page == 4)
    {
        const auto nodes = proc.fx.get();
        if (i >= (int) nodes.size()) return {};
        return ui::upper (U (fxTypes()[(size_t) fxTypeIndex (nodes[(size_t) i].type)].name));
    }
    if (page == 5)
    {
        static const char* s[3] = { "SCENA", "BATTUTE", "PASSAGGIO" };
        return i < 3 ? juce::String (s[i]) : juce::String();
    }
    const auto id = encoderParam (i);
    if (auto* p = proc.apvts.getParameter (id))
    {
        auto n = p->getName (40);
        if (page == 1 || page == 2) n = n.fromFirstOccurrenceOf (" ", false, false);   // "A Param 1" -> "Param 1"
        return ui::upper (n);
    }
    return {};
}

//==============================================================================
// Ingressi

void Push2Surface::handle (const juce::MidiMessage& m)
{
    if (m.isSysEx()) { parseSysEx (m); return; }
    if (intro)
    {
        // durante l'animazione un pad la chiude e non fa altro; User restituisce subito il Push
        if (m.isNoteOn() && m.getNoteNumber() >= 36 && m.getNoteNumber() < 100) endIntro();
        if (m.isController() && m.getControllerNumber() == 59 && m.getControllerValue() > 0) { intro = false; suspend(); }
        return;
    }
    if (m.isController())
    {
        const int cc = m.getControllerNumber(), v = m.getControllerValue();
        if (cc == 59 && v > 0) { suspended ? resume() : suspend(); return; }
        if (suspended) return;
        if (cc >= push2::trackEncoderCC && cc < push2::trackEncoderCC + 8) encoder (cc - push2::trackEncoderCC, push2::encoderDelta (v));
        else if (cc == push2::tempoEncoderCC) encoder (8, push2::encoderDelta (v));
        else if (cc == push2::swingEncoderCC) encoder (9, push2::encoderDelta (v));
        else if (cc == push2::masterEncoderCC) encoder (10, push2::encoderDelta (v));
        else if (cc == push2::modWheelCC) { proc.engine.stopXf(); setParam (ids::xf, (float) v / 127.f); }   // striscia
        else button (cc, v > 0);
    }
    else if (m.isNoteOnOrOff() && ! suspended)
    {
        if (auto pos = push2::padPosition (m.getNoteNumber())) pad (pos->first, pos->second, m.isNoteOn());
    }
    leds (false);
    updatePage();
}

void Push2Surface::button (int cc, bool down)
{
    // modificatori e tasti tenuti
    if (cc == 49) { shift = down; return; }
    if (cc == 48) { select = down; return; }
    if (cc == 118) { deleteHeld = down; return; }
    if (cc == 61) { setParam (ids::strobe, down ? 1.f : 0.f); return; }                      // Solo: strobo finché è premuto
    if (! down) return;

    auto& sc = proc.scaletta;
    if (cc >= 102 && cc <= 109) { page = cc - 102; return; }
    if (cc >= 36 && cc <= 43)                                                                // colonna a destra
    {
        const int r = 43 - cc;
        if (r < 4) { setParam (ids::strobeRate, (float) r); flash ("STROBO " + ui::upper (strobeNames()[r])); }
        else { setParam (ids::kalGrid, (float) (r - 4)); flash ("CALEIDOSCOPI " + kalGridNames()[r - 4]); }
        return;
    }
    if (cc >= 20 && cc <= 23)
    {
        if (cc - 20 < numBanks()) { bank = cc - 20; flash ("BANCO PRESET " + juce::String (bank + 1)); }
        return;
    }
    auto bpmBy = [this] (float k)
    {
        setParam (ids::clockSrc, 2); setParam (ids::bpm, juce::jlimit (40.f, 240.f, proc.engine.uiBpm.load() * k));
        flash ("BPM " + juce::String (juce::jlimit (40.f, 240.f, proc.engine.uiBpm.load() * k), 1));
    };
    switch (cc)
    {
        // sotto il display
        case 24: case 86: sc.add (sc.capture()); flash ("SCENA " + juce::String ((int) sc.cues.size()) + " CATTURATA"); break;      // CATTURA / Record
        case 25: sc.loop = ! sc.loop; sc.changed(); flash (sc.loop ? "SCALETTA DA CAPO" : "SCALETTA UNA VOLTA"); break;
        case 26: proc.fx.bypass = ! proc.fx.bypass.load(); proc.fx.set (proc.fx.get()); flash (proc.fx.bypass ? "RETE ESCLUSA" : "RETE ATTIVA"); break;
        case 27: { const bool o = proc.projectorOpen(); proc.showProjector (o ? -1 : juce::jmax (0, proc.projectorDisplay())); flash (o ? "PROIETTORE CHIUSO" : "PROIETTORE ACCESO"); break; }
        // trasporto e tempo
        case 85: if (sc.cues.empty()) flash (U ("SCALETTA VUOTA: RECORD CATTURA UNA SCENA")); else { sc.play (! sc.playing()); flash (sc.playing() ? "SCALETTA IN RIPRODUZIONE" : "SCALETTA FERMA"); } break;
        case 29: if (shift) toggleParam (ids::black, "BUIO"); else { sc.play (false); flash ("SCALETTA FERMA"); } break;     // Stop
        case 89: setParam (ids::clockSrc, 1); flash ("BPM DALL'AUDIO"); break;                                               // Automate
        case 3: proc.engine.tap(); break;                                                                                     // Tap Tempo
        case 9: proc.engine.downbeat(); flash ("PRIMO BATTITO"); break;                                                       // Metronome
        case 117: bpmBy (2.f); break;                                                                                         // Double Loop
        case 116: bpmBy (.5f); break;                                                                                         // Quantize
        // effetti del mix
        case 60: toggleParam (ids::black, "BUIO"); break;                                                                     // Mute
        case 35: toggleParam (ids::mirror, "SPECCHIO"); break;                                                                // Convert
        case 57: toggleParam (ids::invert, "INVERTI"); break;                                                                 // Accent
        case 56: toggleParam (ids::strobe, "STROBO"); break;                                                                  // Repeat
        case 58: { const int n = paletteNames().size(); const int p = ((int) param (ids::palette) + (shift ? n - 1 : 1)) % n; setParam (ids::palette, (float) p); flash ("PALETTE " + ui::upper (paletteNames()[p])); break; }   // Scale
        case 90: { const bool cut = param (ids::xfTime) > .05f; setParam (ids::xfTime, cut ? 0.f : 1.f); flash (cut ? "TRANSIZIONE: TAGLIO" : "TRANSIZIONE 1 S"); break; }   // Fixed Length
        case 30: { const int n = qualityNames().size(); const int q = ((int) param (ids::quality) + 1) % n; setParam (ids::quality, (float) q); flash (U ("QUALITÀ ") + ui::upper (qualityNames()[q])); break; }   // Setup
        // deck
        case 88:                                                                                                              // Duplicate
        {
            const int v = visibleDeck(), o = 1 - v;
            for (auto* k : { ids::preset, ids::p1, ids::p2, ids::speed, ids::reactDeck, ids::rot, ids::spin, ids::spinTempo })
                setParam (ids::deck (o, k), param (ids::deck (v, k)));
            if (proc.customCode (v).isNotEmpty()) proc.setCustomCode (o, proc.customCode (v));
            flash (juce::String ("DECK ") + (v ? "B" : "A") + " COPIATO SU " + (o ? "B" : "A"));
            break;
        }
        case 87: loadPreset (1 - visibleDeck(), juce::Random::getSystemRandom().nextInt (numPresets()), true); break;          // New
        case 119: { const int o = 1 - visibleDeck(); proc.engine.goTo (o); flash (juce::String ("TORNO SU ") + (o ? "B" : "A")); break; }   // Undo
        case 62: case 63:                                                                                                     // Page < >
        {
            const int v = visibleDeck(), n = numPresets();
            const int i = ((int) param (ids::deck (v, ids::preset)) + (cc == 63 ? 1 : -1) + n) % juce::jmax (1, n);
            loadPreset (v, i, false);
            break;
        }
        case 55: bank = (bank + 1) % numBanks(); flash ("BANCO PRESET " + juce::String (bank + 1)); break;                    // Octave Up
        case 54: bank = (bank + numBanks() - 1) % numBanks(); flash ("BANCO PRESET " + juce::String (bank + 1)); break;      // Octave Down
        // rete e scaletta
        case 52:                                                                                                              // Add Device
        {
            const auto nodes = proc.fx.get();
            for (auto& t : fxTypes())
            {
                bool used = false; for (auto& n : nodes) used = used || n.type == t.id;
                if (! used) { if (proc.fx.add (t.id)) flash ("NODO " + ui::upper (U (t.name)) + " AGGIUNTO"); else flash ("RETE PIENA"); return; }
            }
            flash ("TUTTI I NODI SONO GIÀ NELLA RETE");
            break;
        }
        case 53: if (sc.next()) flash ("SCENA " + juce::String (sc.current() + 1)); break;                                    // Add Track
        case 46: case 47:                                                                                                     // Su / Giù
        {
            if (sc.cues.empty()) break;
            sceneSel = juce::jlimit (0, (int) sc.cues.size() - 1, sceneSel + (cc == 47 ? 1 : -1));
            if (! shift) sc.go (sceneSel);
            flash ("SCENA " + juce::String (sceneSel + 1) + ": " + ui::upper (sc.cues[(size_t) sceneSel].name));
            break;
        }
        case 44: page = (page + numPages - 1) % numPages; break;                                                              // Left
        case 45: page = (page + 1) % numPages; break;                                                                         // Right
        case 31: page = page == 1 ? 2 : 1; break;                                                                             // Layout
        // tasti con il nome di una pagina
        case 112: page = 0; break;                                   // Mix
        case 110: page = 4; break;                                   // Device: RETE
        case 113: page = 5; break;                                   // Clip: SCALETTA
        case 111: page = 1 + visibleDeck(); break;                   // Browse: il deck che si vede
        case 28: page = 3; break;                                    // Master: COLORE
        case 50: page = 6; break;                                    // Note: TEMPO
        case 51: page = 7; break;                                    // Session: AIUTO
        default: break;
    }
}

void Push2Surface::pad (int row, int col, bool down)
{
    if (row == 7 && col == 2) { setParam (ids::strobe, down ? 1.f : 0.f); return; }          // STROBO finché è premuto
    if (! down) return;
    auto& sc = proc.scaletta;
    if (row < 4)                                                                                // preset
    {
        const int i = bank * presetsPerBank + row * 8 + col;
        if (i >= numPresets()) return;
        if (shift) loadPreset (visibleDeck(), i, false);
        else if (page == 1 || page == 2) loadPreset (page - 1, i, false);
        else loadPreset (1 - visibleDeck(), i, true);
        return;
    }
    if (row == 4)                                                                               // palette
    {
        const int p = shift ? 8 + col : col;
        if (p < paletteNames().size()) { setParam (ids::palette, (float) p); flash ("PALETTE " + ui::upper (paletteNames()[p])); }
        return;
    }
    if (row == 5)                                                                               // rete
    {
        auto nodes = proc.fx.get();
        if (col < (int) nodes.size())
        {
            const auto nm = ui::upper (U (fxTypes()[(size_t) fxTypeIndex (nodes[(size_t) col].type)].name));
            if (deleteHeld) { proc.fx.remove (col); flash ("TOLTO " + nm); }
            else { auto n = nodes[(size_t) col]; n.on = ! n.on; proc.fx.update (col, n); proc.fx.bypass = false; flash (nm + (n.on ? " ON" : " OFF")); }
        }
        else if (col == (int) nodes.size())
        {
            const int t = juce::jmin ((int) fxTypes().size() - 1, shift ? col + 8 : col);
            if (proc.fx.add (fxTypes()[(size_t) t].id)) { proc.fx.bypass = false; flash ("NODO " + ui::upper (U (fxTypes()[(size_t) t].name)) + " AGGIUNTO"); }
        }
        return;
    }
    if (row == 6)                                                                               // scaletta
    {
        const int i = (sceneSel / 8) * 8 + col;
        if (i < (int) sc.cues.size())
        {
            if (deleteHeld) { sc.removeAt (i); flash ("SCENA " + juce::String (i + 1) + " CANCELLATA"); }
            else { sceneSel = i; sc.go (i); flash ("SCENA " + juce::String (i + 1) + ": " + ui::upper (sc.cues[(size_t) i].name)); }
        }
        else if (i == (int) sc.cues.size()) { sc.add (sc.capture()); sceneSel = i; flash ("SCENA " + juce::String (i + 1) + " CATTURATA"); }
        return;
    }
    switch (col)                                                                                // riga in basso
    {
        case 0: proc.engine.goTo (0); break;
        case 1: proc.engine.goTo (1); break;
        case 3: toggleParam (ids::black, "BUIO"); break;
        case 4: toggleParam (ids::invert, "INVERTI"); break;
        case 5: toggleParam (ids::mirror, "SPECCHIO"); break;
        case 6: proc.engine.tap(); break;
        case 7: proc.engine.downbeat(); flash ("PRIMO BATTITO"); break;
        default: break;
    }
}

void Push2Surface::encoder (int index, int delta)
{
    if (delta == 0) return;
    const bool fine = select || shift;
    if (page == 4 && index < 8)                                                                  // RETE: quantità (Shift: parametro)
    {
        auto nodes = proc.fx.get();
        if (index >= (int) nodes.size()) return;
        auto n = nodes[(size_t) index];
        float& v = shift ? n.p : n.amt;
        v = juce::jlimit (0.f, 1.f, v + (float) delta / (select ? 1000.f : 200.f));
        proc.fx.update (index, n);
        return;
    }
    if (page == 5 && index < 3)                                                                  // SCALETTA
    {
        auto& sc = proc.scaletta;
        if (sc.cues.empty()) return;
        auto& acc = encAccum[(size_t) index]; acc += delta;
        const int steps = (int) (acc / 6.0); if (steps == 0) return; acc -= steps * 6.0;
        sceneSel = juce::jlimit (0, (int) sc.cues.size() - 1, sceneSel);
        auto& c = sc.cues[(size_t) sceneSel];
        if (index == 0) sceneSel = juce::jlimit (0, (int) sc.cues.size() - 1, sceneSel + steps);
        else if (index == 1) { const auto& b = Scaletta::barChoices(); c.bars = b[juce::jlimit (0, b.size() - 1, b.indexOf (c.bars) + steps)]; }
        else { const auto& t = Scaletta::transIds(); c.trans = t[juce::jlimit (0, t.size() - 1, t.indexOf (c.trans) + steps)]; }
        sc.changed();
        return;
    }
    juce::String id;
    if (index == 8) { id = ids::bpm; if ((int) param (ids::clockSrc) != 2) setParam (ids::clockSrc, 2); }
    else if (index == 9) { id = ids::xf; proc.engine.stopXf(); }
    else if (index == 10) id = ids::master;
    else id = encoderParam (index);
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (id));
    if (p == nullptr) return;
    const auto& r = p->getNormalisableRange();
    const bool isPreset = id.endsWith (ids::preset);
    const bool stepped = isPreset || dynamic_cast<juce::AudioParameterChoice*> (p) != nullptr || dynamic_cast<juce::AudioParameterBool*> (p) != nullptr
                         || r.interval >= 1.f;
    auto& acc = encAccum[(size_t) juce::jlimit (0, 11, index)];
    if (stepped && id != ids::hue && id != ids::rot && id != ids::bpm)
    {
        // un passo ogni 3 scatti (ogni 6 se piano): i rotativi del Push mandano molti scatti per giro
        acc += delta;
        const double per = fine ? 6.0 : 3.0;
        const int steps = (int) (acc / per);
        if (steps == 0) return;
        acc -= steps * per;
        float v = p->convertFrom0to1 (p->getValue()) + (float) steps * juce::jmax (1.f, r.interval);
        v = juce::jlimit (r.start, isPreset ? (float) (numPresets() - 1) : r.end, v);
        if (isPreset) { const int d = id.startsWith ("a") ? 0 : 1; if (proc.customCode (d).isNotEmpty()) proc.setCustomCode (d, {}); }
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    }
    else
    {
        // continui: un giro intero (circa 210 scatti) copre tutta la corsa; piano = un quinto; BPM a decimi
        const float span = r.end - r.start;
        const float d = id == ids::bpm ? (float) delta * (fine ? .1f : .5f) : (float) delta * span / (fine ? 1000.f : 200.f);
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (r.start, r.end, p->convertFrom0to1 (p->getValue()) + d)));
    }
}

//==============================================================================
// Luci: tutti i 64 pad e i 65 tasti con una funzione; pieni quando attivi

void Push2Surface::leds (bool force)
{
    if (suspended || intro) return;
    if (! force && --fullRefresh <= 0) { fullRefresh = 150; force = true; }      // ogni 5 s tutto da capo
    const bool blinkOn = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
    const bool onBeat = proc.engine.uiPhase.load() < .2f, onBar = proc.engine.uiBar.load() < .06f;
    auto dim = [this] (int c) { return paletteSet ? c : greyDark; };
    auto set = [this, force] (int key, int value)
    {
        auto it = sent.find (key);
        if (! force && it != sent.end() && it->second == value) return;
        sent[key] = value;
        if (key >= 1000) send (juce::MidiMessage::controllerEvent (1, key - 1000, value));
        else send (juce::MidiMessage::noteOn (1, key, (juce::uint8) value));
    };
    const int vis = visibleDeck();
    const int presetVis = (int) param (ids::deck (vis, ids::preset)), presetOther = (int) param (ids::deck (1 - vis, ids::preset));
    const auto nodes = proc.fx.get();
    auto& sc = proc.scaletta;
    const int pal = (int) param (ids::palette);

    for (int row = 0; row < 8; ++row)
        for (int col = 0; col < 8; ++col)
        {
            int v = black;
            if (row < 4)
            {
                const int i = bank * presetsPerBank + row * 8 + col;
                if (i < numPresets()) v = i == presetVis ? green : i == presetOther ? blue : dim (dimWhite);
            }
            else if (row == 4) { const int p = shift ? 8 + col : col; v = p >= paletteNames().size() ? black : p == pal ? white : dim (dimAmber); }
            else if (row == 5)
            {
                if (col < (int) nodes.size()) v = nodes[(size_t) col].on && ! proc.fx.bypass.load() ? green : dim (dimGreen);
                else if (col == (int) nodes.size()) v = deleteHeld ? black : dim (dimBlue);
            }
            else if (row == 6)
            {
                const int i = (sceneSel / 8) * 8 + col;
                if (i < (int) sc.cues.size()) v = deleteHeld ? (blinkOn ? red : dim (dimRed)) : i == sc.current() ? (sc.playing() ? green : white) : dim (dimBlue);
                else if (i == (int) sc.cues.size()) v = dim (dimRed);
            }
            else
            {
                switch (col)
                {
                    case 0: v = vis == 0 ? blue : dim (dimBlue); break;
                    case 1: v = vis == 1 ? green : dim (dimGreen); break;
                    case 2: v = param (ids::strobe) > .5f ? red : dim (dimRed); break;
                    case 3: v = param (ids::black) > .5f ? red : dim (dimRed); break;
                    case 4: v = param (ids::invert) > .5f ? white : dim (dimWhite); break;
                    case 5: v = param (ids::mirror) > .5f ? white : dim (dimWhite); break;
                    case 6: v = onBeat ? amber : dim (dimAmber); break;
                    case 7: v = onBar ? amber : dim (dimAmber); break;
                    default: break;
                }
            }
            set (push2::padNote (row, col), v);
        }

    // colonna a destra: strobo e caleidoscopi
    const int sr = (int) param (ids::strobeRate), kg = (int) param (ids::kalGrid);
    for (int r = 0; r < 8; ++r) set (1000 + 43 - r, r < 4 ? (r == sr ? red : dim (dimRed)) : (r - 4 == kg ? blue : dim (dimBlue)));
    // sotto il display
    for (int b = 0; b < 4; ++b) set (1020 + b, b >= numBanks() ? black : b == bank ? green : dim (dimWhite));
    set (1024, dim (dimRed));
    set (1025, sc.loop ? blue : dim (dimBlue));
    set (1026, proc.fx.bypass.load() ? red : dim (dimGreen));
    set (1027, proc.projectorOpen() ? green : dim (dimWhite));
    // pagine sopra il display
    for (int i = 0; i < 8; ++i) set (1102 + i, i == page ? white : dim (dimWhite));
    // tasti a colori
    set (1085, sc.playing() ? green : dim (dimGreen));
    set (1086, dim (dimRed));
    set (1029, dim (dimRed));
    set (1089, (int) param (ids::clockSrc) == 1 ? white : dim (dimWhite));
    set (1060, param (ids::black) > .5f ? red : dim (dimWhite));
    set (1061, param (ids::strobe) > .5f ? red : dim (dimWhite));
    // tasti bianchi: tenui, pieni quando la loro funzione è attiva
    auto w = [&] (int cc, bool on) { set (1000 + cc, on ? wOn : wDim); };
    w (3, onBeat); w (9, onBar); w (88, false); w (87, false); w (90, param (ids::xfTime) < .05f);
    w (117, false); w (116, false); w (119, false); w (35, param (ids::mirror) > .5f); w (118, deleteHeld);
    w (57, param (ids::invert) > .5f); w (58, false); w (56, param (ids::strobe) > .5f);
    w (31, page == 1 || page == 2); w (30, false); w (55, false); w (54, false);
    w (46, false); w (47, false); w (44, false); w (45, false); w (62, false); w (63, false);
    w (52, false); w (53, sc.playing()); w (49, shift); w (48, select); w (59, false);
    w (112, page == 0); w (110, page == 4); w (113, page == 5); w (111, page == 1 || page == 2); w (28, page == 3); w (50, page == 6); w (51, page == 7);
}

//==============================================================================
// Display

void Push2Surface::updatePage()
{
    if (display != nullptr && ! intro && ! suspended) display->setImage (renderPage());
}

juce::Image Push2Surface::renderPage() const
{
    juce::Image img (juce::Image::RGB, push2::displayWidth, push2::displayHeight, true);
    juce::Graphics g (img);
    g.fillAll (ui::colours::recess);
    const int colW = push2::displayWidth / 8;
    auto chip = [&] (juce::Rectangle<int> r, const juce::String& t, bool lit, juce::Colour litCol, float fh)
    {
        if (lit) { g.setColour (litCol); g.fillRect (r); g.setColour (ui::colours::chipText); }
        else { g.setColour (ui::colours::recessEdge); g.drawRect (r); g.setColour (ui::colours::print); }
        g.setFont (ui::Fonts::bold (fh));
        g.drawFittedText (t, r.reduced (3, 0), juce::Justification::centred, 1, 0.7f);
    };
    // in alto: le pagine
    for (int i = 0; i < 8; ++i) chip ({ i * colW + 4, 2, colW - 8, 18 }, pageNames[i], i == page, ui::colours::chip, 14.f);

    // riga di stato: deck A, BPM, deck B, crossfader
    const int vis = visibleDeck();
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    auto deckName = [this] (int d)
    {
        if (proc.customCode (d).isNotEmpty()) return juce::String ("SHADER MODIFICATO");
        return ui::upper (proc.library.get ((int) param (ids::deck (d, ids::preset))).name);
    };
    if (now < flashUntil && flashText.isNotEmpty())
    {
        g.setColour (ui::colours::ledGreen); g.setFont (ui::Fonts::display (26.f));
        g.drawFittedText (flashText, 10, 24, 760, 30, juce::Justification::centredLeft, 1, 0.7f);
    }
    else
    {
        g.setFont (ui::Fonts::display (22.f));
        g.setColour (vis == 0 ? ui::colours::ledBlue : ui::colours::printDim);
        g.drawFittedText ("A  " + deckName (0), 10, 24, 370, 24, juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (vis == 1 ? ui::colours::ledGreen : ui::colours::printDim);
        g.drawFittedText (deckName (1) + "  B", 400, 24, 370, 24, juce::Justification::centredRight, 1, 0.7f);
        // crossfader
        const juce::Rectangle<float> xfBar (10.f, 50.f, 760.f, 4.f);
        g.setColour (ui::colours::ledOff); g.fillRect (xfBar);
        const float x = xfBar.getX() + xfBar.getWidth() * juce::jlimit (0.f, 1.f, param (ids::xf));
        g.setColour (ui::colours::print); g.fillRect (x - 3.f, 47.f, 6.f, 10.f);
    }
    static const char* src[] = { "HOST", "AUDIO", "INT", "TAP" };
    g.setColour (proc.scaletta.playing() ? ui::colours::ledGreen : ui::colours::print);
    g.setFont (ui::Fonts::thin (34.f));
    g.drawText (juce::String (proc.engine.uiBpm.load(), 1), 780, 22, 130, 34, juce::Justification::centredRight, false);
    g.setColour (ui::colours::printDim); g.setFont (ui::Fonts::label (13.f));
    g.drawText (src[juce::jlimit (0, 3, proc.engine.uiSource.load())], 914, 36, 44, 16, juce::Justification::centredLeft, false);
    g.setColour (ui::colours::recessEdge);
    g.drawHorizontalLine (60, 8.f, (float) push2::displayWidth - 8.f);

    if (page == 7)
    {
        static const char* lines[] = {
            "PAD RIGHE 1-4: PRESET DEL BANCO (VERDE IL DECK CHE SI VEDE, BLU L'ALTRO)   RIGA 5: PALETTE   RIGA 6: RETE   RIGA 7: SCALETTA",
            "RIGA 8: VAI A, VAI B, STROBO, BUIO, INVERTI, SPECCHIO, TAP, PRIMO BATTITO   SHIFT + PAD PRESET: SUBITO SUL DECK CHE SI VEDE",
            "SOTTO IL DISPLAY: BANCHI 1-4, CATTURA, DA CAPO, RETE OFF, PROIETTORE   COLONNA A DESTRA: STROBO E CALEIDOSCOPI",
            "PLAY SCALETTA   RECORD CATTURA   STOP FERMA (SHIFT: BUIO)   PAGE < > PRESET   OCTAVE BANCO   SU/GIÙ SCENA   DELETE + PAD CANCELLA",
            "TEMPO: BPM   SWING E STRISCIA: CROSSFADER   MASTER: MASTER   SHIFT O SELECT + ROTATIVO: PIANO   USER: PUSH AD ABLETON LIVE" };
        g.setColour (ui::colours::print); g.setFont (ui::Fonts::label (14.f));
        for (int k = 0; k < 5; ++k) g.drawFittedText (U (lines[k]), 12, 64 + k * 14, 936, 14, juce::Justification::centredLeft, 1, 0.6f);
    }
    else
    {
        auto nodes = proc.fx.get();
        const auto& sc = proc.scaletta;
        for (int i = 0; i < 8; ++i)
        {
            const auto label = encoderLabel (i);
            if (label.isEmpty()) continue;
            juce::String value; float frac = 0;
            if (page == 4)
            {
                const auto& n = nodes[(size_t) i];
                value = juce::String (juce::roundToInt (n.amt * 100)) + "%" + (n.on ? "" : " OFF");
                frac = n.amt;
            }
            else if (page == 5)
            {
                if (sc.cues.empty()) { value = "-"; }
                else
                {
                    const int s = juce::jlimit (0, (int) sc.cues.size() - 1, sceneSel);
                    const auto& c = sc.cues[(size_t) s];
                    value = i == 0 ? juce::String (s + 1) + " " + ui::upper (c.name) : i == 1 ? juce::String (c.bars)
                                   : ui::upper (Scaletta::transNames()[juce::jmax (0, Scaletta::transIds().indexOf (c.trans))]);
                    frac = i == 0 ? (float) (s + 1) / (float) sc.cues.size() : i == 1 ? (float) (Scaletta::barChoices().indexOf (c.bars) + 1) / 7.f
                                  : (float) (Scaletta::transIds().indexOf (c.trans) + 1) / 5.f;
                }
            }
            else if (auto* p = proc.apvts.getParameter (encoderParam (i)))
            {
                const bool isPreset = encoderParam (i).endsWith (ids::preset);
                value = isPreset ? ui::upper (proc.library.get ((int) param (encoderParam (i))).name) : valueText (*p);
                frac = isPreset ? (param (encoderParam (i)) + 1.f) / (float) juce::jmax (1, numPresets()) : p->getValue();
            }
            const int x = i * colW;
            g.setColour (ui::colours::printDim); g.setFont (ui::Fonts::label (13.f));
            g.drawText (label, x + 4, 64, colW - 8, 14, juce::Justification::centred, true);
            g.setColour (ui::colours::print); g.setFont (ui::Fonts::bold (16.f));
            g.drawFittedText (value, x + 4, 79, colW - 8, 20, juce::Justification::centred, 1, 0.6f);
            const juce::Rectangle<float> bar ((float) x + 12.f, 102.f, (float) colW - 24.f, 4.f);
            g.setColour (ui::colours::ledOff); g.fillRect (bar);
            g.setColour (page == 2 ? ui::colours::ledGreen : ui::colours::ledBlue);
            g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.f, 1.f, frac)));
        }
        juce::String info;
        if (page == 4) info = nodes.empty() ? U ("RETE VUOTA: ADD DEVICE O IL PRIMO PAD DELLA RIGA 6 AGGIUNGONO UN NODO") : U ("ROTATIVI: QUANTITÀ   SHIFT + ROTATIVO: PARAMETRO   RIGA 6: ACCESO/SPENTO");
        if (page == 5) info = ui::upper (sc.status()).replace (" - ", "   ");
        if (page == 1 || page == 2) info = U ("PAD RIGHE 1-4: PRESET SU QUESTO DECK, SENZA SFUMARE");
        if (info.isNotEmpty())
        {
            g.setColour (ui::colours::printDim); g.setFont (ui::Fonts::label (12.f));
            g.drawText (info, 10, 112, 940, 14, juce::Justification::centredLeft, true);
        }
    }

    // in basso: i tasti sotto il display
    for (int i = 0; i < 8; ++i)
    {
        bool lit = false; auto col = ui::colours::ledGreen;
        if (i < 4) { if (i >= numBanks()) continue; lit = i == bank; }
        else if (i == 5) { lit = proc.scaletta.loop; col = ui::colours::ledBlue; }
        else if (i == 6) { lit = proc.fx.bypass.load(); col = ui::colours::ledRed; }
        else if (i == 7) lit = proc.projectorOpen();
        chip ({ i * colW + 4, 138, colW - 8, 20 }, lowerNames[i], lit, col, 15.f);
    }
    return img;
}
