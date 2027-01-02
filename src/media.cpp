#include "media.h"

#include <QLoggingCategory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
}

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>

Q_LOGGING_CATEGORY(lcMedia, "kmessaging.media")

using namespace Qt::StringLiterals;

namespace media {
namespace {

// ---------------------------------------------------------------- errors

// the library's last complaint on this thread: what a failed job reports
thread_local std::string t_lastLog;

void logCallback(void *avcl, int level, const char *fmt, va_list vl)
{
    if (level > AV_LOG_WARNING)
        return;
    char line[1024];
    int prefix = 1;
    va_list copy;
    va_copy(copy, vl);
    av_log_format_line2(avcl, level, fmt, copy, line, sizeof line, &prefix);
    va_end(copy);
    std::string s(line);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
        s.pop_back();
    if (s.empty())
        return;
    if (level <= AV_LOG_ERROR)
        t_lastLog = s;
    qCDebug(lcMedia).noquote() << QString::fromUtf8(s);
}

void setUp()
{
    static std::once_flag once;
    std::call_once(once, [] { av_log_set_callback(logCallback); });
}

QString errorText(int err, const char *what)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(err, buf, sizeof buf);
    QString s = QString::fromUtf8(what) + u": "_s + QString::fromUtf8(buf);
    if (!t_lastLog.empty())
        s += u" ("_s + QString::fromUtf8(t_lastLog) + u')';
    return s;
}

// ---------------------------------------------------------------- owners

struct InputDeleter {
    void operator()(AVFormatContext *c) const { avformat_close_input(&c); }
};
struct OutputDeleter {
    void operator()(AVFormatContext *c) const
    {
        if (c && c->pb && !(c->oformat->flags & AVFMT_NOFILE))
            avio_closep(&c->pb);
        avformat_free_context(c);
    }
};
struct CodecDeleter {
    void operator()(AVCodecContext *c) const { avcodec_free_context(&c); }
};
struct GraphDeleter {
    void operator()(AVFilterGraph *g) const { avfilter_graph_free(&g); }
};
struct FrameDeleter {
    void operator()(AVFrame *f) const { av_frame_free(&f); }
};
struct PacketDeleter {
    void operator()(AVPacket *p) const { av_packet_free(&p); }
};
struct BufferDeleter {
    void operator()(AVBufferRef *b) const { av_buffer_unref(&b); }
};
struct SwrDeleter {
    void operator()(SwrContext *s) const { swr_free(&s); }
};
struct DictDeleter {
    void operator()(AVDictionary *d) const { av_dict_free(&d); }
};
using Input = std::unique_ptr<AVFormatContext, InputDeleter>;
using Output = std::unique_ptr<AVFormatContext, OutputDeleter>;
using Codec = std::unique_ptr<AVCodecContext, CodecDeleter>;
using Graph = std::unique_ptr<AVFilterGraph, GraphDeleter>;
using Frame = std::unique_ptr<AVFrame, FrameDeleter>;
using Packet = std::unique_ptr<AVPacket, PacketDeleter>;
using Buffer = std::unique_ptr<AVBufferRef, BufferDeleter>;
using Swr = std::unique_ptr<SwrContext, SwrDeleter>;

QByteArray native(const QString &path)
{
    // libavformat takes UTF-8 on every system (Windows included)
    return path.toUtf8();
}

// What a file somebody sent may be. FFmpeg goes by what is in it, and some
// formats are lists of other files (HLS, concat, DASH): one called "film.mp4"
// would have had it open any file here, and show it
constexpr const char *kFormats =
    "mov,matroska,ogg,avi,asf,flv,mpeg,mpegts,mpegvideo,m4v,h264,hevc,h263,av1,obu,ivf,mjpeg,dv,mxf,nut,rm,swf,vc1,wtv,"
    "yuv4mpegpipe,gif,apng,png_pipe,jpeg_pipe,webp_pipe,wav,w64,aiff,au,caf,flac,mp3,aac,ac3,eac3,dts,amr,amrnb,amrwb,ape,wv,tta";

// and those that may be have only themselves to read
int openItself(AVFormatContext *s, AVIOContext **pb, const char *url, int flags, AVDictionary **options)
{
    if (s->opaque)
        return AVERROR(EPERM);
    s->opaque = s;
    return avio_open2(pb, url, flags, &s->interrupt_callback, options);
}

Input openInput(const QString &path, QString *error)
{
    setUp();
    t_lastLog.clear();
    AVFormatContext *c = avformat_alloc_context();
    if (!c)
        return {};
    c->format_whitelist = av_strdup(kFormats);
    c->io_open = openItself;
    int r = avformat_open_input(&c, native(path).constData(), nullptr, nullptr);
    if (r < 0) {
        if (error)
            *error = errorText(r, "open");
        return {};
    }
    Input in(c);
    r = avformat_find_stream_info(c, nullptr);
    if (r < 0) {
        if (error)
            *error = errorText(r, "stream info");
        return {};
    }
    return in;
}

int firstStream(AVFormatContext *c, AVMediaType type)
{
    for (unsigned i = 0; i < c->nb_streams; ++i) {
        const AVStream *s = c->streams[i];
        if (s->codecpar->codec_type != type)
            continue;
        if (type == AVMEDIA_TYPE_VIDEO && (s->disposition & AV_DISPOSITION_ATTACHED_PIC))
            continue;
        return int(i);
    }
    return -1;
}

// the rotation a player applies, in quarter turns clockwise (0..3), as the
// ffmpeg program reads it
int quarterTurns(const AVStream *s)
{
    const AVPacketSideData *sd = av_packet_side_data_get(s->codecpar->coded_side_data,
                                                         s->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (!sd || sd->size < 9 * 4)
        return 0;
    double theta = -av_display_rotation_get(reinterpret_cast<const int32_t *>(sd->data));
    if (std::isnan(theta))
        return 0;
    theta -= 360 * std::floor(theta / 360 + 0.9 / 360);
    return int(std::lround(theta / 90)) % 4;
}

QString rotationFilter(int turns)
{
    switch (turns) {
    case 1: return u"transpose=clock"_s;
    case 2: return u"hflip,vflip"_s;
    case 3: return u"transpose=cclock"_s;
    default: return {};
    }
}

Codec openDecoder(const AVStream *s, const QByteArray &name, QString *error)
{
    const AVCodec *codec = name.isEmpty() ? avcodec_find_decoder(s->codecpar->codec_id)
                                          : avcodec_find_decoder_by_name(name.constData());
    if (!codec) {
        *error = u"no decoder for "_s + QString::fromLatin1(name.isEmpty() ? avcodec_get_name(s->codecpar->codec_id) : name.constData());
        return {};
    }
    Codec c(avcodec_alloc_context3(codec));
    avcodec_parameters_to_context(c.get(), s->codecpar);
    c->pkt_timebase = s->time_base;
    c->thread_count = 0;
    const int r = avcodec_open2(c.get(), codec, nullptr);
    if (r < 0) {
        *error = errorText(r, "decoder");
        return {};
    }
    // (a header may say any rate: the resampler would work on its filter for
    // minutes, or make hours of a second)
    if (codec->type == AVMEDIA_TYPE_AUDIO && (c->sample_rate < 1000 || c->sample_rate > 768000)) {
        *error = u"a sample rate of %1"_s.arg(c->sample_rate);
        return {};
    }
    return c;
}

// the pixel formats an encoder takes, as "a|b|c" for the format filter
QString pixelFormats(const AVCodec *codec)
{
    const AVPixelFormat *fmts = nullptr;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
    const void *cfg = nullptr;
    int n = 0;
    if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_PIX_FORMAT, 0, &cfg, &n) >= 0)
        fmts = static_cast<const AVPixelFormat *>(cfg);
#else
    fmts = codec->pix_fmts;
#endif
    QStringList names;
    for (const AVPixelFormat *f = fmts; f && *f != AV_PIX_FMT_NONE; ++f)
        if (!(av_pix_fmt_desc_get(*f)->flags & AV_PIX_FMT_FLAG_HWACCEL))
            names << QString::fromLatin1(av_get_pix_fmt_name(*f));
    return names.join(u'|');
}

Buffer makeDevice(const QByteArray &type, const QString &node, QString *error)
{
    const AVHWDeviceType t = av_hwdevice_find_type_by_name(type.constData());
    if (t == AV_HWDEVICE_TYPE_NONE) {
        *error = u"no "_s + QString::fromLatin1(type) + u" device type in this build"_s;
        return {};
    }
    const QByteArray n = node.toUtf8();
    AVBufferRef *dev = nullptr;
    int r;
    if (t == AV_HWDEVICE_TYPE_QSV && !node.isEmpty()) {
        // QSV on a render node: through VA-API on it, as -init_hw_device does
        AVBufferRef *va = nullptr;
        r = av_hwdevice_ctx_create(&va, AV_HWDEVICE_TYPE_VAAPI, n.constData(), nullptr, 0);
        if (r >= 0) {
            r = av_hwdevice_ctx_create_derived(&dev, t, va, 0);
            av_buffer_unref(&va);
        }
    } else {
        r = av_hwdevice_ctx_create(&dev, t, node.isEmpty() ? nullptr : n.constData(), nullptr, 0);
    }
    if (r < 0) {
        *error = errorText(r, "hardware device");
        return {};
    }
    return Buffer(dev);
}

// a graph from src (made by the caller) through the description to a sink;
// hwupload filters get the device
struct Chain {
    Graph graph;
    AVFilterContext *src = nullptr;
    AVFilterContext *sink = nullptr;
};

bool linkChain(Chain &c, bool audio, const QString &description, AVBufferRef *device, QString *error)
{
    int r = avfilter_graph_create_filter(&c.sink, avfilter_get_by_name(audio ? "abuffersink" : "buffersink"), "out",
                                         nullptr, nullptr, c.graph.get());
    if (r < 0) {
        *error = errorText(r, "sink");
        return false;
    }
    const QByteArray d = (description.isEmpty() ? (audio ? u"anull"_s : u"null"_s) : description).toUtf8();
    // in steps, as the ffmpeg program does: hwupload wants its device before
    // it is initialised (FFmpeg 9), which avfilter_graph_parse_ptr does at once
    AVFilterGraphSegment *seg = nullptr;
    AVFilterInOut *open = nullptr;   // the first filter's input, for the source
    AVFilterInOut *ends = nullptr;   // the last one's output, for the sink
    r = avfilter_graph_segment_parse(c.graph.get(), d.constData(), 0, &seg);
    if (r >= 0)
        r = avfilter_graph_segment_create_filters(seg, 0);
    for (unsigned i = 0; r >= 0 && device && i < c.graph->nb_filters; ++i) {
        AVFilterContext *f = c.graph->filters[i];
        if (std::string(f->filter->name) == "hwupload")
            f->hw_device_ctx = av_buffer_ref(device);
    }
    if (r >= 0)
        r = avfilter_graph_segment_apply(seg, 0, &open, &ends);
    avfilter_graph_segment_free(&seg);
    if (r >= 0 && (bool(c.src) != bool(open) || !ends))
        r = AVERROR(EINVAL);
    if (r >= 0 && c.src)
        r = avfilter_link(c.src, 0, open->filter_ctx, unsigned(open->pad_idx));
    if (r >= 0)
        r = avfilter_link(ends->filter_ctx, unsigned(ends->pad_idx), c.sink, 0);
    avfilter_inout_free(&open);
    avfilter_inout_free(&ends);
    if (r < 0) {
        *error = errorText(r, "filter") + u": "_s + QString::fromUtf8(d);
        return false;
    }
    r = avfilter_graph_config(c.graph.get(), nullptr);
    if (r < 0) {
        *error = errorText(r, "filter graph");
        return false;
    }
    return true;
}

AVDictionary *dictionary(const Options &options)
{
    AVDictionary *d = nullptr;
    for (const auto &[k, v] : options)
        av_dict_set(&d, k.constData(), v.constData(), 0);
    return d;
}

void warnUnused(AVDictionary *d, const char *what)
{
    const AVDictionaryEntry *e = nullptr;
    while ((e = av_dict_iterate(d, e)))
        qCWarning(lcMedia) << what << "did not take the option" << e->key << "=" << e->value;
}

// the video encoder for frames as the sink gives them
Codec openVideoEncoder(const AVCodec *codec, AVFilterContext *sink, AVRational fallbackRate, bool globalHeader,
                       const Options &options, QString *error)
{
    Codec e(avcodec_alloc_context3(codec));
    e->width = av_buffersink_get_w(sink);
    e->height = av_buffersink_get_h(sink);
    e->pix_fmt = AVPixelFormat(av_buffersink_get_format(sink));
    e->sample_aspect_ratio = av_buffersink_get_sample_aspect_ratio(sink);
    e->time_base = av_buffersink_get_time_base(sink);
    AVRational rate = av_buffersink_get_frame_rate(sink);
    if (rate.num <= 0 || rate.den <= 0)
        rate = fallbackRate;
    if (rate.num > 0 && rate.den > 0)
        e->framerate = rate;
    if (AVBufferRef *frames = av_buffersink_get_hw_frames_ctx(sink))
        e->hw_frames_ctx = av_buffer_ref(frames);
    if (globalHeader)
        e->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    e->thread_count = 0;
    AVDictionary *d = dictionary(options);
    const int r = avcodec_open2(e.get(), codec, &d);
    warnUnused(d, codec->name);
    av_dict_free(&d);
    if (r < 0) {
        *error = errorText(r, codec->name);
        return {};
    }
    return e;
}

// ---------------------------------------------------------------- a job

struct Stream {
    AVStream *in = nullptr;
    AVStream *out = nullptr;
    Codec dec;
    Codec enc;
    Chain chain;
    bool copy = false;
    bool ready = false; // its output stream has its parameters
};

struct Runner {
    const Job &job;
    const std::atomic_bool &cancelled;
    const std::function<void(double)> &progress;
    QString error;

    Input in;
    Output out;
    Stream video, audio;
    const AVCodec *videoCodec = nullptr;
    Buffer device;
    Packet pkt{av_packet_alloc()};
    Packet outPkt{av_packet_alloc()};
    Frame frame{av_frame_alloc()};
    Frame filtered{av_frame_alloc()};
    double duration = 0;
    bool header = false;
    // packets that came before the header (the video encoder opens on the
    // first frame): written once it is out
    std::vector<std::pair<Packet, AVStream *>> early;

    bool fail(int r, const char *what)
    {
        error = errorText(r, what);
        return false;
    }

    bool setUpVideo(int index)
    {
        Stream &s = video;
        s.in = in->streams[index];
        s.copy = job.copyVideo;
        if (s.copy)
            return true;
        s.dec = openDecoder(s.in, job.videoDecoder, &error);
        if (!s.dec)
            return false;
        videoCodec = avcodec_find_encoder_by_name(job.videoEncoder.constData());
        if (!videoCodec) {
            error = u"no encoder "_s + QString::fromLatin1(job.videoEncoder);
            return false;
        }
        if (!job.hwDevice.isEmpty()) {
            device = makeDevice(job.hwDevice, job.hwNode, &error);
            if (!device)
                return false;
        }
        return true;
    }

    // the filters and the encoder, from what the first frame is (its size,
    // pixel format: libvpx's alpha comes as yuva420p, colours), as the ffmpeg
    // program does
    bool startVideo(const AVFrame *f)
    {
        Stream &s = video;
        s.chain.graph.reset(avfilter_graph_alloc());
        s.chain.src = avfilter_graph_alloc_filter(s.chain.graph.get(), avfilter_get_by_name("buffer"), "in");
        if (!s.chain.src)
            return fail(AVERROR(ENOMEM), "buffer");
        AVBufferSrcParameters *par = av_buffersrc_parameters_alloc();
        par->format = f->format;
        par->width = f->width;
        par->height = f->height;
        par->time_base = s.in->time_base;
        par->sample_aspect_ratio = f->sample_aspect_ratio.num ? f->sample_aspect_ratio : AVRational{1, 1};
        par->frame_rate = s.in->avg_frame_rate;
#if LIBAVFILTER_VERSION_MAJOR >= 12
        par->chroma_location = f->chroma_location;
#endif
        int r = av_buffersrc_parameters_set(s.chain.src, par);
        av_free(par);
        if (r < 0)
            return fail(r, "buffer");
        // the colours too, where this FFmpeg negotiates them (7.1 and newer;
        // older ones lack the options, and that is fine)
        av_opt_set_int(s.chain.src, "colorspace", f->colorspace, AV_OPT_SEARCH_CHILDREN);
        av_opt_set_int(s.chain.src, "range", f->color_range, AV_OPT_SEARCH_CHILDREN);
        r = avfilter_init_str(s.chain.src, nullptr);
        if (r < 0)
            return fail(r, "buffer");
        QStringList parts;
        const QString turn = rotationFilter(quarterTurns(s.in));
        if (!turn.isEmpty())
            parts << turn;
        if (!job.videoFilter.isEmpty())
            parts << job.videoFilter;
        // frames in a form the encoder takes, unless the filter chose one
        if (!job.videoFilter.contains(u"format=") && !job.videoFilter.contains(u"hwupload")) {
            const QString fmts = pixelFormats(videoCodec);
            if (!fmts.isEmpty())
                parts << u"format=pix_fmts="_s + fmts;
        }
        if (!linkChain(s.chain, false, parts.join(u','), device.get(), &error))
            return false;
        const AVRational fallback = s.in->avg_frame_rate.num ? s.in->avg_frame_rate : s.in->r_frame_rate;
        s.enc = openVideoEncoder(videoCodec, s.chain.sink, fallback, out->oformat->flags & AVFMT_GLOBALHEADER,
                                 job.videoOptions, &error);
        if (!s.enc)
            return false;
        r = avcodec_parameters_from_context(s.out->codecpar, s.enc.get());
        if (r < 0)
            return fail(r, "stream parameters");
        s.out->time_base = s.enc->time_base;
        s.ready = true;
        return writeHeader();
    }

    bool setUpAudio(int index)
    {
        Stream &s = audio;
        s.in = in->streams[index];
        s.copy = job.audio == Job::CopyAudio;
        if (s.copy)
            return true;
        s.dec = openDecoder(s.in, {}, &error);
        if (!s.dec)
            return false;
        const bool opus = job.audio == Job::OpusAudio;
        const AVCodec *codec = opus ? avcodec_find_encoder_by_name("libopus") : avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (!codec) {
            error = opus ? u"no Opus encoder"_s : u"no AAC encoder"_s;
            return false;
        }
        s.chain.graph.reset(avfilter_graph_alloc());
        char layout[128] = {};
        if (s.dec->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
            av_channel_layout_default(&s.dec->ch_layout, s.dec->ch_layout.nb_channels);
        av_channel_layout_describe(&s.dec->ch_layout, layout, sizeof layout);
        char args[512];
        snprintf(args, sizeof args, "time_base=%d/%d:sample_rate=%d:sample_fmt=%s:channel_layout=%s",
                 s.in->time_base.num, s.in->time_base.den, s.dec->sample_rate,
                 av_get_sample_fmt_name(s.dec->sample_fmt), layout);
        int r = avfilter_graph_create_filter(&s.chain.src, avfilter_get_by_name("abuffer"), "in", args, nullptr,
                                             s.chain.graph.get());
        if (r < 0)
            return fail(r, "abuffer");
        // AAC as phones play it: planar float, at most stereo
        QString f = opus ? u"aformat=sample_fmts=flt:sample_rates=48000:channel_layouts=mono"_s : u"aformat=sample_fmts=fltp"_s;
        if (!opus && s.dec->ch_layout.nb_channels > 2)
            f += u":channel_layouts=stereo"_s;
        if (!linkChain(s.chain, true, f, nullptr, &error))
            return false;
        Codec e(avcodec_alloc_context3(codec));
        e->sample_fmt = AVSampleFormat(av_buffersink_get_format(s.chain.sink));
        e->sample_rate = av_buffersink_get_sample_rate(s.chain.sink);
        av_buffersink_get_ch_layout(s.chain.sink, &e->ch_layout);
        e->bit_rate = job.audioBitrate;
        e->time_base = AVRational{1, e->sample_rate};
        if (out->oformat->flags & AVFMT_GLOBALHEADER)
            e->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        r = avcodec_open2(e.get(), codec, nullptr);
        if (r < 0)
            return fail(r, codec->name);
        if (!(codec->capabilities & AV_CODEC_CAP_VARIABLE_FRAME_SIZE))
            av_buffersink_set_frame_size(s.chain.sink, unsigned(e->frame_size));
        s.enc = std::move(e);
        return true;
    }

    // the output stream; a copied or audio one gets its parameters now, the
    // encoded video once its first frame is in
    bool addOutput(Stream &s)
    {
        s.out = avformat_new_stream(out.get(), nullptr);
        if (!s.out)
            return fail(AVERROR(ENOMEM), "stream");
        if (&s == &video && !s.copy)
            return true;
        int r;
        if (s.copy) {
            r = avcodec_parameters_copy(s.out->codecpar, s.in->codecpar);
            s.out->codecpar->codec_tag = 0;
            if (&s == &video && job.videoTag.size() == 4)
                s.out->codecpar->codec_tag = MKTAG(job.videoTag[0], job.videoTag[1], job.videoTag[2], job.videoTag[3]);
            s.out->time_base = s.in->time_base;
        } else {
            r = avcodec_parameters_from_context(s.out->codecpar, s.enc.get());
            s.out->time_base = s.enc->time_base;
        }
        if (r < 0)
            return fail(r, "stream parameters");
        s.ready = true;
        return true;
    }

    bool writeHeader()
    {
        if (header || (!job.noVideo && !video.ready) || (audio.out && !audio.ready))
            return true;
        if (!(out->oformat->flags & AVFMT_NOFILE)) {
            const int r = avio_open(&out->pb, native(job.output).constData(), AVIO_FLAG_WRITE);
            if (r < 0)
                return fail(r, "create");
        }
        for (const auto &[k, v] : job.metadata)
            av_dict_set(&out->metadata, k.constData(), v.constData(), 0);
        AVDictionary *d = dictionary(job.formatOptions);
        const int r = avformat_write_header(out.get(), &d);
        warnUnused(d, job.format.constData());
        av_dict_free(&d);
        if (r < 0)
            return fail(r, "header");
        header = true;
        for (auto &[p, st] : early) {
            p->stream_index = st->index;
            const int w = av_interleaved_write_frame(out.get(), p.get());
            if (w < 0)
                return fail(w, "write");
        }
        early.clear();
        return true;
    }

    bool write(Stream &s, AVPacket *p, AVRational from)
    {
        av_packet_rescale_ts(p, from, s.out->time_base);
        p->stream_index = s.out->index;
        if (!header) {
            early.emplace_back(Packet(av_packet_clone(p)), s.out);
            return true;
        }
        const int r = av_interleaved_write_frame(out.get(), p);
        if (r < 0)
            return fail(r, "write");
        return true;
    }

    // everything the encoder has: frame (or nullptr, to drain it) in
    bool encode(Stream &s, AVFrame *f)
    {
        int r = avcodec_send_frame(s.enc.get(), f);
        if (r < 0 && r != AVERROR_EOF)
            return fail(r, "encode");
        while (true) {
            r = avcodec_receive_packet(s.enc.get(), outPkt.get());
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
                return true;
            if (r < 0)
                return fail(r, "encode");
            if (!write(s, outPkt.get(), s.enc->time_base))
                return false;
        }
    }

    // whatever the filters have ready, to the encoder
    bool pull(Stream &s)
    {
        while (true) {
            const int r = av_buffersink_get_frame(s.chain.sink, filtered.get());
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
                return true;
            if (r < 0)
                return fail(r, "filter");
            filtered->pict_type = AV_PICTURE_TYPE_NONE;
            const bool ok = encode(s, filtered.get());
            av_frame_unref(filtered.get());
            if (!ok)
                return false;
        }
    }

    // a packet (or nullptr at the end) through decoder, filters and encoder
    bool transcode(Stream &s, AVPacket *p)
    {
        int r = avcodec_send_packet(s.dec.get(), p);
        if (r < 0 && r != AVERROR_EOF && r != AVERROR_INVALIDDATA)
            return fail(r, "decode");
        while (true) {
            r = avcodec_receive_frame(s.dec.get(), frame.get());
            if (r == AVERROR(EAGAIN))
                return true;
            if (r == AVERROR_EOF) {
                if (!s.chain.src) {
                    error = u"no frames decoded"_s;
                    return false;
                }
                // the end: through the filters to the encoder
                r = av_buffersrc_add_frame(s.chain.src, nullptr);
                return pull(s) && encode(s, nullptr);
            }
            if (r < 0)
                return fail(r, "decode");
            if (!s.chain.src && !startVideo(frame.get()))
                return false;
            frame->pts = frame->best_effort_timestamp;
            r = av_buffersrc_add_frame_flags(s.chain.src, frame.get(), AV_BUFFERSRC_FLAG_KEEP_REF);
            av_frame_unref(frame.get());
            if (r < 0)
                return fail(r, "filter input");
            if (!pull(s))
                return false;
        }
    }

    void report(const AVPacket *p, const AVStream *st)
    {
        if (duration <= 0 || p->pts == AV_NOPTS_VALUE)
            return;
        const double t = (p->pts - (st->start_time == AV_NOPTS_VALUE ? 0 : st->start_time)) * av_q2d(st->time_base);
        progress(std::clamp(t / duration, 0.0, 1.0));
    }

    bool go()
    {
        in = openInput(job.input, &error);
        if (!in)
            return false;
        duration = in->duration > 0 ? double(in->duration) / AV_TIME_BASE : 0;
        const int vi = job.noVideo ? -1 : firstStream(in.get(), AVMEDIA_TYPE_VIDEO);
        const int ai = job.audio == Job::NoAudio ? -1 : firstStream(in.get(), AVMEDIA_TYPE_AUDIO);
        if (vi < 0 && (!job.noVideo || ai < 0)) {
            error = job.noVideo ? u"no audio stream"_s : u"no video stream"_s;
            return false;
        }
        AVFormatContext *o = nullptr;
        int r = avformat_alloc_output_context2(&o, nullptr, job.format.constData(), native(job.output).constData());
        if (r < 0)
            return fail(r, "output format");
        out.reset(o);
        if ((vi >= 0 && !setUpVideo(vi)) || (ai >= 0 && !setUpAudio(ai)))
            return false;
        if ((vi >= 0 && !addOutput(video)) || (ai >= 0 && !addOutput(audio)))
            return false;
        if (!writeHeader())
            return false;

        while (true) {
            if (cancelled) {
                error = u"cancelled"_s;
                return false;
            }
            r = av_read_frame(in.get(), pkt.get());
            if (r == AVERROR_EOF)
                break;
            if (r < 0)
                return fail(r, "read");
            Stream *s = pkt->stream_index == vi ? &video : pkt->stream_index == ai ? &audio : nullptr;
            bool ok = true;
            if (s) {
                report(pkt.get(), s->in);
                if (s->copy)
                    ok = write(*s, pkt.get(), s->in->time_base);
                else
                    ok = transcode(*s, pkt.get());
            }
            av_packet_unref(pkt.get());
            if (!ok)
                return false;
        }
        // the decoders' and encoders' last frames
        if (vi >= 0 && !video.copy && !transcode(video, nullptr))
            return false;
        if (ai >= 0 && !audio.copy && !transcode(audio, nullptr))
            return false;
        if (!header) {
            error = u"no video frames"_s;
            return false;
        }
        r = av_write_trailer(out.get());
        if (r < 0)
            return fail(r, "trailer");
        progress(1.0);
        return true;
    }
};

} // namespace

// ---------------------------------------------------------------- public

Info probe(const QString &path)
{
    Info info;
    QString error;
    Input in = openInput(path, &error);
    if (!in) {
        qCDebug(lcMedia) << path << error;
        return info;
    }
    info.ok = true;
    info.format = QString::fromLatin1(in->iformat->name);
    info.duration = in->duration > 0 ? double(in->duration) / AV_TIME_BASE : 0;
    const int vi = firstStream(in.get(), AVMEDIA_TYPE_VIDEO);
    if (vi >= 0) {
        const AVStream *s = in->streams[vi];
        info.video = QString::fromLatin1(avcodec_get_name(s->codecpar->codec_id));
        info.width = s->codecpar->width;
        info.height = s->codecpar->height;
        if (quarterTurns(s) % 2)
            std::swap(info.width, info.height);
    }
    const int ai = firstStream(in.get(), AVMEDIA_TYPE_AUDIO);
    if (ai >= 0)
        info.audio = QString::fromLatin1(avcodec_get_name(in->streams[ai]->codecpar->codec_id));
    return info;
}

bool run(const Job &job, const std::atomic_bool &cancelled, const std::function<void(double)> &progress,
         QString *error)
{
    setUp();
    t_lastLog.clear();
    Runner r{job, cancelled, progress, {}};
    if (r.go())
        return true;
    if (error)
        *error = r.error;
    return false;
}

bool toAac(const QString &from, const QString &to, QString *error)
{
    Job job;
    job.input = from;
    job.output = to;
    job.format = "adts";
    job.noVideo = true;
    job.audio = Job::AacAudio;
    job.audioBitrate = 64000;
    return run(job, false, [](double) {}, error);
}

bool toOpus(const QString &from, const QString &to, QString *error)
{
    Job job;
    job.input = from;
    job.output = to;
    job.format = "ogg";
    job.noVideo = true;
    job.audio = Job::OpusAudio;
    job.audioBitrate = 32000;
    return run(job, false, [](double) {}, error);
}

QImage stillOf(const QString &path, int side, QString *error)
{
    QString err;
    const auto fail = [&](const QString &what) {
        qCDebug(lcMedia) << "no still:" << what;
        if (error)
            *error = what;
        return QImage();
    };
    Input in = openInput(path, &err);
    const int vi = in ? firstStream(in.get(), AVMEDIA_TYPE_VIDEO) : -1;
    if (vi < 0)
        return fail(err.isEmpty() ? u"no video stream"_s : err);
    const AVStream *stream = in->streams[vi];
    Codec dec = openDecoder(stream, {}, &err);
    if (!dec)
        return fail(err);

    Chain chain;
    QImage best;
    int bestLight = -1, seen = 0;
    bool done = false;
    // one decoded frame: scaled, turned, and weighed
    const auto look = [&](AVFrame *f) {
        // from the dark of a fade in, every fifth is enough
        if (seen++ % 5 != 0)
            return true;
        if (!chain.graph) {
            chain.graph.reset(avfilter_graph_alloc());
            chain.src = avfilter_graph_alloc_filter(chain.graph.get(), avfilter_get_by_name("buffer"), "in");
            AVBufferSrcParameters *par = av_buffersrc_parameters_alloc();
            if (!chain.src || !par) {
                av_free(par);
                return false;
            }
            par->format = f->format;
            par->width = f->width;
            par->height = f->height;
            par->time_base = stream->time_base;
            par->sample_aspect_ratio = f->sample_aspect_ratio.num ? f->sample_aspect_ratio : AVRational{1, 1};
            const int r = av_buffersrc_parameters_set(chain.src, par);
            av_free(par);
            if (r < 0)
                return false;
            av_opt_set_int(chain.src, "colorspace", f->colorspace, AV_OPT_SEARCH_CHILDREN);
            av_opt_set_int(chain.src, "range", f->color_range, AV_OPT_SEARCH_CHILDREN);
            if (avfilter_init_str(chain.src, nullptr) < 0)
                return false;
            QStringList parts;
            if (const QString turn = rotationFilter(quarterTurns(stream)); !turn.isEmpty())
                parts << turn;
            parts << scaleIntoBox(side, side) << u"format=rgb24"_s;
            if (!linkChain(chain, false, parts.join(u','), nullptr, &err))
                return false;
        }
        if (av_buffersrc_add_frame_flags(chain.src, f, AV_BUFFERSRC_FLAG_KEEP_REF) < 0)
            return false; // (the size changed on the way: what there is will do)
        Frame out(av_frame_alloc());
        while (av_buffersink_get_frame(chain.sink, out.get()) >= 0) {
            const QImage img(out->data[0], out->width, out->height, out->linesize[0], QImage::Format_RGB888);
            qint64 light = 0, n = 0;
            for (int y = 0; y < img.height(); y += 8) {
                const uchar *row = img.constScanLine(y);
                for (int x = 0; x < img.width(); x += 8, ++n)
                    light += row[x * 3] + 2 * row[x * 3 + 1] + row[x * 3 + 2];
            }
            const int mean = n ? int(light / n / 4) : 0;
            if (mean > bestLight) {
                bestLight = mean;
                best = img.copy();
            }
            av_frame_unref(out.get());
        }
        done = bestLight >= 40 || seen > 90;
        return true;
    };

    Packet p(av_packet_alloc());
    Frame f(av_frame_alloc());
    bool good = true;
    const auto receive = [&] {
        while (good && !done && avcodec_receive_frame(dec.get(), f.get()) >= 0) {
            good = look(f.get());
            av_frame_unref(f.get());
        }
    };
    while (good && !done && av_read_frame(in.get(), p.get()) >= 0) {
        if (p->stream_index == vi && avcodec_send_packet(dec.get(), p.get()) >= 0)
            receive();
        av_packet_unref(p.get());
    }
    if (good && !done) {
        avcodec_send_packet(dec.get(), nullptr);
        receive();
    }
    if (best.isNull())
        return fail(err.isEmpty() ? u"no frame"_s : err);
    return best;
}

Fit fitInto(qint64 bytes, double seconds, int audioBitrate)
{
    if (bytes <= 0 || seconds <= 0)
        return {};
    // (a part for the container, and for an encoder that misses its rate a little)
    const double rate = double(bytes) * 8 * 0.92 / seconds - audioBitrate;
    // (less than this is not worth looking at in SD either)
    if (rate < 450'000)
        return {};
    return fitRate(int(std::min(rate, 50e6)));
}

Fit fitRate(int bitrate)
{
    if (bitrate >= 2'500'000)
        return {bitrate, 1920, 1080};
    if (bitrate >= 1'000'000)
        return {bitrate, 1280, 720};
    return {bitrate, 854, 480};
}

QString scaleIntoBox(int longSide, int shortSide)
{
    // (the half: 719.9999 is 720; at least 2, for a strip whose other side
    // would be less than a pixel)
    const QString by = u"min(1,min(%1/max(iw,ih),%2/min(iw,ih)))"_s.arg(longSide).arg(shortSide);
    return u"scale='max(2,trunc((iw*%1+0.5)/2)*2)':'max(2,trunc((ih*%1+0.5)/2)*2)'"_s.arg(by);
}

bool hasEncoder(const char *name)
{
    return avcodec_find_encoder_by_name(name) != nullptr;
}

bool hasDecoder(const char *name)
{
    return avcodec_find_decoder_by_name(name) != nullptr;
}

bool encoderWorks(const QByteArray &encoder, const QString &filter, const Options &options,
                  const QByteArray &hwDevice, const QString &hwNode)
{
    setUp();
    t_lastLog.clear();
    const AVCodec *codec = avcodec_find_encoder_by_name(encoder.constData());
    if (!codec)
        return false;
    QString error;
    Buffer device;
    if (!hwDevice.isEmpty()) {
        device = makeDevice(hwDevice, hwNode, &error);
        if (!device) {
            qCDebug(lcMedia) << encoder << hwNode << error;
            return false;
        }
    }
    Chain c;
    c.graph.reset(avfilter_graph_alloc());
    // half a second of black, as a short clip would arrive
    QString d = u"color=c=black:s=320x240:r=10:d=0.5"_s;
    if (!filter.isEmpty())
        d += u',' + filter;
    if (!filter.contains(u"format=") && !filter.contains(u"hwupload")) {
        const QString fmts = pixelFormats(codec);
        if (!fmts.isEmpty())
            d += u",format=pix_fmts="_s + fmts;
    }
    if (!linkChain(c, false, d, device.get(), &error)) {
        qCDebug(lcMedia) << encoder << hwNode << error;
        return false;
    }
    Codec e = openVideoEncoder(codec, c.sink, {10, 1}, false, options, &error);
    if (!e) {
        qCDebug(lcMedia) << encoder << hwNode << error;
        return false;
    }
    Frame f(av_frame_alloc());
    Packet p(av_packet_alloc());
    int packets = 0;
    const auto drain = [&] {
        while (avcodec_receive_packet(e.get(), p.get()) >= 0) {
            ++packets;
            av_packet_unref(p.get());
        }
    };
    while (av_buffersink_get_frame(c.sink, f.get()) >= 0) {
        f->pict_type = AV_PICTURE_TYPE_NONE;
        const int r = avcodec_send_frame(e.get(), f.get());
        av_frame_unref(f.get());
        if (r < 0) {
            qCDebug(lcMedia) << encoder << hwNode << errorText(r, "encode");
            return false;
        }
        drain();
    }
    avcodec_send_frame(e.get(), nullptr);
    drain();
    return packets > 0;
}

QByteArray decodeAudio(const QString &path, int rate, QString *error)
{
    QString err;
    Input in = openInput(path, &err);
    const int ai = in ? firstStream(in.get(), AVMEDIA_TYPE_AUDIO) : -1;
    if (ai < 0) {
        if (error)
            *error = err.isEmpty() ? u"no audio stream"_s : err;
        return {};
    }
    Codec dec = openDecoder(in->streams[ai], {}, &err);
    if (!dec) {
        if (error)
            *error = err;
        return {};
    }
    if (dec->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
        av_channel_layout_default(&dec->ch_layout, dec->ch_layout.nb_channels);
    AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
    SwrContext *raw = nullptr;
    int r = swr_alloc_set_opts2(&raw, &mono, AV_SAMPLE_FMT_S16, rate, &dec->ch_layout, dec->sample_fmt,
                                dec->sample_rate, 0, nullptr);
    Swr swr(raw);
    if (r < 0 || swr_init(swr.get()) < 0) {
        if (error)
            *error = u"resampler"_s;
        return {};
    }
    QByteArray samples;
    const auto convert = [&](const AVFrame *f) {
        const int room = swr_get_out_samples(swr.get(), f ? f->nb_samples : 0);
        if (room <= 0)
            return;
        const qsizetype at = samples.size();
        samples.resize(at + room * 2);
        uint8_t *outp = reinterpret_cast<uint8_t *>(samples.data() + at);
        const int got = swr_convert(swr.get(), &outp, room, f ? const_cast<const uint8_t **>(f->extended_data) : nullptr,
                                    f ? f->nb_samples : 0);
        samples.resize(at + qMax(0, got) * 2);
    };
    Packet p(av_packet_alloc());
    Frame f(av_frame_alloc());
    const auto receive = [&] {
        while (avcodec_receive_frame(dec.get(), f.get()) >= 0) {
            convert(f.get());
            av_frame_unref(f.get());
        }
    };
    while (av_read_frame(in.get(), p.get()) >= 0) {
        if (p->stream_index == ai && avcodec_send_packet(dec.get(), p.get()) >= 0)
            receive();
        av_packet_unref(p.get());
    }
    avcodec_send_packet(dec.get(), nullptr);
    receive();
    convert(nullptr);
    return samples;
}

bool isSilent(const QByteArray &pcm)
{
    // digital silence stays zeros through Opus; noise at -86 dB, far below
    // any microphone's, leaves a fifth of the samples other than zero
    const auto *s = reinterpret_cast<const qint16 *>(pcm.constData());
    const qsizetype n = pcm.size() / 2;
    qsizetype other = 0;
    for (qsizetype i = 0; i < n; ++i) {
        if (s[i] < -1 || s[i] > 1)
            return false;
        other += s[i] != 0;
    }
    return other * 100 <= n;
}

} // namespace media
