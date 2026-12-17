#include "LiveWindows.h"
#include "PluginProcessor.h"
#include "Comandi.h"
#include "MBStudioLookAndFeel.h"

using namespace mbv;

namespace
{
    namespace C = mbstudio::ui::colours;
    juce::Font lab (float h)  { return mbstudio::ui::Fonts::label (h * 1.3f); }
    juce::Font disp (float h) { return mbstudio::ui::Fonts::display (h * 1.3f); }
    juce::String U (const char* s) { return juce::String::fromUTF8 (s); }

    void styleLabel (juce::Label& l, const juce::String& t, float h = 11.f, bool printed = true)
    {
        l.setText (printed ? mbstudio::ui::upper (t) : t, juce::dontSendNotification);
        l.setFont (printed ? lab (h) : lab (h)); l.setColour (juce::Label::textColourId, printed ? C::print : C::printDim);
    }
    void styleEditor (juce::TextEditor& e)
    {
        e.setColour (juce::TextEditor::backgroundColourId, C::recess);
        e.setColour (juce::TextEditor::outlineColourId, C::engrave);
        e.setColour (juce::TextEditor::focusedOutlineColourId, C::ledGreen);
        e.setColour (juce::TextEditor::textColourId, C::print);
        e.setFont (lab (12.f)); e.setIndents (6, 4);
    }
    void smallSlider (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRange (0, 1, .01);
    }
}

//==============================================================================
/* Rete effetti */
class FxPanel : public juce::Component, private juce::Timer
{
public:
    explicit FxPanel (MBVisualsProcessor& p) : proc (p)
    {
        styleLabel (title, "Rete effetti", 16.f);
        hint.setText (U ("L'uscita del mix passa per i nodi dall'alto in basso, poi va al palco, al proiettore e alle luci. "
                         "L'ordine conta: Eco prima di Glitch non è come Glitch prima di Eco. Modula muove il parametro col battito o con una banda audio. "
                         "Ogni nodo acceso è un passaggio in più a piena risoluzione."), juce::dontSendNotification);
        hint.setFont (lab (10.f)); hint.setColour (juce::Label::textColourId, C::printDim); hint.setJustificationType (juce::Justification::topLeft);
        styleLabel (inPort, "MIX - deck A + B, palette, strobo"); styleLabel (outPort, U ("USCITA - Pixel, palco, proiettore e luci"));
        for (auto* l : { &title, &hint, &inPort, &outPort }) addAndMakeVisible (*l);
        int id = 1; for (auto& t : fxTypes()) typeBox.addItem (U (t.name), id++);
        typeBox.setSelectedId (1, juce::dontSendNotification);
        addBtn.onClick = [this] { proc.fx.add (fxTypes()[(size_t) juce::jmax (0, typeBox.getSelectedId() - 1)].id); };
        bypassBtn.setClickingTogglesState (false);
        bypassBtn.onClick = [this] { proc.fx.bypass = ! proc.fx.bypass.load(); proc.fx.set (proc.fx.get()); };
        clearBtn.onClick = [this] { proc.fx.clear(); };
        for (auto* c : std::initializer_list<juce::Component*> { &typeBox, &addBtn, &bypassBtn, &clearBtn, &view }) addAndMakeVisible (*c);
        view.setViewedComponent (&list, false); view.setScrollBarsShown (true, false);
        rebuild(); startTimerHz (10);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (C::chassisBottom);
        // filo verde che collega MIX, i nodi e USCITA
        g.setColour (C::ledGreen.withAlpha (.55f));
        g.fillRect (juce::Rectangle<int> (wireX, inPort.getBottom(), 2, outPort.getY() - inPort.getBottom()));
        for (auto* l : { &inPort, &outPort }) { g.setColour (C::recess); g.fillRect (l->getBounds()); g.setColour (C::engrave); g.drawRect (l->getBounds()); }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        title.setBounds (r.removeFromTop (26)); hint.setBounds (r.removeFromTop (58)); r.removeFromTop (6);
        auto bottom = r.removeFromBottom (32); r.removeFromBottom (8);
        typeBox.setBounds (bottom.removeFromLeft (170).reduced (0, 2)); bottom.removeFromLeft (6);
        addBtn.setBounds (bottom.removeFromLeft (140)); bottom.removeFromLeft (16);
        clearBtn.setBounds (bottom.removeFromRight (90)); bottom.removeFromRight (6); bypassBtn.setBounds (bottom.removeFromRight (130));
        inPort.setBounds (r.removeFromTop (28)); outPort.setBounds (r.removeFromBottom (28));
        wireX = r.getX() + 7;
        view.setBounds (r.reduced (0, 6).withTrimmedLeft (18));
        layoutList();
    }

private:
    struct Row : juce::Component
    {
        juce::Label num, name, amtL, pL, modL; juce::TextButton on, up { U ("\xe2\x96\xb2") }, down { U ("\xe2\x96\xbc") }, del { U ("\xe2\x9c\x95") };
        juce::Slider amt, p; juce::ComboBox mod; bool lit = true;
        void paint (juce::Graphics& g) override
        {
            g.setColour (C::recess.brighter (.05f)); g.fillRect (getLocalBounds());
            g.setColour (juce::Colours::black); g.drawRect (getLocalBounds());
            g.setColour (lit ? C::ledGreen : C::ledOff); g.fillEllipse (28.f, 12.f, 8.f, 8.f);   // LED acceso/spento
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (8, 6);
            auto top = r.removeFromTop (26);
            num.setBounds (top.removeFromLeft (22)); top.removeFromLeft (18); del.setBounds (top.removeFromRight (30)); top.removeFromRight (4);
            down.setBounds (top.removeFromRight (30)); top.removeFromRight (4); up.setBounds (top.removeFromRight (30)); top.removeFromRight (4);
            on.setBounds (top.removeFromRight (56)); name.setBounds (top);
            r.removeFromTop (4);
            const int w = (r.getWidth() - 110) / 2;
            auto a = r.removeFromLeft (w); amtL.setBounds (a.removeFromTop (14)); amt.setBounds (a);
            r.removeFromLeft (8); auto b = r.removeFromLeft (w); pL.setBounds (b.removeFromTop (14)); p.setBounds (b);
            r.removeFromLeft (8); modL.setBounds (r.removeFromTop (14)); mod.setBounds (r.reduced (0, 2));
        }
    };

    void timerCallback() override
    {
        if (proc.fx.revision() != shownRev) rebuild();
        bypassBtn.setButtonText (proc.fx.bypass.load() ? "Rete esclusa" : "Escludi rete");
        bypassBtn.setToggleState (proc.fx.bypass.load(), juce::dontSendNotification);
    }

    void rebuild()
    {
        shownRev = proc.fx.revision();
        nodes = proc.fx.get();
        // le righe si ricreano solo se cambiano numero o tipi (così un cursore trascinato non si interrompe)
        bool same = rows.size() == nodes.size();
        for (size_t i = 0; same && i < nodes.size(); ++i) same = rows[i]->getProperties()["type"].toString() == nodes[i].type;
        if (! same)
        {
            rows.clear();
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                auto row = std::make_unique<Row>(); auto& R = *row; const int idx = (int) i;
                const auto& T = fxTypes()[(size_t) fxTypeIndex (nodes[i].type)];
                R.getProperties().set ("type", nodes[i].type);
                styleLabel (R.num, juce::String (idx + 1), 13.f); R.name.setText (mbstudio::ui::upper (U (T.name)), juce::dontSendNotification); R.name.setFont (disp (13.f));
                R.name.setColour (juce::Label::textColourId, C::print); R.name.setTooltip (U (T.hint));
                styleLabel (R.amtL, U ("Quantità"), 9.f); styleLabel (R.pL, U (T.param), 9.f); styleLabel (R.modL, "Modula", 9.f);
                smallSlider (R.amt); smallSlider (R.p);
                R.mod.addItemList (fxModNames(), 1);
                R.amt.onValueChange = [this, idx] { edit (idx); };
                R.p.onValueChange = [this, idx] { edit (idx); };
                R.mod.onChange = [this, idx] { edit (idx); };
                R.on.onClick = [this, idx] { auto n = nodes[(size_t) idx]; n.on = ! n.on; proc.fx.update (idx, n); };
                R.up.onClick = [this, idx] { proc.fx.move (idx, idx - 1); };
                R.down.onClick = [this, idx] { proc.fx.move (idx, idx + 1); };
                R.del.onClick = [this, idx] { proc.fx.remove (idx); };
                for (auto* c : std::initializer_list<juce::Component*> { &R.num, &R.name, &R.amtL, &R.pL, &R.modL, &R.on, &R.up, &R.down, &R.del, &R.amt, &R.p, &R.mod }) R.addAndMakeVisible (*c);
                list.addAndMakeVisible (R); rows.push_back (std::move (row));
            }
            layoutList();
        }
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            auto& R = *rows[i]; const auto& n = nodes[i];
            if (! R.amt.isMouseButtonDown()) R.amt.setValue (n.amt, juce::dontSendNotification);
            if (! R.p.isMouseButtonDown()) R.p.setValue (n.p, juce::dontSendNotification);
            R.mod.setSelectedItemIndex (n.mod, juce::dontSendNotification);
            R.on.setButtonText (n.on ? "ON" : "OFF"); R.on.setToggleState (n.on, juce::dontSendNotification);
            R.lit = n.on; R.setAlpha (n.on ? 1.f : .6f);
        }
        empty = nodes.empty(); repaint();
    }

    void edit (int i)
    {
        if (i < 0 || i >= (int) nodes.size()) return;
        auto& R = *rows[(size_t) i]; auto n = nodes[(size_t) i];
        n.amt = (float) R.amt.getValue(); n.p = (float) R.p.getValue(); n.mod = juce::jmax (0, R.mod.getSelectedItemIndex());
        nodes[(size_t) i] = n; proc.fx.update (i, n); shownRev = proc.fx.revision();
    }

    void layoutList()
    {
        const int w = juce::jmax (200, view.getWidth() - view.getScrollBarThickness() - 2), h = 92;
        list.setSize (w, juce::jmax (1, (int) rows.size() * (h + 8)));
        for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, (int) i * (h + 8), w, h);
    }

    MBVisualsProcessor& proc;
    juce::Label title, hint, inPort, outPort;
    juce::ComboBox typeBox;
    juce::TextButton addBtn { "+ Aggiungi nodo" }, bypassBtn { "Escludi rete" }, clearBtn { "Svuota" };
    juce::Viewport view; juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<FxNode> nodes;
    int shownRev = -1, wireX = 0; bool empty = true;
};

FxWindow::FxWindow (MBVisualsProcessor& p)
    : juce::DocumentWindow ("MBStudio91 Visuals - Rete effetti", C::chassisBottom, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
{
    setContentOwned (new FxPanel (p), false);
    setResizable (true, true); setResizeLimits (520, 420, 1600, 2000);
    setUsingNativeTitleBar (true);
    centreWithSize (620, 720);
}

//==============================================================================
/* Scaletta */
class ScorePanel : public juce::Component, private juce::Timer
{
public:
    explicit ScorePanel (MBVisualsProcessor& p) : proc (p)
    {
        styleLabel (title, "Scaletta", 16.f);
        hint.setText (U ("Imposta un deck come ti piace (preset, parametri, palette, effetti, rete) e premi Cattura scena. In riproduzione ogni scena dura "
                         "le battute scelte; la successiva va sul deck nascosto un battito prima e il crossfader ci passa sopra sulla battuta. "
                         "Il tempo arriva dal clock del plugin: DAW, audio o tap."), juce::dontSendNotification);
        hint.setFont (lab (10.f)); hint.setColour (juce::Label::textColourId, C::printDim); hint.setJustificationType (juce::Justification::topLeft);
        status.setFont (lab (12.f)); status.setColour (juce::Label::textColourId, C::print);
        status.setColour (juce::Label::backgroundColourId, C::recess);
        loopBtn.setButtonText ("Da capo"); loopBtn.setColour (juce::ToggleButton::textColourId, C::print);
        playBtn.onClick = [this] { proc.scaletta.play (! proc.scaletta.playing()); };
        nextBtn.onClick = [this] { proc.scaletta.next(); };
        capBtn.onClick = [this] { proc.scaletta.add (proc.scaletta.capture()); };
        loopBtn.onClick = [this] { proc.scaletta.loop = loopBtn.getToggleState(); proc.scaletta.changed(); };
        for (auto* c : std::initializer_list<juce::Component*> { &title, &hint, &status, &playBtn, &nextBtn, &capBtn, &loopBtn, &view }) addAndMakeVisible (*c);
        view.setViewedComponent (&list, false); view.setScrollBarsShown (true, false);
        rebuild(); startTimerHz (15);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (C::chassisBottom);
        g.setColour (C::recess); g.fillRect (meter);
        g.setColour (C::ledGreen); g.fillRect (meter.withWidth (juce::roundToInt (meter.getWidth() * proc.scaletta.progress())));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        title.setBounds (r.removeFromTop (26)); hint.setBounds (r.removeFromTop (58)); r.removeFromTop (6);
        auto b = r.removeFromTop (32);
        playBtn.setBounds (b.removeFromLeft (90)); b.removeFromLeft (6); nextBtn.setBounds (b.removeFromLeft (90)); b.removeFromLeft (6);
        capBtn.setBounds (b.removeFromLeft (150)); b.removeFromLeft (10); loopBtn.setBounds (b.removeFromLeft (110));
        r.removeFromTop (8); meter = r.removeFromTop (4); r.removeFromTop (4);
        status.setBounds (r.removeFromTop (26)); r.removeFromTop (8);
        view.setBounds (r); layoutList();
    }

private:
    struct Row : juce::Component
    {
        juce::Label num, info; juce::TextEditor name; juce::ComboBox bars, trans;
        juce::TextButton go { "Vai" }, upd { "Aggiorna" }, up { U ("\xe2\x96\xb2") }, down { U ("\xe2\x96\xbc") }, del { U ("\xe2\x9c\x95") };
        bool cur = false;
        void paint (juce::Graphics& g) override
        {
            g.setColour (C::engrave); g.drawHorizontalLine (0, 0.f, (float) getWidth());
            if (cur) { g.setColour (C::ledGreen); g.fillRect (0, 2, 3, getHeight() - 4); }
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (8, 6).withTrimmedLeft (4);
            num.setBounds (r.removeFromLeft (26));
            auto l1 = r.removeFromTop (28);
            trans.setBounds (l1.removeFromRight (150).reduced (0, 2)); l1.removeFromRight (6);
            bars.setBounds (l1.removeFromRight (90).reduced (0, 2)); l1.removeFromRight (6);
            name.setBounds (l1);
            r.removeFromTop (4);
            auto l2 = r.removeFromTop (28);
            for (auto* bt : { &go, &upd, &up, &down, &del }) { bt->setBounds (l2.removeFromLeft (bt == &upd ? 90 : bt == &go ? 60 : 34)); l2.removeFromLeft (4); }
            info.setBounds (l2.withTrimmedLeft (6));
        }
    };

    void timerCallback() override
    {
        auto& s = proc.scaletta;
        if (s.revision() != shownRev && ! anyEditing()) rebuild();
        status.setText (s.status(), juce::dontSendNotification);
        playBtn.setButtonText (s.playing() ? U ("\xe2\x96\xa0 Stop") : U ("\xe2\x96\xb6 Play"));
        playBtn.setToggleState (s.playing(), juce::dontSendNotification);
        for (size_t i = 0; i < rows.size(); ++i) { const bool c = (int) i == s.current(); if (rows[i]->cur != c) { rows[i]->cur = c; rows[i]->repaint(); } }
        repaint (meter);
    }

    bool anyEditing() const { for (auto& r : rows) if (r->name.hasKeyboardFocus (true)) return true; return false; }

    void rebuild()
    {
        auto& s = proc.scaletta; shownRev = s.revision();
        loopBtn.setToggleState (s.loop, juce::dontSendNotification);
        rows.clear();
        for (int i = 0; i < (int) s.cues.size(); ++i)
        {
            auto row = std::make_unique<Row>(); auto& R = *row; const auto& c = s.cues[(size_t) i];
            styleLabel (R.num, juce::String (i + 1), 14.f);
            styleEditor (R.name); R.name.setText (c.name, false);
            R.name.onTextChange = [this, i, &R] { if (i < (int) proc.scaletta.cues.size()) { proc.scaletta.cues[(size_t) i].name = R.name.getText().substring (0, 40); } };
            R.name.onFocusLost = [this] { proc.scaletta.changed(); };
            for (int b : Scaletta::barChoices()) R.bars.addItem (juce::String (b) + (b == 1 ? " battuta" : " battute"), b);
            R.bars.setSelectedId (c.bars, juce::dontSendNotification);
            R.bars.onChange = [this, i, &R] { proc.scaletta.cues[(size_t) i].bars = R.bars.getSelectedId(); proc.scaletta.changed(); };
            R.trans.addItemList (Scaletta::transNames(), 1);
            R.trans.setSelectedItemIndex (juce::jmax (0, Scaletta::transIds().indexOf (c.trans)), juce::dontSendNotification);
            R.trans.onChange = [this, i, &R] { proc.scaletta.cues[(size_t) i].trans = Scaletta::transIds()[R.trans.getSelectedItemIndex()]; proc.scaletta.changed(); };
            R.info.setText (c.preset + (c.hasFx ? " - rete " + juce::String ((int) c.fx.size()) : juce::String()), juce::dontSendNotification);
            R.info.setFont (lab (10.f)); R.info.setColour (juce::Label::textColourId, C::printDim);
            R.go.onClick = [this, i] { proc.scaletta.go (i); };
            R.upd.onClick = [this, i] { auto& cs = proc.scaletta.cues; auto n = proc.scaletta.capture (cs[(size_t) i].name); n.bars = cs[(size_t) i].bars; n.trans = cs[(size_t) i].trans; cs[(size_t) i] = n; proc.scaletta.changed(); };
            R.up.onClick = [this, i] { proc.scaletta.swap (i, i - 1); };
            R.down.onClick = [this, i] { proc.scaletta.swap (i, i + 1); };
            R.del.onClick = [this, i] { proc.scaletta.removeAt (i); };
            for (auto* cc : std::initializer_list<juce::Component*> { &R.num, &R.info, &R.name, &R.bars, &R.trans, &R.go, &R.upd, &R.up, &R.down, &R.del }) R.addAndMakeVisible (*cc);
            list.addAndMakeVisible (R); rows.push_back (std::move (row));
        }
        layoutList();
    }

    void layoutList()
    {
        const int w = juce::jmax (200, view.getWidth() - view.getScrollBarThickness() - 2), h = 76;
        list.setSize (w, juce::jmax (1, (int) rows.size() * h));
        for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, (int) i * h, w, h);
    }

    MBVisualsProcessor& proc;
    juce::Label title, hint, status;
    juce::TextButton playBtn { "Play" }, nextBtn { "Avanti" }, capBtn { "Cattura scena" };
    juce::ToggleButton loopBtn;
    juce::Rectangle<int> meter;
    juce::Viewport view; juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    int shownRev = -1;
};

ScoreWindow::ScoreWindow (MBVisualsProcessor& p)
    : juce::DocumentWindow ("MBStudio91 Visuals - Scaletta", C::chassisBottom, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
{
    setContentOwned (new ScorePanel (p), false);
    setResizable (true, true); setResizeLimits (560, 420, 1600, 2000);
    setUsingNativeTitleBar (true);
    centreWithSize (680, 720);
}

//==============================================================================
/* Barra comandi */
CommandBar::CommandBar (MBVisualsProcessor& p) : proc (p)
{
    styleEditor (input); input.setFont (lab (14.f));
    input.setTextToShowWhenEmpty (U ("Scrivi un comando: tunnel, palette ambra, strobo sul 4, fx eco 60%..."), C::printDim);
    input.addListener (this); input.addKeyListener (this);
    output.setFont (lab (11.f)); output.setJustificationType (juce::Justification::topLeft);
    foot.setFont (lab (9.5f)); foot.setColour (juce::Label::textColourId, C::printDim);
    foot.setText (U ("Invio esegue - Tab completa - frecce scelgono - più comandi separati da virgola - aiuto per l'elenco - Esc chiude"), juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &input, &output, &foot }) addAndMakeVisible (*c);
    setWantsKeyboardFocus (false);
}

void CommandBar::open()
{
    input.clear(); output.setText ({}, juce::dontSendNotification); sel = 0;
    refreshSuggestions();
    input.grabKeyboardFocus();
}

void CommandBar::close()
{
    if (auto* w = getTopLevelComponent()) w->setVisible (false);
}

void CommandBar::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (C::chassisTop, 0, 0, C::chassisBottom, 0, r.getHeight(), false));
    g.fillRect (r);
    g.setColour (juce::Colours::black); g.drawRect (r, 1.f);
    // suggerimenti
    const int y0 = input.getBottom() + 6, h = 24;
    for (int i = 0; i < sugg.size(); ++i)
    {
        juce::Rectangle<int> row (12, y0 + i * h, getWidth() - 24, h - 2);
        if (i == sel) { g.setColour (C::chip); g.fillRect (row); }
        g.setColour (i == sel ? C::chipText : C::print); g.setFont (lab (12.f));
        g.drawText (sugg[i], row.reduced (8, 0), juce::Justification::centredLeft, true);
    }
}

void CommandBar::resized()
{
    auto r = getLocalBounds().reduced (12);
    input.setBounds (r.removeFromTop (36));
    foot.setBounds (r.removeFromBottom (18));
    output.setBounds (r.removeFromBottom (40));
}

void CommandBar::refreshSuggestions()
{
    sugg = suggerimentiComandi (proc, input.getText(), 8);
    if (input.isEmpty()) { juce::StringArray h; for (int i = 0; i < juce::jmin (3, history.size()); ++i) h.add (history[i]); h.addArray (sugg); sugg = h; sugg.removeDuplicates (false); while (sugg.size() > 8) sugg.remove (8); }
    sel = juce::jlimit (0, juce::jmax (0, sugg.size() - 1), sel);
    repaint();
}

void CommandBar::textEditorTextChanged (juce::TextEditor&) { sel = 0; refreshSuggestions(); }
void CommandBar::textEditorReturnKeyPressed (juce::TextEditor&) { run (input.getText()); }

bool CommandBar::keyPressed (const juce::KeyPress& k, juce::Component*)
{
    if (k == juce::KeyPress::downKey || k == juce::KeyPress::upKey)
    {
        if (input.isEmpty() && k == juce::KeyPress::upKey && ! history.isEmpty()) { input.setText (history[0], true); return true; }
        if (! sugg.isEmpty()) { sel = (sel + (k == juce::KeyPress::downKey ? 1 : -1) + sugg.size()) % sugg.size(); repaint(); }
        return true;
    }
    if (k == juce::KeyPress::tabKey && sugg[sel].isNotEmpty()) { input.setText (sugg[sel], true); input.moveCaretToEnd(); return true; }
    if (k == juce::KeyPress::escapeKey) { close(); return true; }
    return false;
}

void CommandBar::run (const juce::String& text)
{
    if (text.trim().isEmpty()) return;
    const auto r = eseguiComandi (proc, text);
    history.removeString (text); history.insert (0, text); while (history.size() > 30) history.remove (30);
    juce::String msg = r.fatto.joinIntoString (" - ");
    if (! r.errori.isEmpty()) msg += (msg.isEmpty() ? "" : " - ") + U ("non eseguito: ") + r.errori.joinIntoString (" - ");
    output.setText (msg, juce::dontSendNotification);
    output.setColour (juce::Label::textColourId, r.errori.isEmpty() ? C::ledGreen : C::ledAmber);
    if (r.errori.isEmpty() && ! r.fatto[0].startsWith ("comandi:")) { input.clear(); refreshSuggestions(); }
    else input.selectAll();
}

CommandWindow::CommandWindow (MBVisualsProcessor& p)
    : juce::DocumentWindow ("MBStudio91 Visuals - Comandi", C::chassisBottom, juce::DocumentWindow::closeButton)
{
    bar = new CommandBar (p);
    setContentOwned (bar, false);
    setUsingNativeTitleBar (true);
    setAlwaysOnTop (true);
    setResizable (true, false); setResizeLimits (480, 330, 1400, 600);
    centreWithSize (680, 340);
}

void CommandWindow::open()
{
    setVisible (true); toFront (true);
    bar->open();
}
