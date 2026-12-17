#pragma once
#include <juce_gui_extra/juce_gui_extra.h>

class MBVisualsProcessor;

/*  Finestre "Rete effetti" e "Scaletta" e barra "Comandi" (Ctrl/Cmd+K): le stesse funzioni di MBVX web. */
class FxWindow : public juce::DocumentWindow
{
public:
    explicit FxWindow (MBVisualsProcessor&);
    void closeButtonPressed() override { setVisible (false); }
};

class ScoreWindow : public juce::DocumentWindow
{
public:
    explicit ScoreWindow (MBVisualsProcessor&);
    void closeButtonPressed() override { setVisible (false); }
};

// Barra comandi (in una finestra sempre in primo piano: sopra il palco OpenGL un componente non si vedrebbe)
class CommandBar : public juce::Component, private juce::TextEditor::Listener, private juce::KeyListener
{
public:
    explicit CommandBar (MBVisualsProcessor&);
    void open();
    void close();
    void paint (juce::Graphics&) override;
    void resized() override;
    using juce::Component::keyPressed;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;     // frecce e Tab nel campo di testo

private:
    void textEditorTextChanged (juce::TextEditor&) override;
    void textEditorReturnKeyPressed (juce::TextEditor&) override;
    void textEditorEscapeKeyPressed (juce::TextEditor&) override { close(); }
    void refreshSuggestions();
    void run (const juce::String&);

    MBVisualsProcessor& proc;
    juce::TextEditor input;
    juce::Label output, foot;
    juce::StringArray sugg, history;
    int sel = 0;
};

class CommandWindow : public juce::DocumentWindow
{
public:
    explicit CommandWindow (MBVisualsProcessor&);
    void open();
    void closeButtonPressed() override { setVisible (false); }
private:
    CommandBar* bar = nullptr;
};
