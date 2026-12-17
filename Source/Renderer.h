#pragma once
#include <juce_opengl/juce_opengl.h>
#include <set>
#include <array>
#include "VisualEngine.h"
#include "ShaderLibrary.h"
#include "LightsEngine.h"
#include "FxChain.h"
#include "VideoSource.h"

/*  Rendering OpenGL 3.2 core (GLSL 1.50): due deck su FBO a risoluzione ridotta, mix + palette su un
    buffer "a pixel grossi" (dimensione Pixel), ingrandimento NEAREST a schermo. Tutto gira sul thread GL
    di JUCE; il resto del plugin parla con il renderer tramite atomici e una sezione critica per le stringhe. */
class Renderer : public juce::OpenGLRenderer
{
public:
    Renderer (juce::AudioProcessorValueTreeState& apvts, VisualEngine& engine, LightsEngine& lights, mbv::FxChain& fx);
    ~Renderer() override;

    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    void attachTo (juce::Component& c);     // crea e aggancia il contesto GL al componente
    void detach();
    juce::OpenGLContext& context()          { return ctx; }

    // Thread dei messaggi
    void setDeckCode (int deck, const juce::String& mainImageCode);
    juce::String deckError (int deck) const;
    juce::Image deckThumbnail (int deck) const;
    void setOutputSize (int w, int h);
    void setPaletteColours (juce::Colour c1, juce::Colour c2, juce::Colour c3, juce::Colour mono);
    void setVideoSources (VideoSource* a, VideoSource* b) { videoSrc[0] = a; videoSrc[1] = b; }
    float fps() const                       { return fpsValue.load(); }

private:
    struct Fbo { GLuint fb = 0, tex = 0; int w = 0, h = 0; };
    struct Program { GLuint prog = 0; std::map<juce::String, GLint> u; GLint loc (const char* n) { auto it = u.find (n); return it == u.end() ? -1 : it->second; } };
    struct Deck
    {
        Program prog; bool ok = false;
        juce::String code, compiledCode, error;
        Fbo fb, tfb; bool visible = true;
        juce::Image thumb { juce::Image::ARGB, 192, 108, true };
        // video su iChannel0
        GLuint vtex = 0; int vw = 0, vh = 0; juce::uint64 vseq = 0; bool vReady = false;
        std::vector<juce::uint8> vbuf;
    };

    Fbo makeFbo (int w, int h);
    void freeFbo (Fbo&);
    GLuint makeTex (int w, int h, GLenum internal, GLenum format, const void* data, bool linear);
    bool buildProgram (Program& out, const juce::String& frag, juce::String& error);
    void compileDeck (int d);
    void drawDeck (int d, const VisualEngine::Frame& fr, const Fbo& target);
    Program* postProgram (const ShaderLibrary::PostConfig&);
    void setPostUniforms (Program& p, const VisualEngine::Frame& fr, int w, int h);
    void readThumb (int d);
    void updateVideo (int d);
    void ensureSizes();
    void captureLights (GLuint srcFb, int w, int h);
    void pollLights (const VisualEngine::Frame& fr);
    // rete effetti: true se in questo fotogramma il mix va in fxFb[0] invece che all'uscita
    bool fxBegin (int w, int h);
    void fxRun (const VisualEngine::Frame& fr, GLuint outFb, int ow, int oh);
    void fxFree();
    float paramF (const juce::String& id) const { if (auto* p = apvts.getRawParameterValue (id)) return p->load(); return 0.f; }

    juce::AudioProcessorValueTreeState& apvts;
    VisualEngine& engine;
    LightsEngine& lights;
    mbv::FxChain& fxChain;
    VideoSource* videoSrc[2] { nullptr, nullptr };
    std::vector<mbv::FxNode> fxNodes; int fxVer = -1, fxW = 0, fxH = 0;
    Fbo fxFb[2]; std::vector<std::array<Fbo, 2>> fxHist; std::vector<int> fxHistCur;
    std::map<juce::String, Program> fxProgs; std::set<juce::String> fxFailed;
    std::vector<Fbo> lightChain; int lightChainW = 0, lightChainH = 0;
    GLuint lightPbo = 0; GLsync lightSync = nullptr;
    juce::OpenGLContext ctx;
    juce::Component* attached = nullptr;

    mutable juce::CriticalSection lock;    // protegge code/error/thumb/colori
    Deck decks[2];
    std::atomic<int> outW { 1280 }, outH { 720 };
    float palC[4][3] { { 0, .83f, 1 }, { 1, .71f, .28f }, { 1, .33f, .44f }, { 0, 1, .4f } };

    GLuint vao = 0, vs = 0, audioTex = 0, histTex = 0, auxTex = 0, blackTex = 0;
    Fbo mixFb[2], pixFb, thumbFbo; int cur = 0;
    int resW = 0, resH = 0, deckW = 0, deckH = 0, pixW = 0, pixH = 0;
    bool fbWasOn = false;
    std::map<juce::String, Program> postCache;
    juce::uint32 frameN = 0;
    double startTime = 0; int fpsN = 0; double fpsT = 0;
    std::atomic<float> fpsValue { 0 };
    bool glReady = false;
};
