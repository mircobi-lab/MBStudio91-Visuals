/*  Applicazione Standalone personalizzata.
    Differenze rispetto a quella predefinita di JUCE:
    - l'ingresso audio NON è silenziato al primo avvio (il plugin ascolta BlackHole: niente loop di feedback,
      perché l'audio in uscita va alle casse e non torna in BlackHole);
    - all'avvio prova a scegliere BlackHole come ingresso predefinito, se presente;
    - MIDI: apre automaticamente tutti i dispositivi MIDI collegati (per i controller);
    - argomenti da riga di comando per i test (--preset-a N, --preset-b N, --palette N, --pixel N, --xf V, --shot FILE). */

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Comandi.h"
#include "Push2Surface.h"
#include "MBStudioLookAndFeel.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/juce_audio_plugin_client.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

class MBVStandaloneApp final : public juce::JUCEApplication
{
public:
    MBVStandaloneApp()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = juce::CharPointer_UTF8 (JucePlugin_Name);
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        o.folderName = "~/.config";
       #else
        o.folderName = "";
       #endif
        appProperties.setStorageParameters (o);
    }

    const juce::String getApplicationName() override     { return juce::CharPointer_UTF8 (JucePlugin_Name); }
    const juce::String getApplicationVersion() override  { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override           { return true; }
    void anotherInstanceStarted (const juce::String&) override {}

    void initialise (const juce::String& commandLine) override
    {
        auto* settings = appProperties.getUserSettings();
        const bool firstRun = ! settings->containsKey ("mbvFirstRunDone");
        if (firstRun)
        {
            settings->setValue ("shouldMuteInput", false);      // il plugin deve sentire l'ingresso
            settings->setValue ("mbvFirstRunDone", true);
        }
        // Ingresso preferito: BlackHole (o VB-CABLE su Windows) se c'è ed è il primo avvio
        juce::String preferredDevice;
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        const juce::AudioDeviceManager::AudioDeviceSetup* setupPtr = nullptr;
        if (firstRun)
        {
            juce::AudioDeviceManager probe;
            probe.createAudioDeviceTypes (probeTypes);
            for (auto* t : probeTypes)
            {
                t->scanForDevices();
                for (auto& n : t->getDeviceNames (true))
                    if (n.containsIgnoreCase ("BlackHole") || n.containsIgnoreCase ("CABLE Output") || n.containsIgnoreCase ("Loopback"))
                    { setup.inputDeviceName = n; setup.useDefaultInputChannels = true; setupPtr = &setup; break; }
                if (setupPtr != nullptr) break;
            }
        }

        juce::LookAndFeel::setDefaultLookAndFeel (&hardwareLook);          // finestre, menu e dialoghi nello stile MBStudio
        mainWindow = std::make_unique<juce::StandaloneFilterWindow> (getApplicationName(), mbstudio::ui::colours::chassisBottom,
                                                                     settings, false, preferredDevice, setupPtr,
                                                                     juce::Array<juce::StandalonePluginHolder::PluginInOuts>(), true);
        mainWindow->setVisible (true);
        applyCommandLine (commandLine);
    }

    // Prove del pannello Push 2 senza hardware: messaggi finti, immagini del display in PNG, conteggio dei messaggi mandati
    static void pushShot (MBVisualsProcessor& proc, const juce::File& dir)
    {
        dir.createDirectory();
        auto* s = proc.pushSurface();
        if (s == nullptr) { dir.getChildFile ("log.txt").replaceWithText ("nessun pannello Push"); return; }
        juce::StringArray log; int notes = 0, ccs = 0, sysex = 0;
        s->sendHook = [&] (const juce::MidiMessage& m) { if (m.isSysEx()) ++sysex; else if (m.isController()) ++ccs; else ++notes; };
        auto save = [&] (const juce::Image& img, const juce::String& n) { juce::PNGImageFormat f; juce::FileOutputStream o (dir.getChildFile (n)); o.setPosition (0); o.truncate(); f.writeImageToStream (img, o); };
        s->startIntroForTest();
        for (double t : { 0.5, 1.2, 2.6 }) save (s->renderIntro (t), "intro_" + juce::String (t, 1) + ".png");
        s->inject (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
        log.add ("intro chiusa dal pad: " + juce::String (s->introRunning() ? "NO" : "si") + ", preset A dopo il pad: " + juce::String (proc.apvts.getRawParameterValue ("aPreset")->load()));
        notes = ccs = sysex = 0; s->refreshNow();
        log.add ("aggiornamento completo: note " + juce::String (notes) + ", CC " + juce::String (ccs));
        auto cc = [&] (int c, int v) { s->inject (juce::MidiMessage::controllerEvent (1, c, v)); };
        auto padOn = [&] (int r, int c) { s->inject (juce::MidiMessage::noteOn (1, 36 + (7 - r) * 8 + c, (juce::uint8) 100)); s->inject (juce::MidiMessage::noteOff (1, 36 + (7 - r) * 8 + c)); };
        padOn (0, 3); log.add ("pad preset 4: deck B preset " + juce::String (proc.apvts.getRawParameterValue ("bPreset")->load()));
        padOn (4, 7); log.add ("pad palette 8: palette " + juce::String (proc.apvts.getRawParameterValue ("palette")->load()));
        padOn (5, 0); padOn (5, 1); log.add ("pad rete: nodi " + juce::String ((int) proc.fx.get().size()));
        padOn (6, 0); padOn (6, 1); log.add ("pad scaletta: scene " + juce::String ((int) proc.scaletta.cues.size()));
        padOn (7, 3); log.add ("pad buio: " + juce::String (proc.apvts.getRawParameterValue ("black")->load())); padOn (7, 3);
        cc (71, 5); log.add ("rotativo 1 MIX +5: crossfader " + juce::String (proc.apvts.getRawParameterValue ("xf")->load(), 3));
        cc (14, 10); log.add ("rotativo Tempo +10: BPM " + juce::String (proc.apvts.getRawParameterValue ("bpm")->load(), 2) + ", clock " + juce::String (proc.apvts.getRawParameterValue ("clockSrc")->load()));
        cc (1, 127); log.add ("striscia in alto: crossfader " + juce::String (proc.apvts.getRawParameterValue ("xf")->load(), 2));
        cc (41, 127); log.add ("colonna 1/16t (3a dall'alto): strobo velocita " + juce::String (proc.apvts.getRawParameterValue ("strobeRate")->load()));
        for (int p = 0; p < 8; ++p) { cc (102 + p, 127); cc (102 + p, 0); save (s->renderPage(), "pagina_" + juce::String (p) + ".png"); }
        cc (110, 127); log.add ("tasto Device: pagina " + juce::String (s->currentPage()));
        cc (59, 127); log.add ("User: " + s->status()); cc (59, 127); log.add ("User di nuovo: " + s->status());
        dir.getChildFile ("log.txt").replaceWithText (log.joinIntoString ("\n"));
        s->sendHook = nullptr;
    }

    void applyCommandLine (const juce::String& cmd)
    {
        auto args = juce::StringArray::fromTokens (cmd, true);
        auto* proc = dynamic_cast<MBVisualsProcessor*> (mainWindow->getAudioProcessor());
        if (proc == nullptr) return;
        auto set = [proc] (const juce::String& id, float v) { if (auto* p = proc->apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        for (int i = 0; i + 1 < args.size(); ++i)
        {
            const auto a = args[i], v = args[i + 1].unquoted();
            if (a == "--preset-a") set (mbv::ids::deck (0, mbv::ids::preset), v.getFloatValue());
            else if (a == "--preset-b") set (mbv::ids::deck (1, mbv::ids::preset), v.getFloatValue());
            else if (a == "--palette") set (mbv::ids::palette, v.getFloatValue());
            else if (a == "--pixel") set (mbv::ids::pixel, v.getFloatValue());
            else if (a == "--xf") set (mbv::ids::xf, v.getFloatValue());
            else if (a == "--mode") set (mbv::ids::mode, v.getFloatValue());
            else if (a == "--feedback") set (mbv::ids::feedback, v.getFloatValue());
            else if (a == "--test-tone") proc->testTone = true;
            else if (a == "--show-lights") juce::Timer::callAfterDelay (500, [proc] { if (auto* ed = dynamic_cast<MBVisualsEditor*> (proc->getActiveEditor())) ed->showLights(); });
            else if (a == "--comandi") juce::Timer::callAfterDelay (1500, [proc, v] { auto r = mbv::eseguiComandi (*proc, v); DBG ("comandi: " << r.fatto.joinIntoString (" | ") << " / errori: " << r.errori.joinIntoString (" | ")); });
            else if (a == "--show-rete") juce::Timer::callAfterDelay (600, [proc] { if (auto* ed = dynamic_cast<MBVisualsEditor*> (proc->getActiveEditor())) ed->showFx(); });
            else if (a == "--show-scaletta") juce::Timer::callAfterDelay (600, [proc] { if (auto* ed = dynamic_cast<MBVisualsEditor*> (proc->getActiveEditor())) ed->showScore(); });
            else if (a == "--show-comandi") juce::Timer::callAfterDelay (600, [proc] { if (auto* ed = dynamic_cast<MBVisualsEditor*> (proc->getActiveEditor())) ed->showCommands(); });
            else if (a == "--push-shot") juce::Timer::callAfterDelay (3500, [proc, v] { pushShot (*proc, juce::File (v)); });
            else if (a == "--lights") { juce::String err; if (! proc->lights.loadJson (juce::File (v).loadFileAsString(), err)) { DBG ("patch luci: " << err); } }
        }
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr) mainWindow->pluginHolder->savePluginState();
        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            juce::Timer::callAfterDelay (100, [] { if (auto app = JUCEApplicationBase::getInstance()) app->systemRequestedQuit(); });
        else
            quit();
    }

private:
    juce::ApplicationProperties appProperties;
    juce::OwnedArray<juce::AudioIODeviceType> probeTypes;
    mbstudio::ui::HardwareLookAndFeel hardwareLook;
    std::unique_ptr<juce::StandaloneFilterWindow> mainWindow;
};

JUCE_CREATE_APPLICATION_DEFINE (MBVStandaloneApp)
