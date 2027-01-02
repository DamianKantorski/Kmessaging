// Audio and video through FFmpeg's libraries (libavformat, libavcodec,
// libavfilter, libswresample), in the app itself: what the ffmpeg and ffprobe
// programs did for the outbox (probing, remuxing, H.264 with a hardware
// encoder), the animated stickers (WebM to animated WebP) and the voice
// messages' waveforms. Every call blocks: run it on a worker thread.
#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <utility>
#include <vector>

namespace media {

// what a file holds (the first video stream that is not a cover picture, the
// first audio stream); width and height as shown, rotation applied
struct Info {
    bool ok = false;
    QString format;   // the demuxer's names, "mov,mp4,m4a,3gp,3g2,mj2"
    QString video;    // codec names, "h264"; empty without one
    QString audio;
    int width = 0;
    int height = 0;
    double duration = 0; // seconds
};
Info probe(const QString &path);

using Options = std::vector<std::pair<QByteArray, QByteArray>>;

// one input to one output: its first video stream (filtered and encoded, or
// copied) and, optionally, its first audio stream (copied, or AAC)
struct Job {
    QString input;
    QString output;
    QByteArray format;           // the muxer: "mp4", "webp"
    Options formatOptions;       // movflags=+faststart, loop=0
    Options metadata;            // title=...

    QByteArray videoDecoder;     // a decoder by name ("libvpx-vp9"); empty: the stream's own
    bool copyVideo = false;      // the packets as they are
    QByteArray videoTag;         // a codec tag for the copy ("hvc1")
    QString videoFilter;         // libavfilter's syntax, after the rotation; empty: none
    QByteArray videoEncoder;     // "libx264", "h264_nvenc"...
    Options videoOptions;        // the encoder's (preset=p5, crf=22)
    QByteArray hwDevice;         // "vaapi", "qsv", "d3d11va": a device for hwupload
    QString hwNode;              // its node or adapter ("/dev/dri/renderD128"); empty: the default

    enum Audio { NoAudio, CopyAudio, AacAudio, OpusAudio } audio = NoAudio;
    int audioBitrate = 128000;
    bool noVideo = false;        // the sound alone
};

// false with *error (the library's last complaint) on failure; "cancelled"
// when cancelled turned true. progress gets 0..1 against the input's length.
bool run(const Job &job, const std::atomic_bool &cancelled, const std::function<void(double)> &progress,
         QString *error);

// a frame to stand for the whole video, upright, at most side x side (never
// larger than it is): the first that is not dark, of its first moments; null
// when there is none to be had
QImage stillOf(const QString &path, int side, QString *error = nullptr);

// the filter that scales a picture down into longSide x shortSide (upright
// ones into it turned), its shape kept, to even sizes; never up
QString scaleIntoBox(int longSide, int shortSide);

// what a video of that many seconds, with sound of audioBitrate (0: none), may
// be for its file to stay within bytes: bits a second for the picture, and the
// box it still looks well in at that rate. bitrate 0: no picture worth sending
// fits
struct Fit {
    int bitrate = 0;
    int longSide = 0;
    int shortSide = 0;
};
Fit fitInto(qint64 bytes, double seconds, int audioBitrate);
// the box for a rate, full HD down to SD (854x480)
Fit fitRate(int bitrate);

// whether this build of the libraries has the encoder / decoder
bool hasEncoder(const char *name);
bool hasDecoder(const char *name);

// a test: a few black frames through the filter and the encoder, as a job
// would send them (a hardware encoder can be built in and still have no GPU
// or driver to run on)
bool encoderWorks(const QByteArray &encoder, const QString &filter, const Options &options,
                  const QByteArray &hwDevice = {}, const QString &hwNode = {});

// a recording as AAC in ADTS, the one form Signal's apps take for a voice
// message
bool toAac(const QString &from, const QString &to, QString *error = nullptr);
// a recording as Opus in Ogg, what the networks take for a voice message:
// Qt's recorder writes another codec where it has no Opus (Android)
bool toOpus(const QString &from, const QString &to, QString *error = nullptr);

// the file's first audio stream as signed 16-bit mono samples at rate Hz
QByteArray decodeAudio(const QString &path, int rate, QString *error = nullptr);
// such samples with no sound at all in them, or none: a microphone that is
// not there (a virtual machine's), is muted, or that the system keeps from
// the app. A real one's noise, however faint, is a sound
bool isSilent(const QByteArray &pcm);

} // namespace media
