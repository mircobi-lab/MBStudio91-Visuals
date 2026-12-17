#include "PluginEditor.h"
#include "StageComponent.h"
#include "ShaderEditorWindow.h"
#include "LightsWindow.h"
#include "LiveWindows.h"

#include "MBStudioAccess.h"
#include "MBStudioLookAndFeel.h"
using namespace mbv;

namespace
{
    namespace ui = mbstudio::ui;
    namespace C = mbstudio::ui::colours;
    // riferimenti e non copie: i colori del kit si inizializzano a runtime e una copia fatta prima
    // (l'ordine tra file diversi cambia sul Mac) restava trasparente, e le etichette sparivano
    const juce::Colour &kBg = C::chassisBottom, &kPanel = C::key, &kLine = C::engrave, &kText = C::print, &kDim = C::printDim,
                       &kCyan = C::ledBlue, &kAmber = C::print, &kPink = C::ledGreen;
    // Antonio è stretto: a parità di corpo serve un po' più di altezza; Bebas Neue per titoli e numeri
    juce::Font uiFont (float h, bool bold = false) { return bold ? ui::Fonts::display (h * 1.3f) : ui::Fonts::label (h * 1.3f); }
}

//==============================================================================
void MBVisualsEditor::Meter::paint (juce::Graphics& g)
{
    // barra di LED a segmenti, come gli indicatori di un mixer hardware
    const auto r = getLocalBounds().toFloat();
    const int n = juce::jmax (6, (int) (r.getWidth() / 6.f));
    const float gap = 2.f, sw = (r.getWidth() - gap * (float) (n - 1)) / (float) n, lv = juce::jlimit (0.f, 1.f, v);
    for (int i = 0; i < n; ++i)
    {
        const float t = (float) (i + 1) / (float) n;
        const juce::Colour col = i == n - 1 ? C::ledRed : t > .75f ? C::ledAmber : c;
        const juce::Rectangle<float> seg (r.getX() + (float) i * (sw + gap), r.getY(), sw, r.getHeight());
        const bool on = lv >= t - .5f / (float) n;
        g.setColour (on ? col : C::ledOff); g.fillRoundedRectangle (seg, 1.f);
        if (on) { g.setColour (juce::Colours::white.withAlpha (.25f)); g.fillRect (seg.withHeight (1.f).translated (0, 1.f).reduced (1.f, 0)); }
    }
}
void MBVisualsEditor::Dot::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    ui::paintLed (g, r.getCentre(), juce::jmin (r.getWidth(), r.getHeight()) * .24f, C::ledRed, v);
}

//==============================================================================
MBVisualsEditor::MBVisualsEditor (MBVisualsProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&lnf);
    setResizable (true, true);
    setResizeLimits (1260, 680, 3840, 2400);
    setSize (1280, 820);
    setWantsKeyboardFocus (true);

    auto label = [this] (juce::Label& l, const juce::String& t, float size, juce::Colour c, juce::Justification j = juce::Justification::centredLeft)
    {   // etichette piccole: maiuscolo bianco, come stampate sul pannello
        const bool printed = size <= 11.f && &l != &bpmInfo && &l != &fpsLabel;
        l.setText (printed ? mbstudio::ui::upper (t) : t, juce::dontSendNotification); l.setFont (uiFont (size, size > 13));
        l.setColour (juce::Label::textColourId, printed && c == kDim ? kText : c); l.setJustificationType (j); addAndMakeVisible (l); };

    label (title, "", 16.f, kText); title.setInterceptsMouseClicks (false, false);
    label (bpmLabel, "120.0", 22.f, kText, juce::Justification::centred); bpmLabel.setFont (ui::Fonts::thin (34.f));
    label (srcLabel, "INT", 11.f, kDim, juce::Justification::centred);
    label (fpsLabel, "", 11.f, kDim, juce::Justification::centredRight);
    label (bpmInfo, "", 10.f, kDim);
    bpmSlider.setSliderStyle (juce::Slider::LinearHorizontal); bpmSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    bpmSlider.setTooltip ("BPM manuale (clock Interno). Doppio clic: 120");
    bpmSlider.setDoubleClickReturnValue (true, 120.0);
    bpmAtt = mbstudio::ui::attach<Apvts::SliderAttachment> (proc.apvts, ids::bpm, bpmSlider); addAndMakeVisible (bpmSlider);
    makeCombo (clockBox, clockAtt, ids::clockSrc, clockNames());
    clockBox.setTooltip ("Host: BPM e posizione dalla DAW. Audio: rilevati dalla musica. Interno: BPM manuale, Tap (spazio) e primo battito (.)");
    tapBtn.setTooltip ("Tap tempo (Spazio): batti sul tempo almeno due volte"); tapBtn.onClick = [this] { proc.engine.tap(); };
    downBtn.setTooltip ("Primo battito della battuta (tasto .)"); downBtn.onClick = [this] { proc.engine.downbeat(); };
    addAndMakeVisible (tapBtn); addAndMakeVisible (downBtn);

    const juce::Colour mc[4] = { C::ledGreen, C::ledGreen, C::ledGreen, C::ledGreen }; const char* mn[4] = { "LIV", "BASSI", "MEDI", "ALTI" };
    Meter* ms[4] = { &mLevel, &mBass, &mMid, &mHigh };
    for (int i = 0; i < 4; ++i) { ms[i]->c = mc[i]; addAndMakeVisible (*ms[i]); label (mLabels[i], mn[i], 10.f, kDim); }
    addAndMakeVisible (onsetDot);

    displayBox.setTooltip ("Schermo su cui aprire il proiettore"); addAndMakeVisible (displayBox); refreshDisplays();
    projBtn.setTooltip ("Apre/chiude l'uscita a schermo intero sullo schermo scelto (F, o doppio clic sull'immagine). Esc per chiudere");
    projBtn.onClick = [this] { proc.showProjector (proc.projectorOpen() ? -1 : juce::jmax (0, displayBox.getSelectedId() - 1)); };
    addAndMakeVisible (projBtn);
    projBtn.getProperties().set ("led", true); learnBtn.getProperties().set ("led", true); learnBtn.getProperties().set ("ledColour", C::ledAmber.toString());
    lightsBtn.setTooltip ("Uscita luci: LED wall, barre, fari e strobo via Art-Net / sACN, OSC per QLC+");
    lightsBtn.onClick = [this] { showLights(); };
    addAndMakeVisible (lightsBtn);
    fxBtn.setTooltip ("Rete effetti: nodi in catena dopo il mix (eco, bagliore, glitch, pixel...)"); fxBtn.onClick = [this] { showFx(); };
    scoreBtn.setTooltip ("Scaletta: scene che cambiano da sole a tempo di battuta"); scoreBtn.onClick = [this] { showScore(); };
    cmdBtn.setTooltip (juce::String::fromUTF8 ("Barra comandi: scrivi cosa fare (Ctrl/Cmd+K oppure /)")); cmdBtn.onClick = [this] { showCommands(); };
    addAndMakeVisible (fxBtn); addAndMakeVisible (scoreBtn); addAndMakeVisible (cmdBtn);
    resBox.addItemList ({ "Deck 960x540", "Deck 1280x720", "Deck 1920x1080" }, 1);
    resBox.setSelectedId (proc.outW >= 1900 ? 3 : proc.outW >= 1200 ? 2 : 1, juce::dontSendNotification);
    resBox.setTooltip (juce::String::fromUTF8 ("Risoluzione interna dei deck (la Qualità automatica la riduce quando serve). L'uscita è sempre alla risoluzione dello schermo"));
    resBox.onChange = [this] { const int w[] = { 960, 1280, 1920 }, h[] = { 540, 720, 1080 }; const int i = juce::jlimit (0, 2, resBox.getSelectedId() - 1); proc.outW = w[i]; proc.outH = h[i]; proc.renderer.setOutputSize (w[i], h[i]); };
    addAndMakeVisible (resBox);
    learnBtn.setTooltip ("MIDI Learn: clic destro su un cursore o menu, scegli 'Assegna', poi muovi un controllo MIDI (CC). Clic qui per annullare. Note fisse: C1 tap, C#1 primo battito, D1/D#1 vai ad A/B, E1 strobo");
    learnBtn.onClick = [this] { proc.cancelMidiLearn(); };
    addAndMakeVisible (learnBtn);
    midiBtn.setTooltip ("Mostra le assegnazioni MIDI");
    midiBtn.onClick = [this]
    {
        juce::PopupMenu m; m.addSectionHeader ("Assegnazioni MIDI");
        for (auto line : juce::StringArray::fromLines (proc.midiMapDescription())) if (line.isNotEmpty()) m.addItem (line, false, false, nullptr);
        m.addSeparator(); m.addItem (1, "Cancella tutte");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (midiBtn), [this] (int r) { if (r == 1) proc.clearMidiMap(); });
    };
    addAndMakeVisible (midiBtn);
    helpBtn.setTooltip (juce::String::fromUTF8 ("Tasti: Spazio tap - . primo battito - Z/X/C crossfader A/metà/B - A/B transizione - F proiettore - S strobo (tieni premuto) - N buio - I inverti - P palette (Shift+P indietro) - 1-9 preset deck A, Shift+1-9 deck B - Ctrl/Cmd+K o / barra comandi - doppio clic su un cursore: valore predefinito"));
    addAndMakeVisible (helpBtn);

    // palco
    addAndMakeVisible (stageHolder);
    stageAway.setText ("Uscita sul proiettore (Esc o doppio clic per tornare qui)", juce::dontSendNotification);
    stageAway.setJustificationType (juce::Justification::centred); stageAway.setColour (juce::Label::textColourId, kDim);
    stageHolder.addChildComponent (stageAway);

    // deck
    setupDeck (0); setupDeck (1);

    // mix
    label (mixTitle, "", 12.f, kAmber);
    xf.setSliderStyle (juce::Slider::LinearHorizontal); xf.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    xf.setColour (juce::Slider::trackColourId, kAmber); xf.setTooltip ("Crossfader A <-> B. I pulsanti A e B fanno la transizione nel tempo impostato");
    xf.onDragStart = [this] { proc.engine.stopXf(); };
    xfAtt = mbstudio::ui::attach<Apvts::SliderAttachment> (proc.apvts, ids::xf, xf); addAndMakeVisible (xf);
    goA.onClick = [this] { proc.engine.goTo (0); }; goB.onClick = [this] { proc.engine.goTo (1); };
    for (auto* b : { &goA, &goB }) { b->getProperties().set ("led", true); b->getProperties().set ("ledColour", C::ledBlue.toString()); }
    addAndMakeVisible (goA); addAndMakeVisible (goB);
    makeKnob (xfTime, ids::xfTime, "Transizione", [] (double v) { return juce::String (v, 1) + " s"; });
    makeKnob (feedback, ids::feedback, "Scia");
    makeKnob (hue, ids::hue, "Tinta", [] (double v) { return juce::String ((int) v) + juce::String::fromUTF8 ("°"); });
    makeKnob (zoom, ids::zoom, "Zoom sul beat");
    makeKnob (kaleido, ids::kaleido, "Caleido", [] (double v) { return v < 1.5 ? juce::String ("off") : juce::String ((int) v); });
    makeKnob (master, ids::master, "Master");
    makeKnob (pixel, ids::pixel, "Pixel", [] (double v) { return v < 1.5 ? juce::String ("pieno") : juce::String ((int) v) + "x"; });
    makeKnob (reactG, ids::react, juce::String::fromUTF8 ("Reattività"));
    makeKnob (beatOffset, ids::beatOffset, "Anticipo", [] (double v) { return juce::String ((int) v) + " ms"; });
    makeCombo (modeBox, modeAtt, ids::mode, modeNames()); label (modeL, "Fusione", 10.f, kDim);
    makeCombo (palBox, palAtt, ids::palette, paletteNames()); label (palL, "Palette (P)", 10.f, kDim);
    makeCombo (strobeBox, strobeAtt, ids::strobeRate, strobeNames()); strobeBox.setTooltip (juce::String::fromUTF8 ("Oltre 3 lampi al secondo lo strobo può scatenare crisi in chi soffre di epilessia fotosensibile")); label (strobeL, "Strobo", 10.f, kDim);
    makeCombo (qualBox, qualAtt, ids::quality, qualityNames()); label (qualL, juce::String::fromUTF8 ("Qualità"), 10.f, kDim);
    makeCombo (kalGridBox, kalGridAtt, ids::kalGrid, kalGridNames()); label (kalGridL, "Caleidoscopi", 10.f, kDim);
    kalGridBox.setTooltip ("Quanti caleidoscopi affiancati: 1, 2 (2x1), 4 (2x2), 8 (4x2), celle vicine specchiate. Gli spicchi si scelgono con Caleido");
    qualBox.setTooltip (juce::String::fromUTF8 ("Auto: la risoluzione dei deck scende da sola se gli fps calano, e risale quando può"));
    label (colL, "Colori: Pantone 1-2-3 e Monocolore", 10.f, kDim);
    for (int i = 0; i < 4; ++i)
    {
        colBtn[i].setButtonText (i < 3 ? juce::String (i + 1) : "Mono");
        colBtn[i].setTooltip (i < 3 ? "Colore " + juce::String (i + 1) + " della palette Pantone (scuro / medio / chiaro)" : "Colore della palette Monocolore");
        colBtn[i].onClick = [this, i] { pickColour (i); };
        addAndMakeVisible (colBtn[i]);
    }
    makeToggle (strobeBtn, strobeBAtt, ids::strobe, "Strobo"); strobeBtn.setTooltip (juce::String::fromUTF8 ("Tieni premuto S. Lampi rapidi: possono essere pericolosi per chi soffre di epilessia fotosensibile"));
    makeToggle (invertBtn, invertAtt, ids::invert, "Inverti (I)");
    makeToggle (mirrorBtn, mirrorAtt, ids::mirror, "Specchio");
    makeToggle (blackBtn, blackAtt, ids::black, "Buio (N)");

    takeStage();
    startTimerHz (30);

    // regole Apple: VoiceOver e Tab su tutti i controlli, menu standard nell'app Standalone del Mac
    mbstudio::ui::makeAccessible (*this);
    mbstudio::ui::installStandaloneMenu ("https://github.com/mircobi-lab/MBStudio91-Visuals#readme");
}

MBVisualsEditor::~MBVisualsEditor()
{
    if (shaderWin) shaderWin->setLookAndFeel (nullptr);
    if (lightsWin) lightsWin->setLookAndFeel (nullptr);
    for (juce::Component* w : std::initializer_list<juce::Component*> { fxWin.get(), scoreWin.get(), cmdWin.get() }) if (w) w->setLookAndFeel (nullptr);
    shaderWin.reset();
    lightsWin.reset();
    fxWin.reset(); scoreWin.reset(); cmdWin.reset();
    if (stageHere) { proc.renderer.detach(); stageHolder.removeChildComponent (&proc.stage()); }
    setLookAndFeel (nullptr);
}

//==============================================================================
void MBVisualsEditor::makeKnob (Knob& k, const juce::String& id, const juce::String& text, std::function<juce::String (double)> fmt)
{
    k.slider.setSliderStyle (juce::Slider::LinearHorizontal);
    k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    if (auto* p = proc.apvts.getParameter (id))
    {
        const double def = p->getNormalisableRange().convertFrom0to1 (p->getDefaultValue());
        k.slider.setDoubleClickReturnValue (true, def);
        k.slider.setTooltip (p->getName (40) + " - doppio clic: valore predefinito - clic destro: MIDI");
    }
    k.att = mbstudio::ui::attach<Apvts::SliderAttachment> (proc.apvts, id, k.slider);
    k.name.setText (mbstudio::ui::upper (text), juce::dontSendNotification); k.name.setFont (uiFont (10.f)); k.name.setColour (juce::Label::textColourId, kText);
    k.value.setFont (uiFont (10.f)); k.value.setColour (juce::Label::textColourId, kDim); k.value.setJustificationType (juce::Justification::centredRight);
    auto upd = [&k, fmt] { const double v = k.slider.getValue(); k.value.setText (fmt ? fmt (v) : juce::String (v, 2), juce::dontSendNotification); };
    k.slider.onValueChange = upd; upd();
    k.slider.setPopupMenuEnabled (false);
    k.slider.addMouseListener (this, false);
    k.slider.getProperties().set ("paramID", id);
    addAndMakeVisible (k.slider); addAndMakeVisible (k.name); addAndMakeVisible (k.value);
}

void MBVisualsEditor::makeCombo (juce::ComboBox& c, std::unique_ptr<Apvts::ComboBoxAttachment>& att, const juce::String& id, const juce::StringArray& items)
{
    c.addItemList (items, 1);
    att = mbstudio::ui::attach<Apvts::ComboBoxAttachment> (proc.apvts, id, c);
    c.getProperties().set ("paramID", id);
    c.addMouseListener (this, false);
    addAndMakeVisible (c);
}

void MBVisualsEditor::makeToggle (juce::TextButton& b, std::unique_ptr<Apvts::ButtonAttachment>& att, const juce::String& id, const juce::String& text)
{
    b.setButtonText (text); b.setClickingTogglesState (true);
    att = mbstudio::ui::attach<Apvts::ButtonAttachment> (proc.apvts, id, b);
    b.getProperties().set ("paramID", id);
    b.addMouseListener (this, false);
    addAndMakeVisible (b);
}

void MBVisualsEditor::setupDeck (int i)
{
    auto& d = decks[i];
    d.title.setText ({}, juce::dontSendNotification); d.title.setFont (uiFont (12.f, true));
    d.title.setColour (juce::Label::textColourId, i == 0 ? kCyan : kPink); addAndMakeVisible (d.title);
    juce::StringArray names = proc.library.names();
    while (names.size() < maxPresets) names.add ("-");
    d.preset.addItemList (names, 1);
    for (int k = proc.library.size(); k < maxPresets; ++k) d.preset.setItemEnabled (k + 1, false);
    d.presetAtt = mbstudio::ui::attach<Apvts::ComboBoxAttachment> (proc.apvts, ids::deck (i, ids::preset), d.preset);
    d.preset.setTooltip ("Preset del deck (1-9 / Shift+1-9 da tastiera). Aggiungi i tuoi .glsl in Documenti/MBStudio91 Visuals/Shaders");
    d.preset.getProperties().set ("paramID", ids::deck (i, ids::preset)); d.preset.addMouseListener (this, false);
    addAndMakeVisible (d.preset);
    d.thumb.setImagePlacement (juce::RectanglePlacement::stretchToFit); addAndMakeVisible (d.thumb);
    makeKnob (d.p1, ids::deck (i, ids::p1), "Param 1");
    makeKnob (d.p2, ids::deck (i, ids::p2), "Param 2");
    makeKnob (d.speed, ids::deck (i, ids::speed), juce::String::fromUTF8 ("Velocità"));
    makeKnob (d.react, ids::deck (i, ids::reactDeck), juce::String::fromUTF8 ("Reattività audio"));
    makeKnob (d.rot, ids::deck (i, ids::rot), "Rotazione", [] (double v) { return juce::String ((int) v) + juce::String::fromUTF8 ("°"); });
    makeKnob (d.spin, ids::deck (i, ids::spin), "Spin", [this, i] (double v)
    {
        const bool tempo = proc.apvts.getRawParameterValue (ids::deck (i, ids::spinTempo))->load() > .5f;
        if (std::abs (v) < .03) return juce::String ("fermo");
        const juce::String arrow = v > 0 ? juce::String::fromUTF8 ("↻ ") : juce::String::fromUTF8 ("↺ ");
        if (tempo) { static const double DIV[] = { 32, 16, 8, 4, 2, 1, .5 }; const double b = DIV[juce::jlimit (0, 6, (int) std::ceil (std::abs (v) * 7) - 1)];
                     return arrow + (b >= 1 ? "1 giro/" + juce::String ((int) b) + " beat" : juce::String ((int) (1 / b)) + " giri/beat"); }
        return arrow + juce::String (v * v * 2, 2) + " giri/s";
    });
    d.spinMode.setClickingTogglesState (true);
    d.spinAtt = mbstudio::ui::attach<Apvts::ButtonAttachment> (proc.apvts, ids::deck (i, ids::spinTempo), d.spinMode);
    d.spinMode.setTooltip ("Spin agganciato al BPM (Tempo) o in giri al secondo (Free)");
    d.spinMode.onStateChange = [this, i] { auto& dk = decks[i]; dk.spinMode.setButtonText (dk.spinMode.getToggleState() ? "Tempo" : "Free"); if (dk.spin.slider.onValueChange) dk.spin.slider.onValueChange(); };
    addAndMakeVisible (d.spinMode);
    d.spinReset.setTooltip ("Azzera rotazione e spin");
    d.spinReset.onClick = [this, i] { decks[i].rot.slider.setValue (0); decks[i].spin.slider.setValue (0); };
    addAndMakeVisible (d.spinReset);
    d.edit.setTooltip ("Apre l'editor dello shader di questo deck (GLSL, mainImage)");
    d.edit.onClick = [this, i] { openShaderEditor (i); };
    addAndMakeVisible (d.edit);
    d.video.setTooltip ("Clip video su iChannel0 del deck (ProRes, H.264, HEVC, VP9, DNxHD, MJPEG...). Il LED verde indica un video caricato.");
    d.video.getProperties().set ("led", true); d.video.getProperties().set ("ledColour", "ff3ee05c");
    d.video.onClick = [this, i] { videoMenu (i); };
    addAndMakeVisible (d.video);
    d.error.setFont (uiFont (10.f)); d.error.setColour (juce::Label::textColourId, C::ledRed); d.error.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (d.error);
}

//==============================================================================
void MBVisualsEditor::showLights()
{
    if (lightsWin == nullptr) { lightsWin = std::make_unique<LightsWindow> (proc.lights); lightsWin->setLookAndFeel (&lnf); }
    else lightsWin->refreshFromEngine();
    lightsWin->setVisible (true);
    lightsWin->toFront (true);
}

void MBVisualsEditor::showFx()
{
    if (fxWin == nullptr) { fxWin = std::make_unique<FxWindow> (proc); fxWin->setLookAndFeel (&lnf); }
    fxWin->setVisible (true); fxWin->toFront (true);
}

void MBVisualsEditor::showScore()
{
    if (scoreWin == nullptr) { scoreWin = std::make_unique<ScoreWindow> (proc); scoreWin->setLookAndFeel (&lnf); }
    scoreWin->setVisible (true); scoreWin->toFront (true);
}

void MBVisualsEditor::showCommands()
{
    if (cmdWin == nullptr) { cmdWin = std::make_unique<CommandWindow> (proc); cmdWin->setLookAndFeel (&lnf); }
    cmdWin->open();
}

void MBVisualsEditor::takeStage()
{
    if (stageHere || proc.projectorOpen()) { stageAway.setVisible (proc.projectorOpen()); return; }
    stageHolder.addAndMakeVisible (proc.stage());
    stageAway.setVisible (false);
    stageHere = true;
    resized();
    proc.renderer.attachTo (proc.stage());
}

void MBVisualsEditor::releaseStage()
{
    if (! stageHere) return;
    proc.renderer.detach();
    stageHolder.removeChildComponent (&proc.stage());
    stageHere = false;
    stageAway.setVisible (true);
    // il proiettore riaggancia il contesto quando ha il palco
    juce::MessageManager::callAsync ([this] { if (proc.projectorOpen()) proc.renderer.attachTo (proc.stage()); });
}

void MBVisualsEditor::refreshDisplays()
{
    displayBox.clear (juce::dontSendNotification);
    const auto& ds = juce::Desktop::getInstance().getDisplays().displays;
    for (int i = 0; i < ds.size(); ++i)
        displayBox.addItem ("Schermo " + juce::String (i + 1) + (ds[i].isMain ? " (principale)" : "") + " " + juce::String ((int) ds[i].logicalBounds.getWidth()) + "x" + juce::String ((int) ds[i].logicalBounds.getHeight()), i + 1);
    const int want = proc.projectorDisplay() >= 0 ? proc.projectorDisplay() : (ds.size() > 1 ? 1 : 0);
    displayBox.setSelectedId (juce::jlimit (1, juce::jmax (1, ds.size()), want + 1), juce::dontSendNotification);
}

void MBVisualsEditor::openShaderEditor (int deck)
{
    if (shaderWin == nullptr) { shaderWin = std::make_unique<ShaderEditorWindow> (proc); shaderWin->setLookAndFeel (&lnf); }
    shaderWin->showDeck (deck);
}

namespace
{
    struct ColourPick : juce::Component, juce::ChangeListener
    {
        ColourPick (MBVisualsProcessor& pr, int idx) : proc (pr), index (idx), sel (juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders | juce::ColourSelector::showColourAtTop)
        { sel.setCurrentColour (proc.palColour (index), juce::dontSendNotification); sel.addChangeListener (this); addAndMakeVisible (sel); setSize (260, 300); }
        void resized() override { sel.setBounds (getLocalBounds()); }
        void changeListenerCallback (juce::ChangeBroadcaster*) override { proc.setPalColour (index, sel.getCurrentColour()); }
        MBVisualsProcessor& proc; int index; juce::ColourSelector sel;
    };
}

void MBVisualsEditor::pickColour (int index)
{
    juce::CallOutBox::launchAsynchronously (std::make_unique<ColourPick> (proc, index), colBtn[index].getScreenBounds(), nullptr);
    const float want = index < 3 ? 8.f : 9.f;
    if (std::abs (proc.apvts.getRawParameterValue (ids::palette)->load() - want) > .5f)
        if (auto* p = proc.apvts.getParameter (ids::palette)) p->setValueNotifyingHost (p->convertTo0to1 (want));
}

void MBVisualsEditor::learnMenu (const juce::String& id, juce::Component& anchor)
{
    juce::PopupMenu m;
    if (auto* p = proc.apvts.getParameter (id)) m.addSectionHeader (p->getName (40));
    m.addItem (1, "Assegna al prossimo controllo MIDI (CC)...");
    m.addItem (2, "Valore predefinito");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (anchor), [this, id] (int r)
    {
        if (r == 1) proc.startMidiLearn (id);
        else if (r == 2) if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->getDefaultValue());
    });
}

//==============================================================================
void MBVisualsEditor::timerCallback()
{
    auto& e = proc.engine;
    bpmLabel.setText (juce::String (e.uiBpm.load(), 1), juce::dontSendNotification);
    static const char* src[] = { "HOST", "AUDIO", "INT", "TAP" };
    const int s = juce::jlimit (0, 3, e.uiSource.load());
    srcLabel.setText (src[s], juce::dontSendNotification);
    srcLabel.setColour (juce::Label::textColourId, s == 0 ? C::ledBlue : s == 1 ? C::ledGreen : kDim);
    const float fps = proc.renderer.fps();
    fpsLabel.setText (fps > 0 ? juce::String ((int) std::round (fps)) + " fps - deck " + juce::String ((int) std::round (e.qualityScale() * 100)) + "%" : "", juce::dontSendNotification);
    fpsLabel.setColour (juce::Label::textColourId, fps > 0 && fps < 30 ? C::ledAmber : kDim);
    bpmInfo.setText (s == 1 ? e.bpmInfo : juce::String(), juce::dontSendNotification);
    mLevel.v = e.uiLevel; mBass.v = e.uiBass; mMid.v = e.uiMid; mHigh.v = e.uiHigh; onsetDot.v = e.uiOnset;
    for (auto* m : { &mLevel, &mBass, &mMid, &mHigh }) m->repaint();
    onsetDot.repaint();
    const bool running = e.uiXfRunning.load(); const int tgt = e.uiXfTarget.load();
    goA.setToggleState (running && tgt == 0, juce::dontSendNotification); goB.setToggleState (running && tgt == 1, juce::dontSendNotification);
    {
        const float xfv = proc.apvts.getRawParameterValue (ids::xf)->load();
        if (std::abs (xfv - lastXfShown) > .01f) { lastXfShown = xfv; repaint (decks[0].title.getBounds().expanded (4)); repaint (decks[1].title.getBounds().expanded (4)); }
    }
    projBtn.setToggleState (proc.projectorOpen(), juce::dontSendNotification);
    projBtn.setButtonText (proc.projectorOpen() ? "Chiudi proiettore" : "Proiettore");
    learnBtn.setToggleState (proc.isLearning(), juce::dontSendNotification);
    learnBtn.setButtonText (proc.isLearning() ? "Attesa CC..." : "MIDI Learn");
    for (int i = 0; i < 2; ++i)
    {
        auto& d = decks[i];
        d.thumb.setImage (proc.renderer.deckThumbnail (i));
        const auto err = proc.renderer.deckError (i);
        d.error.setText (err.isNotEmpty() ? "Errore shader: " + err.upToFirstOccurrenceOf ("\n", false, false)
                                           : d.videoError.isNotEmpty() ? "Video: " + d.videoError : juce::String(), juce::dontSendNotification);
        d.video.setToggleState (proc.video[i].isOpen(), juce::dontSendNotification);
        d.spinMode.setButtonText (d.spinMode.getToggleState() ? "Tempo" : "Free");
    }
    if (! stageHere && ! proc.projectorOpen()) takeStage();
}

//==============================================================================
void MBVisualsEditor::videoMenu (int i)
{
    auto load = [this, i]
    {
        videoChooser = std::make_unique<juce::FileChooser> ("Video per il deck " + juce::String (i == 0 ? "A" : "B"),
            proc.video[i].file().existsAsFile() ? proc.video[i].file().getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMoviesDirectory),
            "*.mov;*.mp4;*.m4v;*.mkv;*.webm;*.avi;*.mpg;*.mts;*.ts;*.gif");
        videoChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, i] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (! f.existsAsFile()) return;
                juce::String err;
                decks[i].videoError = proc.loadVideo (i, f, err) ? juce::String() : err;
            });
    };
    if (! VideoSource::available()) { decks[i].videoError = "questa versione non include la lettura dei video"; return; }
    if (! proc.video[i].isOpen()) { load(); return; }
    juce::PopupMenu m;
    m.addSectionHeader (proc.video[i].file().getFileName());
    m.addItem ("Cambia video...", load);
    m.addItem ("Togli video", [this, i] { proc.clearVideo (i); decks[i].videoError.clear(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&decks[i].video));
}

void MBVisualsEditor::paint (juce::Graphics& g)
{
    ui::paintChassis (g, getLocalBounds());
    // logo MBSTUDIO91 stampato sul telaio + nome del prodotto
    ui::paintBrand (g, title.getBounds().toFloat().reduced (0, 6), "Visuals");
    // schermo incassato, come la tastiera nel suo vano
    ui::paintRecess (g, stageHolder.getBounds().toFloat().expanded (6), 5.f);
    // sezioni separate da linee incise, titoli su chip invertiti con il LED del deck
    auto r = getLocalBounds().reduced (10);
    r.removeFromTop (70);
    auto panels = r.removeFromBottom (300);
    const int side = juce::jmax (260, panels.getWidth() * 3 / 10);
    const float top = (float) panels.getY() - 2.f, bottom = (float) panels.getBottom() - 6.f;
    ui::paintEngravedLine (g, { (float) panels.getX() + 4.f, top }, { (float) panels.getRight() - 4.f, top });
    ui::paintEngravedLine (g, { (float) (panels.getX() + side), top + 10.f }, { (float) (panels.getX() + side), bottom });
    ui::paintEngravedLine (g, { (float) (panels.getRight() - side), top + 10.f }, { (float) (panels.getRight() - side), bottom });
    auto chip = [&g] (juce::Rectangle<int> at, const juce::String& text, juce::Colour led, float level)
    {
        const float h = 17.f, w = ui::chipWidth (text, h);
        const juce::Rectangle<float> c ((float) at.getX() + 14.f, (float) at.getCentreY() - h * .5f, w, h);
        ui::paintChip (g, c, text);
        if (led != juce::Colour()) ui::paintLed (g, { (float) at.getX() + 5.f, c.getCentreY() }, 3.2f, led, level);
    };
    const float xfv = proc.apvts.getRawParameterValue (ids::xf)->load();     // il LED del deck dice quanto è "in onda"
    chip (decks[0].title.getBounds(), "Deck A", C::ledBlue, 1.f - xfv);
    chip (decks[1].title.getBounds(), "Deck B", C::ledGreen, xfv);
    chip (mixTitle.getBounds().withWidth (80), "Mix", {}, 0.f);
    // marchio impresso nella plastica, in basso a destra
    ui::paintLogo (g, juce::Rectangle<float> ((float) getWidth() - 200.f, (float) getHeight() - 26.f, 186.f, 20.f), false, ui::Imprint::debossed, juce::Justification::right);
}

void MBVisualsEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto head = r.removeFromTop (64);
    // blocco del marchio a sinistra, alto due righe
    title.setBounds (head.removeFromLeft (270).withSizeKeepingCentre (270, 34).translated (0, 0));
    head.removeFromLeft (10);
    auto top = head.removeFromTop (34);
    bpmLabel.setBounds (top.removeFromLeft (78)); srcLabel.setBounds (top.removeFromLeft (52).reduced (2, 8));
    bpmSlider.setBounds (top.removeFromLeft (110).reduced (0, 2));
    clockBox.setBounds (top.removeFromLeft (136).reduced (4, 5));
    tapBtn.setBounds (top.removeFromLeft (50).reduced (2, 3)); downBtn.setBounds (top.removeFromLeft (36).reduced (2, 3));
    top.removeFromLeft (10);
    Meter* ms[4] = { &mLevel, &mBass, &mMid, &mHigh };
    const int mw = juce::jlimit (64, 100, (top.getWidth() - 22 - 120) / 4);
    for (int i = 0; i < 4; ++i) { auto c = top.removeFromLeft (mw); mLabels[i].setBounds (c.removeFromLeft (34)); ms[i]->setBounds (c.reduced (2, 13)); }
    onsetDot.setBounds (top.removeFromLeft (22).reduced (0, 6));
    bpmInfo.setBounds (top);
    auto row2 = head.removeFromTop (30);
    helpBtn.setBounds (row2.removeFromRight (28).reduced (0, 1)); row2.removeFromRight (6);
    fpsLabel.setBounds (row2.removeFromRight (84));
    midiBtn.setBounds (row2.removeFromRight (60).reduced (0, 1)); row2.removeFromRight (4);
    learnBtn.setBounds (row2.removeFromRight (100).reduced (0, 1)); row2.removeFromRight (12);
    resBox.setBounds (row2.removeFromRight (124).reduced (0, 3)); row2.removeFromRight (4);
    projBtn.setBounds (row2.removeFromRight (116).reduced (0, 1)); row2.removeFromRight (4);
    lightsBtn.setBounds (row2.removeFromRight (70).reduced (0, 1)); row2.removeFromRight (4);
    cmdBtn.setBounds (row2.removeFromRight (80).reduced (0, 1)); row2.removeFromRight (4);
    scoreBtn.setBounds (row2.removeFromRight (84).reduced (0, 1)); row2.removeFromRight (4);
    fxBtn.setBounds (row2.removeFromRight (64).reduced (0, 1)); row2.removeFromRight (8);
    displayBox.setBounds (row2.removeFromRight (juce::jmin (200, row2.getWidth())).reduced (0, 3));
    r.removeFromTop (6);
    auto panels = r.removeFromBottom (300);
    r.removeFromBottom (6);
    // palco 16:9 centrato
    auto st = r;
    const int w = juce::jmin (st.getWidth(), st.getHeight() * 16 / 9), h = w * 9 / 16;
    stageHolder.setBounds (st.withSizeKeepingCentre (w, h));
    stageAway.setBounds (stageHolder.getLocalBounds());
    if (stageHere) proc.stage().setBounds (stageHolder.getLocalBounds());

    const int side = juce::jmax (260, panels.getWidth() * 3 / 10);
    layoutDeck (decks[0], panels.removeFromLeft (side).reduced (12));
    layoutDeck (decks[1], panels.removeFromRight (side).reduced (12));
    auto m = panels.reduced (12);
    mixTitle.setBounds (m.removeFromTop (16));
    auto xrow = m.removeFromTop (28);
    goA.setBounds (xrow.removeFromLeft (34).reduced (0, 2)); goB.setBounds (xrow.removeFromRight (34).reduced (0, 2)); xf.setBounds (xrow.reduced (4, 0));
    auto knobRow = [&] (Knob& k, juce::Rectangle<int> rc) { auto t = rc.removeFromTop (12); k.name.setBounds (t.removeFromLeft (t.getWidth() / 2)); k.value.setBounds (t); k.slider.setBounds (rc.getHeight() > 21 ? rc.reduced (0, 1) : rc); };   // cursore alto almeno 20 pt
    auto comboRow = [&] (juce::Label& l, juce::ComboBox& c, juce::Rectangle<int> rc) { l.setBounds (rc.removeFromTop (12)); c.setBounds (rc.reduced (0, 2)); };
    const int colW = (m.getWidth() - 20) / 3;
    auto c1 = m.removeFromLeft (colW); m.removeFromLeft (10); auto c2 = m.removeFromLeft (colW); m.removeFromLeft (10); auto c3 = m;
    const int rh = 40;
    knobRow (xfTime, c1.removeFromTop (rh)); comboRow (modeL, modeBox, c1.removeFromTop (rh)); knobRow (feedback, c1.removeFromTop (rh)); knobRow (hue, c1.removeFromTop (rh)); knobRow (zoom, c1.removeFromTop (rh)); knobRow (kaleido, c1.removeFromTop (rh));
    comboRow (palL, palBox, c2.removeFromTop (rh)); knobRow (pixel, c2.removeFromTop (rh));
    colL.setBounds (c2.removeFromTop (12)); { auto cr = c2.removeFromTop (26); const int bw = cr.getWidth() / 4; for (int i = 0; i < 4; ++i) colBtn[i].setBounds (cr.removeFromLeft (bw).reduced (2, 1)); }
    knobRow (master, c2.removeFromTop (rh)); knobRow (reactG, c2.removeFromTop (rh)); knobRow (beatOffset, c2.removeFromTop (rh));
    comboRow (kalGridL, kalGridBox, c3.removeFromTop (rh)); comboRow (strobeL, strobeBox, c3.removeFromTop (rh)); comboRow (qualL, qualBox, c3.removeFromTop (rh));
    { auto br = c3.removeFromTop (rh); const int bw = br.getWidth() / 2; strobeBtn.setBounds (br.removeFromLeft (bw).reduced (2, 6)); blackBtn.setBounds (br.reduced (2, 6)); }
    { auto br = c3.removeFromTop (rh); const int bw = br.getWidth() / 2; invertBtn.setBounds (br.removeFromLeft (bw).reduced (2, 6)); mirrorBtn.setBounds (br.reduced (2, 6)); }
    for (int i = 0; i < 4; ++i) colBtn[i].setColour (juce::TextButton::buttonColourId, proc.palColour (i));
}

void MBVisualsEditor::layoutDeck (Deck& d, juce::Rectangle<int> r)
{
    auto top = r.removeFromTop (22);
    d.title.setBounds (top.removeFromLeft (60)); d.edit.setBounds (top.removeFromRight (70).reduced (0, 1)); top.removeFromRight (4);
    d.video.setBounds (top.removeFromRight (68).reduced (0, 1)); top.removeFromRight (4);
    d.preset.setBounds (top);
    r.removeFromTop (6);
    auto tr = r.removeFromTop (72);
    d.thumb.setBounds (tr.removeFromLeft (128));
    tr.removeFromLeft (8);
    auto knobRow = [&] (Knob& k, juce::Rectangle<int> rc) { auto t = rc.removeFromTop (12); k.name.setBounds (t.removeFromLeft (t.getWidth() * 2 / 3)); k.value.setBounds (t); k.slider.setBounds (rc.getHeight() > 21 ? rc.reduced (0, 1) : rc); };   // cursore alto almeno 20 pt
    knobRow (d.p1, tr.removeFromTop (36)); knobRow (d.p2, tr.removeFromTop (36));
    r.removeFromTop (4);
    const int rh = 36;
    knobRow (d.speed, r.removeFromTop (rh)); knobRow (d.react, r.removeFromTop (rh)); knobRow (d.rot, r.removeFromTop (rh));
    auto sp = r.removeFromTop (rh);
    auto btns = sp.removeFromRight (84);
    knobRow (d.spin, sp.withTrimmedRight (6));
    d.spinMode.setBounds (btns.removeFromLeft (52).withTrimmedTop (12).reduced (1)); d.spinReset.setBounds (btns.withTrimmedTop (12).reduced (1));
    d.error.setBounds (r);
}

//==============================================================================
bool MBVisualsEditor::keyStateChanged (bool)
{
    if (strobeKeyHeld && ! juce::KeyPress::isKeyCurrentlyDown ('S') && ! juce::KeyPress::isKeyCurrentlyDown ('s'))
    {
        strobeKeyHeld = false;
        if (auto* p = proc.apvts.getParameter (ids::strobe)) p->setValueNotifyingHost (0.f);
        return true;
    }
    return false;
}

void MBVisualsEditor::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || e.eventComponent == nullptr) return;
    const auto id = e.eventComponent->getProperties()["paramID"].toString();
    if (id.isNotEmpty()) learnMenu (id, *e.eventComponent);
}

bool MBVisualsEditor::keyPressed (const juce::KeyPress& k)
{
    auto setP = [this] (const juce::String& id, float v) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    const auto c = k.getTextCharacter();
    const int code = k.getKeyCode();
    if ((code == 'K' || code == 'k') && k.getModifiers().isCommandDown()) { showCommands(); return true; }
    if (c == '/') { showCommands(); return true; }
    if (code == juce::KeyPress::spaceKey) { proc.engine.tap(); return true; }
    if (c == '.') { proc.engine.downbeat(); return true; }
    if (c == 'z' || c == 'Z') { proc.engine.stopXf(); setP (ids::xf, 0.f); return true; }
    if (c == 'x' || c == 'X') { proc.engine.stopXf(); setP (ids::xf, .5f); return true; }
    if (c == 'c' || c == 'C') { proc.engine.stopXf(); setP (ids::xf, 1.f); return true; }
    if (c == 'a' || c == 'A') { proc.engine.goTo (0); return true; }
    if (c == 'b' || c == 'B') { if (k.getModifiers().isShiftDown()) return false; proc.engine.goTo (1); return true; }
    if (c == 'f' || c == 'F') { projBtn.triggerClick(); return true; }
    if (c == 'i' || c == 'I') { invertBtn.triggerClick(); return true; }
    if (c == 'n' || c == 'N') { blackBtn.triggerClick(); return true; }
    if (c == 's' || c == 'S') { if (! strobeKeyHeld) { strobeKeyHeld = true; setP (ids::strobe, 1.f); } return true; }
    if (c == 'p' || c == 'P') { const int n = paletteNames().size(); int cur = (int) proc.apvts.getRawParameterValue (ids::palette)->load(); cur = k.getModifiers().isShiftDown() ? (cur - 1 + n) % n : (cur + 1) % n; setP (ids::palette, (float) cur); return true; }
    if (code >= '1' && code <= '9') { const int d = k.getModifiers().isShiftDown() ? 1 : 0; setP (ids::deck (d, ids::preset), (float) (code - '1')); return true; }
    return false;
}
