#include "FxChain.h"

namespace mbv
{
const std::vector<FxType>& fxTypes()
{
    static const std::vector<FxType> t {
        { "eco", "Eco", "Zoom", "Il fotogramma precedente resta e si allontana: scie, tunnel di copie",
          "vec2 q=(uv-.5)*(1.-P*.06);float a=(P-.5)*.03;q=mat2(cos(a),-sin(a),sin(a),cos(a))*q+.5;r=max(c.rgb,texture(uPrev,q).rgb*.94);", true },
        { "sfocatura", "Sfocatura", "Raggio", "Ammorbidisce l'immagine",
          "vec3 s=c.rgb;float R=1.+P*10.;for(int i=0;i<12;i++){float a=float(i)*.5236;vec2 d=vec2(cos(a),sin(a))*R*px;s+=tx(uv+d)+tx(uv+d*.5);}r=s/25.;", false },
        { "bagliore", "Bagliore", "Ampiezza", "Le parti luminose si allargano in un alone",
          "vec3 s=vec3(0);float R=3.+P*14.;for(int i=0;i<12;i++){float a=float(i)*.5236;s+=max(tx(uv+vec2(cos(a),sin(a))*R*px)-.45,0.);}r=c.rgb+s*(.35+P*.5);", false },
        { "rgb", "Separa RGB", "Distanza", "Rosso e blu si spostano dal centro (aberrazione)",
          "vec2 d=(uv-.5)*(.004+P*.03+uBeat*.01);r=vec3(tx(uv+d).r,c.g,tx(uv-d).b);", false },
        { "glitch", "Glitch", "Frequenza", "Righe che saltano di lato, di pi\xc3\xb9 sul battito",
          "float row=floor(uv.y*(12.+P*30.));float k=floor(uT*8.);float h=hash(vec2(row,k));float s=step(1.-(.12+P*.5+uBeat*.25),h)*(hash(vec2(k,row+7.))-.5)*.25;vec2 q=vec2(fract(uv.x+s),uv.y);r=s!=0.?vec3(tx(q+vec2(.008,0)).r,tx(q).g,tx(q-vec2(.008,0)).b):c.rgb;", false },
        { "onda", "Onda", "Ampiezza", "L'immagine ondeggia come sotto l'acqua",
          "vec2 q=uv+vec2(sin(uv.y*18.+uT*3.),cos(uv.x*14.+uT*2.3))*P*.025;r=tx(q);", false },
        { "contorni", "Contorni", "Spessore", "Restano solo i bordi delle forme",
          "vec2 o2=px*(1.+P*2.);float gx=lum(uv+vec2(o2.x,0))-lum(uv-vec2(o2.x,0));float gy=lum(uv+vec2(0,o2.y))-lum(uv-vec2(0,o2.y));float e=clamp(length(vec2(gx,gy))*(3.+P*8.),0.,1.);r=mix(vec3(e),c.rgb*e*2.,.6);", false },
        { "poster", "Poster", "Livelli", "Pochi livelli di colore, effetto stampa",
          "float n=floor(mix(12.,2.,P));r=floor(c.rgb*n+.5)/n;", false },
        { "crt", "Schermo CRT", "Righe", "Righe orizzontali e bordi scuri come un vecchio monitor",
          "float s=.5+.5*sin(gl_FragCoord.y*3.14159*(.5+P*.5));vec2 v=uv-.5;float vg=1.-dot(v,v)*1.8;r=c.rgb*mix(1.,s,.55)*vg*1.2;", false },
        { "pixel", "Pixel", "Grandezza", "Quadretti grandi, a mosaico",
          "float b=floor(mix(3.,48.,P));vec2 cell=b*px;r=tx((floor(uv/cell)+.5)*cell);", false },
        { "quattro", "Quattro specchi", "Zoom", "Quattro copie a specchio",
          "vec2 q=uv*2.;q=mix(fract(q),1.-fract(q),mod(floor(q),2.));q=(q-.5)*(1.-P*.5)+.5;r=tx(q);", false },
        { "gira", "Gira", "Velocit\xc3\xa0", "Tutta l'uscita ruota (sotto met\xc3\xa0 al contrario)",
          "float a=uT*(P-.5)*2.;vec2 v=(uv-.5)*vec2(uRes.x/uRes.y,1.);v=mat2(cos(a),-sin(a),sin(a),cos(a))*v;v/=vec2(uRes.x/uRes.y,1.);vec2 q=v+.5;r=tx(1.-abs(1.-mod(q,2.)));", false },
    };
    return t;
}

int fxTypeIndex (const juce::String& id)
{
    const auto& t = fxTypes();
    for (size_t i = 0; i < t.size(); ++i) if (id == t[i].id) return (int) i;
    return -1;
}

const juce::StringArray& fxModNames()
{
    static const juce::StringArray n { "fisso", "battito", "bassi", "medi", "alti", "livello" };
    return n;
}

static FxNode clean (FxNode n)
{
    n.amt = juce::jlimit (0.f, 1.f, n.amt); n.p = juce::jlimit (0.f, 1.f, n.p);
    n.mod = juce::jlimit (0, fxModNames().size() - 1, n.mod);
    return n;
}

void FxChain::set (std::vector<FxNode> n)
{
    std::vector<FxNode> ok;
    for (auto& x : n) if (fxTypeIndex (x.type) >= 0 && (int) ok.size() < maxNodes) ok.push_back (clean (x));
    { const juce::ScopedLock sl (lock); nodes = std::move (ok); }
    ++ver; ++rev;
}

bool FxChain::add (const juce::String& type, float amt)
{
    if (fxTypeIndex (type) < 0) return false;
    {
        const juce::ScopedLock sl (lock);
        if ((int) nodes.size() >= maxNodes) return false;
        FxNode n; n.type = type; n.amt = juce::jlimit (0.f, 1.f, amt);
        nodes.push_back (n);
    }
    ++ver; ++rev; return true;
}

void FxChain::remove (int i)
{
    { const juce::ScopedLock sl (lock); if (i < 0 || i >= (int) nodes.size()) return; nodes.erase (nodes.begin() + i); }
    ++ver; ++rev;
}

void FxChain::move (int from, int to)
{
    {
        const juce::ScopedLock sl (lock);
        if (from == to || from < 0 || to < 0 || from >= (int) nodes.size() || to >= (int) nodes.size()) return;
        auto n = nodes[(size_t) from]; nodes.erase (nodes.begin() + from); nodes.insert (nodes.begin() + to, n);
    }
    ++ver; ++rev;
}

void FxChain::update (int i, const FxNode& n)
{
    { const juce::ScopedLock sl (lock); if (i < 0 || i >= (int) nodes.size() || nodes[(size_t) i].type != n.type) return; nodes[(size_t) i] = clean (n); }
    ++rev;
}

juce::var FxChain::nodesToVar (const std::vector<FxNode>& n)
{
    juce::Array<juce::var> arr;
    for (auto& x : n)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", x.type); o->setProperty ("on", x.on); o->setProperty ("amt", x.amt); o->setProperty ("p", x.p);
        o->setProperty ("mod", juce::StringArray { "none", "beat", "bass", "mid", "high", "level" }[x.mod]);
        arr.add (juce::var (o));
    }
    return arr;
}

std::vector<FxNode> FxChain::nodesFromVar (const juce::var& v)
{
    std::vector<FxNode> out;
    if (auto* arr = v.getArray())
        for (auto& o : *arr)
        {
            FxNode n; n.type = o["type"].toString();
            if (fxTypeIndex (n.type) < 0) continue;
            n.on = o.hasProperty ("on") ? (bool) o["on"] : true;
            n.amt = o.hasProperty ("amt") ? (float) o["amt"] : 1.f;
            n.p = o.hasProperty ("p") ? (float) o["p"] : .5f;
            n.mod = juce::jmax (0, juce::StringArray { "none", "beat", "bass", "mid", "high", "level" }.indexOf (o["mod"].toString()));
            out.push_back (clean (n));
        }
    return out;
}

juce::var FxChain::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("bypass", bypass.load());
    o->setProperty ("nodes", nodesToVar (get()));
    return juce::var (o);
}

void FxChain::fromVar (const juce::var& v)
{
    if (v.isArray()) { set (nodesFromVar (v)); return; }
    bypass = (bool) v["bypass"];
    set (nodesFromVar (v["nodes"]));
}
}
