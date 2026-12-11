/* VIDEO.XOA's film (V1.19.0): FFmpeg 9.1 reads the document through the
 * kernel (an AVIOContext of our own, reading with doc_read), takes it
 * apart (MP4/MOV, MKV/WebM, AVI, MPEG-PS, MPEG-TS) and decodes its best
 * picture track and its best sound track. Decoded pictures wait in a short
 * queue; decoded sound goes to son.c's ring. One step of work at a time
 * (media_travaille), so that main.c keeps the screen, the pad and the sound
 * alive between two. The text it shows is in written French (Latin-1). */
#include "video.h"
#include <stdio.h>
#include <string.h>
#include "libavformat/avformat.h"
#include "libavformat/avio.h"
#include "libavformat/avio_internal.h"          /* V1.39.0: its reading memory set back (media_ouvre). */
#include "libavcodec/avcodec.h"
#include "libavutil/avutil.h"
#include "libavutil/cpu.h"
#include "libavutil/mathematics.h"
#include "libavutil/pixdesc.h"

#define FILE_IMAGES 4                           /* V1.23.1: 3 before; a little more ahead of the screen. */
#define TAMPON (64 * 1024)
#define PAQUETS 512                             /* Each track's packets read, not yet taken by its decoder... */
#define PAQUETS_OCTETS (24u << 20)              /* ... and all of them together, in bytes. */

/* A track's packets in the order read: the file mixes the tracks, and the
 * picture's decoder may be full while the sound's needs what comes after. */
struct file_paquets {
    AVPacket *p[PAQUETS];
    int premier, nombre;
};

static struct {
    AVFormatContext *format;
    AVIOContext *io;
    AVCodecContext *video, *audio;
    int video_index, audio_index;
    AVPacket *paquet;                           /* Where av_read_frame writes. */
    struct file_paquets fv, fa;
    uint32_t octets;                            /* In both queues. */
    AVFrame *recu;                              /* Where a decoder writes. */
    AVFrame *son_attente;                       /* A sound frame the ring could not take yet. */
    int son_la;
    AVFrame *images[FILE_IMAGES];
    int64_t images_ms[FILE_IMAGES];
    uint32_t images_serie[FILE_IMAGES], serie;  /* V1.23.2: each picture's own number, never 0, never given twice. */
    int premiere, nombre;
    int fin_lecture, video_vidange, audio_vidange, video_fini, audio_fini;
    int64_t depuis_ms;                          /* After a seek: what comes before is dropped. */
    uint64_t taille, position;                  /* V1.40.0: 64 bits, a DVD's film may pass 4 GiB. */
    uint32_t (*lire)(uint64_t at, void *out, uint32_t bytes);
} m;

struct media_infos media;
/* V1.23.3: the time the program's own thread spent giving packets to the pictures' decoder and taking
 * pictures from it (waiting for its threads, or decoding itself), in the processor's ticks, never set
 * back: main.c reads how much of each two seconds it is. */
uint32_t media_tics_decodage;

/* ---- FFmpeg's messages: kept quietly, the last error for the screen ---- */
static char derniere_erreur[96];

static void journal(void *avcl, int level, const char *fmt, va_list vl) {
    (void)avcl;
    if (level <= AV_LOG_ERROR) vsnprintf(derniere_erreur, sizeof(derniere_erreur), fmt, vl);
}

const char *media_derniere_erreur(void) { return derniere_erreur; }

/* ---- reading the document ---- */
static int lit(void *opaque, uint8_t *out, int bytes) {
    (void)opaque;
    if (m.position >= m.taille) return AVERROR_EOF;
    uint32_t n = (uint32_t)bytes;
    if ((uint64_t)n > m.taille - m.position) n = (uint32_t)(m.taille - m.position);
    uint32_t got = m.lire(m.position, out, n);
    if (!got) return AVERROR(EIO);              /* Its volume went away, or a read failed. */
    m.position += got;
    return (int)got;
}

static int64_t cherche(void *opaque, int64_t offset, int whence) {
    (void)opaque;
    int64_t at;
    switch (whence & ~AVSEEK_FORCE) {
    case AVSEEK_SIZE: return m.taille;
    case SEEK_SET: at = offset; break;
    case SEEK_CUR: at = (int64_t)m.position + offset; break;
    case SEEK_END: at = (int64_t)m.taille + offset; break;
    default: return AVERROR(EINVAL);
    }
    if (at < 0 || at > (int64_t)m.taille) return AVERROR(EINVAL);
    m.position = (uint64_t)at;
    return at;
}

static int64_t en_ms(int64_t t, AVRational base) {
    if (t == AV_NOPTS_VALUE) return -1;
    return av_rescale_q(t, base, (AVRational){1, 1000});
}

static void copie(char *out, size_t size, const char *text) {
    snprintf(out, size, "%s", text ? text : "");
}

/* The decoder's name as people know it. */
static const char *nom_courant(enum AVCodecID id) {
    switch (id) {
    case AV_CODEC_ID_H264: return "H.264";
    case AV_CODEC_ID_MPEG4: return "MPEG-4";
    case AV_CODEC_ID_H263: return "H.263";
    case AV_CODEC_ID_MPEG1VIDEO: return "MPEG-1";
    case AV_CODEC_ID_MPEG2VIDEO: return "MPEG-2";
    case AV_CODEC_ID_VP8: return "VP8";
    case AV_CODEC_ID_MJPEG: return "Motion JPEG";
    case AV_CODEC_ID_AAC: return "AAC";
    case AV_CODEC_ID_MP3: return "MP3";
    case AV_CODEC_ID_MP2: return "MP2";
    case AV_CODEC_ID_AC3: return "AC-3";
    case AV_CODEC_ID_VORBIS: return "Vorbis";
    default: return avcodec_get_name(id);
    }
}

static AVCodecContext *ouvre_decodeur(int index, const AVCodec *codec, int images) {
    AVStream *st = m.format->streams[index];
    AVCodecContext *c = avcodec_alloc_context3(codec);
    if (!c) return 0;
    if (avcodec_parameters_to_context(c, st->codecpar) < 0) { avcodec_free_context(&c); return 0; }
    c->pkt_timebase = st->time_base;
    /* V1.23.0: a heavy film's pictures (from about 720p: on the console, 50 to 80 ms each for H.264 on one
     * thread) decoded on several threads (FFmpeg's frame threads, apps/video/fils.c): all the tasks but one.
     * A smaller one is decoded fast enough on one; its tasks help its pictures to the screen. The sound: one. */
    /* V1.23.1: from 500 000 points (960 x 540), and on every task (video_fils_decodage). */
    int lourd = (int64_t)st->codecpar->width * st->codecpar->height >= 500000;
    c->thread_count = images && lourd ? video_fils_decodage() : 1;
    c->thread_type = FF_THREAD_FRAME;
    if (images) c->flags2 |= AV_CODEC_FLAG2_FAST;
    if (avcodec_open2(c, codec, 0) < 0) { avcodec_free_context(&c); return 0; }
    return c;
}

/* V1.20.0: av_get_cpu_flags is read by each decoder's set-up (avcodec_open2): -1 lets FFmpeg say what
 * the processor has (AltiVec, on the console: --disable-runtime-cpudetect), 0 keeps its C functions. */
void media_vectoriel(int oui) { av_force_cpu_flags(oui ? -1 : 0); }
int media_vectoriel_actif(void) { return (av_get_cpu_flags() & AV_CPU_FLAG_ALTIVEC) != 0; }

int media_ouvre(uint64_t taille, uint32_t (*lire)(uint64_t at, void *out, uint32_t bytes), char *pourquoi,
                size_t place) {
    memset(&m, 0, sizeof(m));
    memset(&media, 0, sizeof(media));
    m.taille = taille;
    m.lire = lire;
    m.video_index = m.audio_index = -1;
    m.depuis_ms = -1;
    derniere_erreur[0] = 0;
    av_log_set_callback(journal);
    av_log_set_level(AV_LOG_ERROR);
    uint8_t *tampon = av_malloc(TAMPON);
    m.format = avformat_alloc_context();
    m.paquet = av_packet_alloc();
    m.recu = av_frame_alloc();
    m.son_attente = av_frame_alloc();
    for (int i = 0; i < FILE_IMAGES; ++i) m.images[i] = av_frame_alloc();
    if (!tampon || !m.format || !m.paquet || !m.recu || !m.son_attente || !m.images[FILE_IMAGES - 1]) {
        av_free(tampon);
        copie(pourquoi, place, "Pas assez de m\xe9moire pour lire cette vid\xe9o.");
        return 0;
    }
    m.io = avio_alloc_context(tampon, TAMPON, 0, 0, lit, 0, cherche);
    if (!m.io) {
        av_free(tampon);
        copie(pourquoi, place, "Pas assez de m\xe9moire pour lire cette vid\xe9o.");
        return 0;
    }
    m.format->pb = m.io;
    m.format->flags |= AVFMT_FLAG_CUSTOM_IO;
    m.format->probesize = 4 * 1024 * 1024;
    m.format->max_analyze_duration = 5 * AV_TIME_BASE;
    if (avformat_open_input(&m.format, "", 0, 0) < 0) {
        copie(pourquoi, place, "Ce fichier n'est pas une vid\xe9o que ce lecteur sait lire.");
        return 0;
    }
    /* V1.39.0 (a film of the network drive stood still a minute): for a file it cannot name, FFmpeg's MP4 reader
     * (ff_configure_buffers_for_index) makes the reading memory twice as big as two tracks lie apart in it, up
     * to 16 MiB, and then fills it at once, each time it goes elsewhere in the file: a second on the key, half
     * a minute on the network drive. It is read 64 KiB at a time again, and a short jump read through no
     * further than FFmpeg's own (32 KiB, SHORT_SEEK_THRESHOLD of aviobuf.c). */
    ffiocontext(m.io)->orig_buffer_size = TAMPON;
    ffiocontext(m.io)->short_seek_threshold = 32 * 1024;
    if (avformat_find_stream_info(m.format, 0) < 0) {
        copie(pourquoi, place, "Cette vid\xe9o est abim\xe9" "e ou incompl\xe8te.");
        return 0;
    }
    const AVCodec *vc = 0, *ac = 0;
    m.video_index = av_find_best_stream(m.format, AVMEDIA_TYPE_VIDEO, -1, -1, &vc, 0);
    if (m.video_index < 0) {
        int sans_decodeur = -1;
        for (unsigned i = 0; i < m.format->nb_streams; ++i)
            if (m.format->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) { sans_decodeur = (int)i; break; }
        if (sans_decodeur >= 0)
            snprintf(pourquoi, place, "Format d'image non pris en charge : %s.",
                     nom_courant(m.format->streams[sans_decodeur]->codecpar->codec_id));
        else
            copie(pourquoi, place, "Ce fichier ne contient pas d'image.");
        return 0;
    }
    AVCodecParameters *vp = m.format->streams[m.video_index]->codecpar;
    if (vp->width <= 0 || vp->height <= 0 || vp->width > 1920 || vp->height > 1088) {
        snprintf(pourquoi, place, "Vid\xe9o trop grande (%d x %d) : 1920 x 1080 au plus.", vp->width, vp->height);
        return 0;
    }
    m.video = ouvre_decodeur(m.video_index, vc, 1);
    if (!m.video) {
        snprintf(pourquoi, place, "Le d\xe9" "codeur %s n'a pas pu d\xe9marrer.", nom_courant(vp->codec_id));
        return 0;
    }
    m.audio_index = av_find_best_stream(m.format, AVMEDIA_TYPE_AUDIO, -1, m.video_index, &ac, 0);
    if (m.audio_index >= 0) {
        m.audio = ouvre_decodeur(m.audio_index, ac, 0);
        if (!m.audio) m.audio_index = -1;
    }
    /* V1.39.0: the tracks it does not play (other sounds, subtitles) are no longer read: less to bring, and
     * no jump to a subtitle kept far from its time. */
    for (unsigned i = 0; i < m.format->nb_streams; ++i)
        if ((int)i != m.video_index && (int)i != m.audio_index) m.format->streams[i]->discard = AVDISCARD_ALL;
    /* What the screen tells about it. */
    media.largeur = vp->width;
    media.hauteur = vp->height;
    AVRational sar = av_guess_sample_aspect_ratio(m.format, m.format->streams[m.video_index], 0);
    media.aspect_num = sar.num > 0 ? sar.num : 1;
    media.aspect_den = sar.den > 0 ? sar.den : 1;
    AVRational rate = av_guess_frame_rate(m.format, m.format->streams[m.video_index], 0);
    media.images_par_seconde_x100 = rate.num > 0 && rate.den > 0 ? (int)((int64_t)rate.num * 100 / rate.den) : 0;
    media.duree_ms = m.format->duration > 0 ? m.format->duration / 1000 : 0;
    copie(media.image, sizeof(media.image), nom_courant(vp->codec_id));
    if (m.audio_index >= 0) copie(media.son, sizeof(media.son), nom_courant(m.format->streams[m.audio_index]->codecpar->codec_id));
    copie(media.conteneur, sizeof(media.conteneur), m.format->iformat ? m.format->iformat->name : "");
    AVDictionaryEntry *titre = av_dict_get(m.format->metadata, "title", 0, 0);
    if (titre) copie(media.titre, sizeof(media.titre), titre->value);
    media.depart_ms = m.format->start_time != AV_NOPTS_VALUE ? m.format->start_time / 1000 : 0;
    return 1;
}

static void file_vide(struct file_paquets *f) {
    while (f->nombre) {
        AVPacket *p = f->p[f->premier];
        m.octets -= (uint32_t)p->size;
        av_packet_free(&f->p[f->premier]);
        f->premier = (f->premier + 1) % PAQUETS;
        --f->nombre;
    }
    f->premier = 0;
}

void media_ferme(void) {
    file_vide(&m.fv);
    file_vide(&m.fa);
    for (int i = 0; i < FILE_IMAGES; ++i) av_frame_free(&m.images[i]);
    av_frame_free(&m.recu);
    av_frame_free(&m.son_attente);
    av_packet_free(&m.paquet);
    avcodec_free_context(&m.video);
    avcodec_free_context(&m.audio);
    if (m.format) avformat_close_input(&m.format);
    if (m.io) {
        av_freep(&m.io->buffer);
        avio_context_free(&m.io);
    }
    memset(&m, 0, sizeof(m));
}

int media_a_du_son(void) { return m.audio_index >= 0; }
int media_images_en_attente(void) { return m.nombre; }
/* V1.23.1: no more picture can wait (the queue is full), or none will come. */
int media_images_pleines(void) { return m.nombre >= FILE_IMAGES || m.video_fini || !m.video; }
int media_fini(void) { return m.video_fini && (m.audio_index < 0 || m.audio_fini) && !m.nombre && !m.son_la; }

/* The next picture, its place in the film in ms; 0 when none is ready. */
AVFrame *media_image(int64_t *ms) {
    if (!m.nombre) return 0;
    *ms = m.images_ms[m.premiere];
    return m.images[m.premiere];
}

/* V1.23.2: the next picture's own number (0: none waits): main.c prepares it ahead and must know it again. */
uint32_t media_image_serie(void) { return m.nombre ? m.images_serie[m.premiere] : 0; }

void media_image_vue(void) {
    if (!m.nombre) return;
    av_frame_unref(m.images[m.premiere]);
    m.premiere = (m.premiere + 1) % FILE_IMAGES;
    --m.nombre;
}

/* Picture decoding made lighter when it falls behind (0: none, 1: the
 * loop filter of pictures nothing refers to, 2: of all; V1.23.1: 3, and the
 * pictures nothing refers to skipped: until then level 2 did both, and a
 * film lost pictures it could have kept). */
void media_allege(int niveau) {
    if (!m.video) return;
    m.video->skip_loop_filter = niveau >= 2 ? AVDISCARD_ALL : niveau == 1 ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
    m.video->skip_frame = niveau >= 3 ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
}

/* V1.23.1: the level a film starts at: a heavy H.264 one without its loop filter (on the console that
 * filter is a third of its decoding, and with it a 720p film does not hold its 25 pictures a second);
 * main.c tries to give it back once the film plays well. */
int media_allege_depart(void) {
    if (!m.video || m.video->codec_id != AV_CODEC_ID_H264) return 0;
    return (int64_t)m.video->width * m.video->height >= 500000 ? 2 : 0;
}

static int64_t temps_image(const AVFrame *f) {
    int64_t t = f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
    return en_ms(t, m.format->streams[m.video_index]->time_base);
}

/* One step of work: a picture or a sound frame taken from a decoder, a
 * packet given to one, or a packet read. Returns 0 when nothing more can be
 * done now (the queue of pictures and the sound's ring are full, or the
 * film is over), -1 when the document can no longer be read. */
int media_travaille(int veut_images) {
    if (m.video && !m.video_fini && m.nombre < FILE_IMAGES && veut_images) {
        uint32_t t = video_tic();
        int r = avcodec_receive_frame(m.video, m.recu);
        mesure.image_recu += video_tic() - t;
        media_tics_decodage += video_tic() - t;
        if (r == 0) {
            ++mesure.images;
            int64_t ms = temps_image(m.recu);
            if (m.depuis_ms >= 0 && ms >= 0 && ms + 1 < m.depuis_ms) { av_frame_unref(m.recu); return 1; }
            int at = (m.premiere + m.nombre) % FILE_IMAGES;
            av_frame_move_ref(m.images[at], m.recu);
            m.images_ms[at] = ms;
            m.images_serie[at] = ++m.serie ? m.serie : ++m.serie;
            ++m.nombre;
            return 1;
        }
        if (r == AVERROR_EOF) m.video_fini = 1;
    }
    /* A sound frame the ring refused: before any other (the pictures above never wait for it). */
    if (m.son_la) {
        if (son_ajoute(m.son_attente, -1)) {
            av_frame_unref(m.son_attente);
            m.son_la = 0;
            return 1;
        }
    } else if (m.audio && !m.audio_fini && son_place() > 8192u) {
        uint32_t debut = video_tic();
        int r = avcodec_receive_frame(m.audio, m.recu);
        mesure.son += video_tic() - debut;
        if (r == 0) {
            int64_t t = m.recu->best_effort_timestamp != AV_NOPTS_VALUE ? m.recu->best_effort_timestamp : m.recu->pts;
            int64_t ms = en_ms(t, m.format->streams[m.audio_index]->time_base);
            if (m.depuis_ms >= 0 && ms >= 0 && ms + 40 < m.depuis_ms) { av_frame_unref(m.recu); return 1; }
            if (!son_ajoute(m.recu, ms)) {
                av_frame_move_ref(m.son_attente, m.recu);
                m.son_la = 1;
            } else {
                av_frame_unref(m.recu);
            }
            return 1;
        }
        if (r == AVERROR_EOF) m.audio_fini = 1;
    }
    /* A packet to each decoder that takes one (EAGAIN: it must give first). */
    int donne = 0;
    uint32_t t = video_tic();
    int envoye = m.fv.nombre ? avcodec_send_packet(m.video, m.fv.p[m.fv.premier]) : AVERROR(EAGAIN);
    mesure.image_envoi += video_tic() - t;
    media_tics_decodage += video_tic() - t;
    if (m.fv.nombre && envoye != AVERROR(EAGAIN)) {
        m.octets -= (uint32_t)m.fv.p[m.fv.premier]->size;
        av_packet_free(&m.fv.p[m.fv.premier]);
        m.fv.premier = (m.fv.premier + 1) % PAQUETS;
        --m.fv.nombre;
        donne = 1;
    }
    t = video_tic();
    envoye = m.fa.nombre ? avcodec_send_packet(m.audio, m.fa.p[m.fa.premier]) : AVERROR(EAGAIN);
    mesure.son += video_tic() - t;
    if (m.fa.nombre && envoye != AVERROR(EAGAIN)) {
        m.octets -= (uint32_t)m.fa.p[m.fa.premier]->size;
        av_packet_free(&m.fa.p[m.fa.premier]);
        m.fa.premier = (m.fa.premier + 1) % PAQUETS;
        --m.fa.nombre;
        donne = 1;
    }
    if (donne) return 1;
    if (m.fin_lecture) {                        /* Everything read and given: the decoders give what they hold. */
        if (!m.fv.nombre && !m.video_vidange) { avcodec_send_packet(m.video, 0); m.video_vidange = 1; return 1; }
        if (m.audio && !m.fa.nombre && !m.audio_vidange) { avcodec_send_packet(m.audio, 0); m.audio_vidange = 1; return 1; }
        if (!m.audio) m.audio_fini = 1;
        return 0;
    }
    /* Read on only while a track waits for its packets, and within the queues' room. */
    int image_manque = !m.fv.nombre && m.nombre < FILE_IMAGES;
    int son_manque = m.audio && !m.fa.nombre && son_place() > 8192u;
    if (!image_manque && !son_manque) return 0;
    if (m.fv.nombre >= PAQUETS || m.fa.nombre >= PAQUETS || m.octets > PAQUETS_OCTETS) return 0;
    t = video_tic();
    int r = av_read_frame(m.format, m.paquet);
    mesure.lecture += video_tic() - t;
    if (r == AVERROR_EOF || (r < 0 && m.position >= m.taille)) { m.fin_lecture = 1; return 1; }
    if (r < 0) return r == AVERROR(EAGAIN) ? 1 : -1;
    struct file_paquets *f = m.paquet->stream_index == m.video_index ? &m.fv
                           : (m.audio && m.paquet->stream_index == m.audio_index) ? &m.fa : 0;
    AVPacket *garde = f ? av_packet_alloc() : 0;
    if (!garde) { av_packet_unref(m.paquet); return 1; }   /* Another track, or no memory: let go. */
    av_packet_move_ref(garde, m.paquet);
    f->p[(f->premier + f->nombre) % PAQUETS] = garde;
    ++f->nombre;
    m.octets += (uint32_t)garde->size;
    return 1;
}

/* To `ms` in the film: the key picture before it, then what comes before
 * `ms` is decoded and dropped. Returns 0 when the film could not go there. */
int media_cherche(int64_t ms) {
    if (ms < 0) ms = 0;
    if (media.duree_ms && ms > media.duree_ms) ms = media.duree_ms;
    int64_t cible = (ms + media.depart_ms) * 1000;   /* AV_TIME_BASE */
    int r = avformat_seek_file(m.format, -1, INT64_MIN, cible, cible, AVSEEK_FLAG_BACKWARD);
    if (r < 0) r = av_seek_frame(m.format, -1, cible, AVSEEK_FLAG_BACKWARD);
    if (r < 0) return 0;
    avcodec_flush_buffers(m.video);
    if (m.audio) avcodec_flush_buffers(m.audio);
    while (m.nombre) media_image_vue();
    file_vide(&m.fv);
    file_vide(&m.fa);
    if (m.son_la) { av_frame_unref(m.son_attente); m.son_la = 0; }
    m.fin_lecture = m.video_vidange = m.audio_vidange = m.video_fini = m.audio_fini = 0;
    m.depuis_ms = ms + media.depart_ms;
    son_vide(son_frequence());
    return 1;
}

/* The kind of the next picture's planes, for image.c; 0 when it is not
 * one image.c knows. */
int media_source(const AVFrame *f, struct image_source *s) {
    const AVPixFmtDescriptor *d = av_pix_fmt_desc_get(f->format);
    if (!d || (d->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM | AV_PIX_FMT_FLAG_HWACCEL)))
        return 0;
    int bits = d->comp[0].depth;
    if (bits != 8 && bits != 10 && bits != 12) return 0;
    if (bits > 8 && (d->flags & AV_PIX_FMT_FLAG_BE) != (HAVE_BIGENDIAN_VIDEO ? AV_PIX_FMT_FLAG_BE : 0)) return 0;
    if (d->nb_components == 1) s->sorte = IMAGE_GRIS;
    else if (d->nb_components >= 3 && !(d->flags & AV_PIX_FMT_FLAG_PLANAR)) return 0;
    else if (d->log2_chroma_w == 1 && d->log2_chroma_h == 1) s->sorte = IMAGE_420;
    else if (d->log2_chroma_w == 1 && d->log2_chroma_h == 0) s->sorte = IMAGE_422;
    else if (d->log2_chroma_w == 0 && d->log2_chroma_h == 0) s->sorte = IMAGE_444;
    else return 0;
    for (int i = 0; i < 3; ++i) {
        s->plan[i] = f->data[i];
        s->pas[i] = f->linesize[i];
    }
    s->largeur = f->width;
    s->hauteur = f->height;
    s->bits = bits;
    s->pleine = f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P ||
                f->format == AV_PIX_FMT_YUVJ422P || f->format == AV_PIX_FMT_YUVJ444P;
    s->bt709 = f->colorspace == AVCOL_SPC_BT709 || (f->colorspace == AVCOL_SPC_UNSPECIFIED && f->height >= 720);
    return 1;
}
