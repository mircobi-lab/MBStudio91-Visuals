#include "Comandi.h"
#include "PluginProcessor.h"
#include "Scaletta.h"
#include <regex>
#include <cctype>

namespace mbv
{
namespace
{
    // minuscole, senza accenti, solo lettere/cifre e % . / + -
    std::string norm (const juce::String& in)
    {
        juce::String s = in.toLowerCase();
        const char* from[] = { "\xc3\xa0", "\xc3\xa1", "\xc3\xa8", "\xc3\xa9", "\xc3\xac", "\xc3\xad", "\xc3\xb2", "\xc3\xb3", "\xc3\xb9", "\xc3\xba" };
        const char* to[]   = { "a", "a", "e", "e", "i", "i", "o", "o", "u", "u" };
        for (int i = 0; i < 10; ++i) s = s.replace (juce::String::fromUTF8 (from[i]), to[i]);
        std::string out;
        for (auto c : s.toStdString())
        {
            const unsigned char u = (unsigned char) c;
            out += (std::isalnum (u) || c == '%' || c == '.' || c == '/' || c == '+' || c == '-' || c == '\n' || c == ',' || c == ';') ? c : ' ';
        }
        // spazi multipli -> uno, niente spazi ai bordi
        std::string r; bool sp = false;
        for (char c : out) { if (c == ' ') { if (! r.empty()) sp = true; } else { if (sp) r += ' '; sp = false; r += c; } }
        return r;
    }

    juce::String fuzzyPick (const std::string& q, const juce::StringArray& names)
    {
        if (q.empty()) return {};
        juce::String best; double bestS = 0;
        const auto qw = juce::StringArray::fromTokens (juce::String (q), " ", "");
        for (auto& name : names)
        {
            const auto nn = norm (name); double s = 0;
            if (nn == q) s = 100;
            else if (nn.rfind (q, 0) == 0) s = 80 - nn.size() * .1;
            else if (nn.find (q) != std::string::npos) s = 60 - nn.size() * .1;
            else
            {
                const auto nw = juce::StringArray::fromTokens (juce::String (nn), " ", "");
                int hit = 0;
                for (auto& w : qw) if (w.length() > 1) for (auto& x : nw) if (x.startsWith (w) || w.startsWith (x)) { ++hit; break; }
                if (hit) s = 20 + 30.0 * hit / juce::jmax (qw.size(), nw.size());
            }
            if (s > bestS) { bestS = s; best = name; }
        }
        return bestS >= 30 ? best : juce::String();
    }

    bool match (const std::string& s, const char* re, std::smatch& m) { return std::regex_match (s, m, std::regex (re)); }
    bool match (const std::string& s, const char* re) { return std::regex_match (s, std::regex (re)); }

    struct Fail { juce::String msg; };
    [[noreturn]] void fail (const juce::String& m) { throw Fail { m }; }

    juce::String U (const char* s) { return juce::String::fromUTF8 (s); }

    // valore scritto -> valore del parametro (percentuale della corsa, oppure 0..1 per i cursori 0..1 scritti in centesimi)
    float parseValue (juce::RangedAudioParameter& p, const std::string& txt)
    {
        const auto r = p.getNormalisableRange();
        juce::String t (txt); t = t.replace (",", ".");
        float v;
        if (t.endsWith ("%")) v = r.start + (r.end - r.start) * t.dropLastCharacters (1).getFloatValue() / 100.f;
        else { v = t.getFloatValue(); if (r.end <= 1.f && r.start >= 0.f && v > 1.f) v /= 100.f; }
        return juce::jlimit (r.start, r.end, v);
    }

    juce::String setParam (MBVisualsProcessor& p, const juce::String& id, const std::string& value)
    {
        auto* rp = p.apvts.getParameter (id);
        if (rp == nullptr) fail ("controllo sconosciuto: " + id);
        const float v = parseValue (*rp, value);
        if (id == ids::xf) p.engine.stopXf();
        rp->setValueNotifyingHost (rp->convertTo0to1 (v));
        return rp->getName (40) + ": " + rp->getCurrentValueAsText();
    }

    void toggle (MBVisualsProcessor& p, const juce::String& id, const std::string& w)
    {
        bool v;
        if (match (w, "on|acceso|accendi|si")) v = true;
        else if (match (w, "off|spento|spegni|no")) v = false;
        else v = getPlain (p.apvts, id) < .5f;
        setPlain (p.apvts, id, v ? 1.f : 0.f);
    }

    int visibleDeck (MBVisualsProcessor& p)
    {
        if (p.engine.uiXfRunning.load()) return p.engine.uiXfTarget.load() ? 1 : 0;
        return getPlain (p.apvts, ids::xf) < .5f ? 0 : 1;
    }

    juce::String loadPreset (MBVisualsProcessor& p, int deck, const std::string& name, bool fade)
    {
        const auto pick = fuzzyPick (name, p.library.names());
        if (pick.isEmpty()) fail ("preset \"" + juce::String (name) + "\" non trovato");
        const int d = deck < 0 ? 1 - visibleDeck (p) : deck;
        if (p.customCode (d).isNotEmpty()) p.setCustomCode (d, {});
        setPlain (p.apvts, ids::deck (d, ids::preset), (float) p.library.indexOf (pick));
        if (deck < 0 && fade) p.engine.goTo (d);
        return pick + " sul deck " + (d ? "B" : "A") + (deck < 0 && fade ? ", sfumo" : "");
    }

    juce::String clause (MBVisualsProcessor& p, const std::string& c)
    {
        std::smatch m;
        if (match (c, "aiuto|help|\\?|comandi")) return "comandi: " + esempiComandi().joinIntoString (" | ");

        if (match (c, "(?:deck )?([ab]) (.+)", m))
        {
            const int d = m[1] == "a" ? 0 : 1; const std::string rest = m[2];
            std::smatch pm;
            if (match (rest, "(velocita|speed|param ?1|p1|param ?2|p2|reattivita|react|rotazione|spin) (-?[0-9.,]+%?)", pm))
            {
                const std::string k = pm[1];
                const char* id = k == "velocita" || k == "speed" ? ids::speed : (k.find ('1') != std::string::npos ? ids::p1 : k.find ('2') != std::string::npos ? ids::p2
                               : k == "rotazione" ? ids::rot : k == "spin" ? ids::spin : ids::reactDeck);
                return setParam (p, ids::deck (d, id), pm[2]);
            }
            return loadPreset (p, d, std::regex_replace (rest, std::regex ("^preset "), ""), false);
        }
        if (match (c, "(?:vai|passa|sfuma|crossfade|xf) ?(?:a|su|verso|al deck|deck)? ?([ab])", m) || match (c, "([ab])", m))
        { p.engine.goTo (m[1] == "a" ? 0 : 1); return "sfumo verso " + juce::String (m[1].str()).toUpperCase(); }
        if (match (c, "taglia ?(?:a|su)? ?([ab])", m))
        { p.engine.stopXf(); setPlain (p.apvts, ids::xf, m[1] == "a" ? 0.f : 1.f); return "taglio su " + juce::String (m[1].str()).toUpperCase(); }

        static const std::map<std::string, int> pal { { "orig", 0 }, { "originale", 0 }, { "normale", 0 }, { "verde", 1 }, { "blu", 2 }, { "ciano", 2 },
            { "mono", 3 }, { "grigio", 3 }, { "biancoenero", 3 }, { "1bit", 4 }, { "1-bit", 4 }, { "2bit", 5 }, { "2-bit", 5 }, { "4bit", 6 }, { "4-bit", 6 },
            { "ambra", 7 }, { "pantone", 8 }, { "monocolore", 9 } };
        {
            std::string k = c; bool isPal = false;
            if (match (c, "(?:palette|colori?) (.+)", m)) { k = std::regex_replace (m[1].str(), std::regex (" "), ""); isPal = true; }
            auto it = pal.find (k);
            if (it != pal.end()) { setPlain (p.apvts, ids::palette, (float) it->second); return "palette " + paletteNames()[it->second]; }
            if (isPal) fail ("palette \"" + juce::String (m[1].str()) + "\" non trovata");
        }
        if (match (c, "strobo(?: (.*))?", m))
        {
            std::string w = std::regex_replace (m[1].str(), std::regex ("^(sul|sui|ogni|a|al) "), "");
            w = std::regex_replace (w, std::regex (" per beat$"), "");
            static const std::map<std::string, int> rates { { "1", 0 }, { "beat", 0 }, { "battito", 0 }, { "quarti", 0 }, { "2", 1 }, { "1/8", 1 }, { "ottavi", 1 },
                { "4", 2 }, { "1/16", 2 }, { "sedicesimi", 2 }, { "battuta", 3 } };
            auto it = rates.find (w);
            if (it != rates.end()) { setPlain (p.apvts, ids::strobeRate, (float) it->second); setPlain (p.apvts, ids::strobe, 1); return "strobo acceso, " + strobeNames()[it->second]; }
            toggle (p, ids::strobe, w); return getPlain (p.apvts, ids::strobe) > .5f ? "strobo acceso" : "strobo spento";
        }
        if (match (c, "(buio|black|inverti|specchio)(?: (\\w+))?", m))
        {
            const std::string k = m[1];
            const char* id = k == "inverti" ? ids::invert : k == "specchio" ? ids::mirror : ids::black;
            toggle (p, id, m[2]); return juce::String (k) + (getPlain (p.apvts, id) > .5f ? " acceso" : " spento");
        }
        if (match (c, "luce|riaccendi")) { setPlain (p.apvts, ids::black, 0); return "buio spento"; }
        if (c == "tap") { p.engine.tap(); return "tap"; }
        if (match (c, "auto bpm|bpm auto|auto")) { setPlain (p.apvts, ids::clockSrc, 1); return "BPM dall'audio"; }
        if (match (c, "bpm ([0-9.,]+)", m))
        {
            setPlain (p.apvts, ids::clockSrc, 2);
            return setParam (p, ids::bpm, m[1]);
        }
        if (match (c, "(raddoppia|x2|dimezza|/2)(?: bpm)?", m))
        {
            const bool up = m[1] == "raddoppia" || m[1] == "x2";
            const float b = juce::jlimit (40.f, 240.f, p.engine.uiBpm.load() * (up ? 2.f : .5f));
            setPlain (p.apvts, ids::clockSrc, 2); setPlain (p.apvts, ids::bpm, b);
            return "BPM " + juce::String (b, 1);
        }
        if (match (c, "primo|uno|downbeat")) { p.engine.downbeat(); return "primo battito"; }
        if (match (c, "(?:fusione|mix|modo) (.+)", m))
        {
            juce::StringArray keys { "dissolvenza", "somma", "schermo", "moltiplica", "differenza", "luma", "nessuna", "taglio" };
            const auto k = fuzzyPick (m[1], keys);
            if (k.isEmpty()) fail ("fusione \"" + juce::String (m[1].str()) + "\" non trovata");
            const int idx = k == "taglio" ? 6 : keys.indexOf (k);
            setPlain (p.apvts, ids::mode, (float) idx); return "Fusione: " + modeNames()[idx];
        }
        if (match (c, "(scia|feedback|tinta|hue|zoom|caleido|kaleido|master|luminosita|crossfader|xf|transizione|pixel) (-?[0-9.,]+%?|off)", m))
        {
            static const std::map<std::string, const char*> k { { "scia", ids::feedback }, { "feedback", ids::feedback }, { "tinta", ids::hue }, { "hue", ids::hue },
                { "zoom", ids::zoom }, { "caleido", ids::kaleido }, { "kaleido", ids::kaleido }, { "master", ids::master }, { "luminosita", ids::master },
                { "crossfader", ids::xf }, { "xf", ids::xf }, { "transizione", ids::xfTime }, { "pixel", ids::pixel } };
            return setParam (p, k.at (m[1]), m[2] == "off" ? "0" : m[2].str());
        }
        // rete effetti
        if (match (c, "(?:fx|effetto|effetti|rete) (svuota|pulisci|vuota|off|on|esclud\\w*|includ\\w*)", m))
        {
            const std::string w = m[1];
            if (w == "svuota" || w == "pulisci" || w == "vuota") { p.fx.clear(); return "rete svuotata"; }
            p.fx.bypass = (w == "off" || w.rfind ("esclud", 0) == 0); p.fx.set (p.fx.get());
            return p.fx.bypass ? "rete esclusa" : "rete attiva";
        }
        if (match (c, "(?:fx|effetto|aggiungi|nodo) (.+?)(?: ([0-9.,]+%?))?", m))
        {
            juce::StringArray names; for (auto& t : fxTypes()) { names.add (t.id); names.add (U (t.name)); }
            const auto pick = fuzzyPick (m[1], names);
            juce::String type;
            for (auto& t : fxTypes()) if (pick == t.id || pick == U (t.name)) type = t.id;
            if (type.isEmpty()) fail ("effetto \"" + juce::String (m[1].str()) + "\" non trovato");
            float amt = 1;
            if (m[2].matched) { juce::String a (m[2].str()); a = a.replace (",", "."); amt = a.getFloatValue(); if (a.endsWith ("%") || amt > 1) amt /= 100; }
            amt = juce::jlimit (0.f, 1.f, amt);
            auto nodes = p.fx.get(); p.fx.bypass = false;
            const auto& T = fxTypes()[(size_t) fxTypeIndex (type)];
            for (int i = 0; i < (int) nodes.size(); ++i)
                if (nodes[(size_t) i].type == type) { auto n = nodes[(size_t) i]; n.on = true; n.amt = amt; p.fx.update (i, n); return U (T.name) + " a " + juce::String (juce::roundToInt (amt * 100)) + "%"; }
            if (! p.fx.add (type, amt)) fail ("la rete arriva a 12 nodi");
            return "nodo " + U (T.name) + " aggiunto";
        }
        if (match (c, "(?:togli|rimuovi|spegni) (.+)", m))
        {
            const auto nodes = p.fx.get();
            for (int i = 0; i < (int) nodes.size(); ++i)
            {
                const auto& T = fxTypes()[(size_t) fxTypeIndex (nodes[(size_t) i].type)];
                const auto nn = norm (U (T.name)); const std::string w = m[1];
                if (nn.rfind (w, 0) == 0 || std::string (T.id).rfind (w, 0) == 0) { p.fx.remove (i); return "tolto " + U (T.name); }
            }
            fail ("nessun nodo \"" + juce::String (m[1].str()) + "\" nella rete");
        }
        // scaletta
        if (match (c, "(cattura|salva) scena")) { p.scaletta.add (p.scaletta.capture()); return "scena " + juce::String ((int) p.scaletta.cues.size()) + " catturata"; }
        if (match (c, "(?:scena|cue) ([0-9]+)", m)) { if (! p.scaletta.go (std::stoi (m[1]) - 1)) fail (U ("la scaletta è vuota")); return "scena " + juce::String (m[1].str()); }
        if (match (c, "(?:scena|cue|scaletta) (?:avanti|prossima|successiva|next)")) { if (! p.scaletta.next()) fail ("nessuna scena successiva"); return "scena " + juce::String (p.scaletta.current() + 1); }
        if (match (c, "scaletta (play|via|parti|avvia|stop|ferma)", m))
        {
            if (p.scaletta.cues.empty()) fail (U ("la scaletta è vuota"));
            const std::string w = m[1]; p.scaletta.play (! (w == "stop" || w == "ferma"));
            return p.scaletta.playing() ? "scaletta in riproduzione" : "scaletta ferma";
        }
        if (match (c, "proietta|proiettore|schermo intero|fullscreen"))
        {
            const bool open = p.projectorOpen();
            p.showProjector (open ? -1 : juce::jmax (0, p.projectorDisplay()));
            return open ? "proiettore chiuso" : "proiettore acceso";
        }
        // ultimo tentativo: un nome di preset da solo
        const auto name = std::regex_replace (c, std::regex ("^(preset|carica) "), "");
        if (fuzzyPick (name, p.library.names()).isNotEmpty()) return loadPreset (p, -1, name, true);
        fail ("non ho capito \"" + juce::String (c) + "\"");
    }
}

const juce::StringArray& esempiComandi()
{
    static const juce::StringArray e {
        U ("tunnel · carica il preset sul deck nascosto e sfuma"),
        U ("a plasma · b frattale julia · deck a velocità 2 · b param1 30%"),
        U ("vai a b · taglia a a · crossfader 50%"),
        U ("palette ambra · verde · 1-bit · bianco e nero · monocolore"),
        U ("strobo · strobo sul 4 · strobo off · buio · inverti · specchio"),
        U ("scia 40% · tinta 120 · zoom 30% · caleido 6 · master 80% · pixel 4"),
        U ("fusione somma · transizione 2"),
        U ("bpm 128 · tap · auto bpm · raddoppia bpm · dimezza bpm"),
        U ("fx eco 70% · fx bagliore · togli eco · fx svuota · fx off"),
        U ("scena 3 · scena avanti · scaletta play · scaletta stop · cattura scena"),
        U ("proietta") };
    return e;
}

ComandoEsito eseguiComandi (MBVisualsProcessor& p, const juce::String& testo)
{
    ComandoEsito out;
    juce::String t = testo.toLowerCase().replace ("bianco e nero", "biancoenero").replace ("luma key", "luma");
    const std::string all = norm (t);
    // separatori: virgola, punto e virgola, a capo, " e ", " poi "
    const std::string sep = std::regex_replace (all, std::regex ("\\s*(?:[,;\\n]|\\bpoi\\b|\\be\\b)\\s*"), "|");
    for (auto& part : juce::StringArray::fromTokens (juce::String (sep), "|", ""))
    {
        const auto c = part.trim().toStdString(); if (c.empty()) continue;
        try { out.fatto.add (clause (p, c)); }
        catch (const Fail& f) { out.errori.add (f.msg); }
        catch (const std::exception& e) { out.errori.add (e.what()); }
    }
    if (out.fatto.isEmpty() && out.errori.isEmpty()) out.errori.add ("nessun comando");
    return out;
}

juce::StringArray suggerimentiComandi (MBVisualsProcessor& p, const juce::String& testo, int max)
{
    juce::StringArray out;
    const std::string q = norm (testo);
    auto lastSep = q.find_last_of (",;");
    std::string base = lastSep == std::string::npos ? "" : q.substr (0, lastSep + 1) + " ";
    std::string last = lastSep == std::string::npos ? q : q.substr (lastSep + 1);
    while (! last.empty() && last[0] == ' ') last.erase (0, 1);
    if (last.empty())
    {
        for (auto& e : esempiComandi()) out.add (juce::String (base) + e.upToFirstOccurrenceOf (U (" · "), false, false));
        return out;
    }
    std::smatch m; std::string pre, key = last;
    if (std::regex_match (last, m, std::regex ("((?:deck )?[ab] )(.*)"))) { pre = m[1]; key = m[2]; }
    key = std::regex_replace (key, std::regex ("^(preset|carica|fx|effetto|aggiungi) "), "");
    for (auto& n : p.library.names()) if (out.size() < max && norm (n).find (key) != std::string::npos) out.add (juce::String (base + pre) + n.toLowerCase());
    for (auto& t : fxTypes()) if (out.size() < max && norm (U (t.name)).find (key) != std::string::npos) out.add (juce::String (base) + "fx " + U (t.name).toLowerCase());
    for (auto& e : esempiComandi())
        for (auto& h : juce::StringArray::fromTokens (e.replace (U (" · "), "|"), "|", ""))
            if (out.size() < max && norm (h).rfind (last, 0) == 0) out.addIfNotAlreadyThere (juce::String (base) + h.trim());
    return out;
}
}
