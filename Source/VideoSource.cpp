#include "VideoSource.h"

#ifndef MBV_HAS_VIDEO
 #define MBV_HAS_VIDEO 0
#endif

#if MBV_HAS_VIDEO
extern "C" {
 #include <libavformat/avformat.h>
 #include <libavcodec/avcodec.h>
 #include <libswscale/swscale.h>
 #include <libavutil/imgutils.h>
}

struct VideoSource::Impl
{
    AVFormatContext* fmt = nullptr;
    AVCodecContext* dec = nullptr;
    SwsContext* sws = nullptr;
    AVPacket* pkt = nullptr;
    AVFrame* frame = nullptr;
    AVFrame* out = nullptr;                          // descrive il buffer BGRA di destinazione
    int stream = -1;
    double tb = 0;                                   // secondi per unità di pts

    ~Impl()
    {
        sws_freeContext (sws);
        av_frame_free (&frame);
        if (out != nullptr) { out->data[0] = nullptr; av_frame_free (&out); }
        av_packet_free (&pkt);
        avcodec_free_context (&dec);
        avformat_close_input (&fmt);
    }
};

static juce::String avErr (int e)
{
    char b[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror (e, b, sizeof (b));
    return juce::String (b);
}

bool VideoSource::available() { return true; }
#else
struct VideoSource::Impl {};
bool VideoSource::available() { return false; }
#endif

VideoSource::VideoSource() : juce::Thread ("MBV video") {}
VideoSource::~VideoSource() { close(); }

juce::File VideoSource::file() const          { std::lock_guard<std::mutex> g (m); return current; }
juce::String VideoSource::lastError() const   { std::lock_guard<std::mutex> g (m); return error; }

void VideoSource::close()
{
    const juce::ScopedLock sl (openLock);
    stopThread (2000);
    impl.reset();
    opened = false;
    std::lock_guard<std::mutex> g (m);
    current = juce::File(); readyW = readyH = 0;
}

bool VideoSource::takeFrame (std::vector<juce::uint8>& buf, int& w, int& h, juce::uint64& lastSeq)
{
    std::lock_guard<std::mutex> g (m);
    if (readySeq == lastSeq || readyW <= 0) return false;
    buf.swap (ready);
    w = readyW; h = readyH; lastSeq = readySeq;
    return true;
}

bool VideoSource::open (const juce::File& f, int maxW, int maxH, juce::String& err)
{
    close();
#if ! MBV_HAS_VIDEO
    juce::ignoreUnused (f, maxW, maxH);
    err = "Questa versione del plugin non include la lettura dei video";
    return false;
#else
    const juce::ScopedLock sl (openLock);
    auto im = std::make_unique<Impl>();
    const auto path = f.getFullPathName();
    int r = avformat_open_input (&im->fmt, path.toRawUTF8(), nullptr, nullptr);
    if (r < 0) { err = "Non riesco ad aprire il file (" + avErr (r) + ")"; return false; }
    if ((r = avformat_find_stream_info (im->fmt, nullptr)) < 0) { err = "File non leggibile (" + avErr (r) + ")"; return false; }

    const AVCodec* codec = nullptr;
    im->stream = av_find_best_stream (im->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (im->stream < 0 || codec == nullptr)
    {
        err = im->stream == AVERROR_DECODER_NOT_FOUND ? "Formato video non supportato (codec non incluso)" : "Nel file non c'è una traccia video";
        return false;
    }
    auto* st = im->fmt->streams[im->stream];
    for (unsigned i = 0; i < im->fmt->nb_streams; ++i)        // il demuxer salta le altre tracce (audio, sottotitoli)
        if ((int) i != im->stream) im->fmt->streams[i]->discard = AVDISCARD_ALL;

    im->dec = avcodec_alloc_context3 (codec);
    avcodec_parameters_to_context (im->dec, st->codecpar);
    im->dec->thread_count = 0;                                // tutti i core
    im->dec->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    im->dec->flags2 |= AV_CODEC_FLAG2_FAST;
    if ((r = avcodec_open2 (im->dec, codec, nullptr)) < 0) { err = "Decoder non avviato (" + avErr (r) + ")"; return false; }

    im->pkt = av_packet_alloc();
    im->frame = av_frame_alloc();
    im->out = av_frame_alloc();
    im->sws = sws_alloc_context();
    im->sws->flags = SWS_FAST_BILINEAR;              // riduzione: la differenza col bilineare pieno non si vede sui deck
    im->sws->threads = 0;
    im->tb = av_q2d (st->time_base);

    limitW = juce::jmax (16, maxW); limitH = juce::jmax (16, maxH);
    {
        std::lock_guard<std::mutex> g (m);
        current = f; error.clear(); readyW = readyH = 0;
    }
    impl = std::move (im);
    opened = true;
    startThread (juce::Thread::Priority::high);
    err.clear();
    return true;
#endif
}

void VideoSource::run()
{
#if MBV_HAS_VIDEO
    auto& im = *impl;
    std::vector<juce::uint8> work;
    double clock0 = -1, pts0 = 0, lastPts = 0;
    int srcW = 0, srcH = 0, dw = 0, dh = 0;

    auto rewind = [&]
    {
        av_seek_frame (im.fmt, im.stream, 0, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers (im.dec);
        clock0 = -1;
    };

    while (! threadShouldExit())
    {
        int r = av_read_frame (im.fmt, im.pkt);
        if (r == AVERROR_EOF || r == AVERROR (EIO))
        {
            avcodec_send_packet (im.dec, nullptr);            // svuota il decoder, poi ricomincia
        }
        else if (r < 0) { std::lock_guard<std::mutex> g (m); error = "Lettura interrotta (" + avErr (r) + ")"; break; }
        else
        {
            if (im.pkt->stream_index != im.stream) { av_packet_unref (im.pkt); continue; }
            avcodec_send_packet (im.dec, im.pkt);
            av_packet_unref (im.pkt);
        }

        bool drained = false;
        while (! threadShouldExit())
        {
            const int rr = avcodec_receive_frame (im.dec, im.frame);
            if (rr == AVERROR (EAGAIN)) break;
            if (rr == AVERROR_EOF) { drained = true; break; }
            if (rr < 0) break;

            // tempo del fotogramma: pts se c'è, altrimenti un passo da 1/25
            const auto ts = im.frame->best_effort_timestamp;
            double pts = ts != AV_NOPTS_VALUE ? ts * im.tb : lastPts + 0.04;
            lastPts = pts;
            const double now = juce::Time::getMillisecondCounterHiRes() * .001;
            if (clock0 < 0) { clock0 = now; pts0 = pts; }
            const double due = clock0 + (pts - pts0);

            if (now - due > 0.1)                              // in ritardo: salto la conversione
            { av_frame_unref (im.frame); continue; }
            for (double wait = due - now; wait > 0.002 && ! threadShouldExit(); wait = due - juce::Time::getMillisecondCounterHiRes() * .001)
                juce::Thread::wait (juce::jmin (20, (int) (wait * 1000.0)));

            // misura d'uscita: dentro i limiti, mai ingrandita, numeri pari
            if (im.frame->width != srcW || im.frame->height != srcH)
            {
                srcW = im.frame->width; srcH = im.frame->height;
                const double s = juce::jmin (1.0, (double) limitW / srcW, (double) limitH / srcH);
                dw = juce::jmax (2, (int) (srcW * s) & ~1); dh = juce::jmax (2, (int) (srcH * s) & ~1);
            }
            // colori: senza indicazioni nel file, HD e oltre in BT.709, SD in BT.601
            if (im.frame->colorspace == AVCOL_SPC_UNSPECIFIED)
                im.frame->colorspace = srcH >= 720 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
            if (im.frame->color_range == AVCOL_RANGE_UNSPECIFIED)
                im.frame->color_range = AVCOL_RANGE_MPEG;

            const size_t stride = (size_t) dw * 4;
            if (work.size() != stride * (size_t) dh) work.resize (stride * (size_t) dh);
            // capovolta per OpenGL (riga 0 in basso): si parte dall'ultima riga con passo negativo
            av_frame_unref (im.out);
            im.out->format = AV_PIX_FMT_BGRA; im.out->width = dw; im.out->height = dh;
            im.out->colorspace = AVCOL_SPC_RGB; im.out->color_range = AVCOL_RANGE_JPEG;
            im.out->data[0] = work.data() + stride * (size_t) (dh - 1);
            im.out->linesize[0] = -(int) stride;
            // sws_scale_frame in modalità dinamica: si adatta da sola a formato e misura, e divide
            // la conversione su tutti i core (threads = 0)
            const int sr = sws_scale_frame (im.sws, im.out, im.frame);
            av_frame_unref (im.frame);
            if (sr < 0) { std::lock_guard<std::mutex> g (m); error = "Conversione non riuscita (" + avErr (sr) + ")"; continue; }

            std::lock_guard<std::mutex> g (m);
            ready.swap (work);
            readyW = dw; readyH = dh; ++readySeq;
        }
        if (drained) rewind();
    }
#endif
}
