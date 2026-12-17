#include "Scaletta.h"
#include "PluginProcessor.h"

namespace mbv
{
void setPlain (juce::AudioProcessorValueTreeState& s, const juce::String& id, float v)
{
    if (auto* p = s.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
}
float getPlain (juce::AudioProcessorValueTreeState& s, const juce::String& id)
{
    if (auto* p = s.getRawParameterValue (id)) return p->load();
    return 0.f;
}

const juce::Array<int>& Scaletta::barChoices()      { static const juce::Array<int> b { 1, 2, 4, 8, 16, 32, 64 }; return b; }
const juce::StringArray& Scaletta::transIds()       { static const juce::StringArray t { "cut", "b1", "b4", "b8", "b16" }; return t; }
const juce::StringArray& Scaletta::transNames()
{
    static const juce::StringArray t { "Taglio", "Sfuma 1 battito", "Sfuma 1 battuta", "Sfuma 2 battute", "Sfuma 4 battute" };
    return t;
}

int Scaletta::visibleDeck() const
{
    if (proc.engine.uiXfRunning.load()) return proc.engine.uiXfTarget.load() ? 1 : 0;
    return getPlain (proc.apvts, ids::xf) < .5f ? 0 : 1;
}

Cue Scaletta::capture (const juce::String& name) const
{
    auto& s = proc.apvts; const int d = visibleDeck();
    Cue c;
    c.preset = proc.library.get ((int) getPlain (s, ids::deck (d, ids::preset))).name;
    c.name = name.isNotEmpty() ? name : c.preset;
    c.p1 = getPlain (s, ids::deck (d, ids::p1)); c.p2 = getPlain (s, ids::deck (d, ids::p2));
    c.speed = getPlain (s, ids::deck (d, ids::speed)); c.react = getPlain (s, ids::deck (d, ids::reactDeck));
    c.palette = (int) getPlain (s, ids::palette); c.hue = getPlain (s, ids::hue); c.kaleido = getPlain (s, ids::kaleido);
    c.kalGrid = (int) getPlain (s, ids::kalGrid); c.feedback = getPlain (s, ids::feedback); c.zoom = getPlain (s, ids::zoom);
    c.mirror = getPlain (s, ids::mirror) > .5f; c.invert = getPlain (s, ids::invert) > .5f;
    c.fx = proc.fx.get(); c.hasFx = ! c.fx.empty();
    return c;
}

void Scaletta::removeAt (int i)
{
    if (i < 0 || i >= (int) cues.size()) return;
    cues.erase (cues.begin() + i);
    if (idx == i) idx = -1; else if (idx > i) --idx;
    if (cues.empty()) { isPlaying = false; idx = -1; }
    prepared = pendingShow = -1; proc.engine.cancelSchedule();
    changed();
}

void Scaletta::swap (int i, int j)
{
    if (i < 0 || j < 0 || i >= (int) cues.size() || j >= (int) cues.size()) return;
    std::swap (cues[(size_t) i], cues[(size_t) j]);
    if (idx == i) idx = j; else if (idx == j) idx = i;
    prepared = pendingShow = -1; proc.engine.cancelSchedule();
    changed();
}

void Scaletta::prepare (int i, int d)
{
    const auto& c = cues[(size_t) i];
    auto& s = proc.apvts;
    const int pi = proc.library.indexOf (c.preset);
    if (pi >= 0)
    {
        if (proc.customCode (d).isNotEmpty()) proc.setCustomCode (d, {});
        setPlain (s, ids::deck (d, ids::preset), (float) pi);
    }
    setPlain (s, ids::deck (d, ids::p1), c.p1); setPlain (s, ids::deck (d, ids::p2), c.p2);
    setPlain (s, ids::deck (d, ids::speed), c.speed); setPlain (s, ids::deck (d, ids::reactDeck), c.react);
    prepared = i; prepDeck = d;
}

void Scaletta::applyMix (const Cue& c)
{
    auto& s = proc.apvts;
    setPlain (s, ids::palette, (float) c.palette); setPlain (s, ids::hue, c.hue); setPlain (s, ids::kaleido, c.kaleido);
    setPlain (s, ids::kalGrid, (float) c.kalGrid); setPlain (s, ids::feedback, c.feedback); setPlain (s, ids::zoom, c.zoom);
    setPlain (s, ids::mirror, c.mirror ? 1.f : 0.f); setPlain (s, ids::invert, c.invert ? 1.f : 0.f);
    if (c.hasFx) proc.fx.set (c.fx);
}

double Scaletta::fadeSeconds (const Cue& c) const
{
    const int beats = juce::StringArray { "0", "1", "4", "8", "16" }[juce::jmax (0, transIds().indexOf (c.trans))].getIntValue();
    return beats * 60.0 / juce::jmax (40.f, proc.engine.uiBpm.load());
}

bool Scaletta::go (int i)
{
    if (cues.empty()) return false;
    i = ((i % (int) cues.size()) + (int) cues.size()) % (int) cues.size();
    const int d = (prepared == i && prepDeck >= 0) ? prepDeck : 1 - visibleDeck();
    if (prepared != i) prepare (i, d);
    const auto& c = cues[(size_t) i];
    applyMix (c);
    proc.engine.scheduleGo (d, -1e12, fadeSeconds (c), ++nextId);   // scatta al prossimo fotogramma
    idx = i; prepared = prepDeck = pendingShow = -1;
    endBar = std::floor (proc.engine.uiVb.load() / 4 + 1e-6) + c.bars;
    changed();
    return true;
}

void Scaletta::play (bool on)
{
    isPlaying = on && ! cues.empty();
    if (! isPlaying) { proc.engine.cancelSchedule(); pendingShow = prepared = -1; }
    else if (idx < 0 || idx >= (int) cues.size()) go (0);
    else endBar = std::floor (proc.engine.uiVb.load() / 4 + 1e-6) + cues[(size_t) idx].bars;
    changed();
}

bool Scaletta::next()
{
    const int n = nextIndex();
    return n >= 0 && go (n);
}

void Scaletta::tick()
{
    // lo scatto programmato è avvenuto: si applicano gli effetti del mix della scena nuova
    if (pendingShow >= 0 && proc.engine.schedFired.load() == pendingId)
    {
        if (pendingShow < (int) cues.size())
        {
            const auto& c = cues[(size_t) pendingShow];
            applyMix (c);
            idx = pendingShow; endBar += c.bars; prepared = prepDeck = -1;
            changed();
        }
        pendingShow = -1;
    }
    if (! isPlaying || idx < 0 || pendingShow >= 0) return;
    const double vb = proc.engine.uiVb.load();
    const int n = nextIndex();
    if (n < 0) { if (vb / 4 >= endBar) { isPlaying = false; changed(); } return; }
    if (vb >= endBar * 4 - 1)
    {
        const int d = 1 - visibleDeck();
        prepare (n, d);
        pendingId = ++nextId;
        proc.engine.scheduleGo (d, endBar * 4, fadeSeconds (cues[(size_t) n]), pendingId);
        pendingShow = n;
    }
}

float Scaletta::progress() const
{
    if (idx < 0 || idx >= (int) cues.size()) return 0;
    const int bars = cues[(size_t) idx].bars;
    return (float) juce::jlimit (0.0, 1.0, 1.0 - (endBar - proc.engine.uiVb.load() / 4) / bars);
}

juce::String Scaletta::status() const
{
    if (cues.empty()) return "Scaletta vuota: imposta un deck e premi Cattura scena";
    if (idx < 0 || idx >= (int) cues.size()) return "Pronta: premi Play o Vai su una scena";
    const auto& c = cues[(size_t) idx];
    const int bar = juce::jlimit (1, c.bars, (int) std::floor (progress() * c.bars) + 1);
    return "Scena " + juce::String (idx + 1) + "/" + juce::String ((int) cues.size()) + " - " + c.name
           + " - battuta " + juce::String (bar) + " di " + juce::String (c.bars) + (isPlaying ? "" : " (ferma)");
}

juce::var Scaletta::toVar() const
{
    juce::Array<juce::var> arr;
    for (auto& c : cues)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", c.name); o->setProperty ("preset", c.preset);
        o->setProperty ("p1", c.p1); o->setProperty ("p2", c.p2); o->setProperty ("speed", c.speed); o->setProperty ("react", c.react);
        o->setProperty ("palette", c.palette); o->setProperty ("hue", c.hue); o->setProperty ("kaleido", c.kaleido);
        o->setProperty ("kalGrid", juce::Array<juce::var> { 1, 2, 4, 8 }[c.kalGrid]);
        o->setProperty ("feedback", c.feedback); o->setProperty ("zoom", c.zoom); o->setProperty ("mirror", c.mirror); o->setProperty ("invert", c.invert);
        if (c.hasFx) o->setProperty ("fx", FxChain::nodesToVar (c.fx));
        o->setProperty ("bars", c.bars); o->setProperty ("trans", c.trans);
        arr.add (juce::var (o));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("cues", arr); root->setProperty ("loop", loop);
    return juce::var (root);
}

void Scaletta::fromVar (const juce::var& v)
{
    cues.clear(); isPlaying = false; idx = prepared = pendingShow = -1;
    loop = v.hasProperty ("loop") ? (bool) v["loop"] : true;
    if (auto* arr = v["cues"].getArray())
        for (auto& o : *arr)
        {
            Cue c;
            auto num = [&] (const char* k, float def, float lo, float hi) { return o.hasProperty (k) ? juce::jlimit (lo, hi, (float) o[k]) : def; };
            c.preset = o["preset"].toString(); c.name = o.hasProperty ("name") ? o["name"].toString().substring (0, 40) : c.preset;
            c.p1 = num ("p1", .5f, 0, 1); c.p2 = num ("p2", .5f, 0, 1); c.speed = num ("speed", 1, 0, 4); c.react = num ("react", 1, 0, 2);
            c.palette = (int) num ("palette", 0, 0, 9); c.hue = num ("hue", 0, 0, 360); c.kaleido = num ("kaleido", 0, 0, 12);
            c.kalGrid = juce::jmax (0, juce::Array<int> { 1, 2, 4, 8 }.indexOf ((int) o["kalGrid"]));
            c.feedback = num ("feedback", 0, 0, 1); c.zoom = num ("zoom", 0, 0, 1); c.mirror = (bool) o["mirror"]; c.invert = (bool) o["invert"];
            c.hasFx = o["fx"].isArray(); if (c.hasFx) c.fx = FxChain::nodesFromVar (o["fx"]);
            c.bars = barChoices().contains ((int) o["bars"]) ? (int) o["bars"] : 8;
            c.trans = transIds().contains (o["trans"].toString()) ? o["trans"].toString() : "b4";
            if (c.preset.isNotEmpty() && cues.size() < 99) cues.push_back (c);
        }
    changed();
}
}
