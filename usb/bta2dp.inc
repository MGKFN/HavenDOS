/* usb/bta2dp.inc -- v0.9.20.4: Bluetooth headphones (A2DP).
   Included by usb/bthost.c.

   Kyan, 23 Dec: "bluetooth idk connect to mice ig or earpods". Sound to
   headphones is A2DP, which is three things:

     AVDTP     the signalling, on an L2CAP channel (PSM 0x19): find the
               headphones' "sink" (DISCOVER), what it can decode
               (GET_CAPABILITIES), tell it what it will get
               (SET_CONFIGURATION: SBC, 48 kHz, joint stereo, 16 blocks,
               8 subbands, a bitpool it accepts), OPEN, a second L2CAP
               channel for the sound itself, and START. Headphones that
               reconnect by themselves do it the other way round, so the
               same messages are answered too, as the "source" (SEID 1).
     SBC       usb/sbc.c: 128 samples a frame, ~119 bytes at bitpool 53.
     RTP       each packet on the media channel is an RTP header (12
               bytes), one byte saying how many SBC frames follow, and
               the frames -- as many as fit the headphones' MTU.

   To the mixer (kernel/sound.c) the headphones are one more output: a
   ring of 48 kHz stereo, and a read position this file moves on as the
   clock says the headphones have played it. Each run of the pump encodes
   what is due and sends it, a packet or two at a time; the headphones
   buffer some 100-200 ms themselves. When they go, the output goes and
   the mixer is back on the speakers.

   Not here yet: AVRCP (the headphones' own play/pause and volume
   buttons), the headset profile (their microphone), AAC, and an SDP
   record of our own (headphones that insist on reading it first). */
#include "../include/sbc.h"
#include "../include/sound.h"

#define AV_SEID   1                    /* our one stream end point: a source */

enum { AV_NONE, AV_DISCOVER, AV_GETCAP, AV_SETCONF, AV_OPEN, AV_MEDIA, AV_START, AV_STREAMING };

/* the stream: one pair of headphones at a time */
static conn_t   *g_av;                 /* the connection that streams     */
static sbc_enc_t g_sbc;
static uint8_t   g_av_ring[48000 * 4] __attribute__((aligned(16)));   /* 1 s */
static uint32_t  g_av_rd;              /* bytes: what has been sent       */
static uint32_t  g_av_t0, g_av_frames; /* when it started; frames sent    */
static uint16_t  g_av_seq;
static uint32_t  g_av_ts;
static int       g_av_out = -1;        /* the mixer's index, -1 none      */
static char      g_av_name[56];
static uint32_t  g_av_pkts, g_av_drops;

static int g_av_live;                  /* the mixer plays through us now  */
static uint32_t av_pos(void) { return g_av_rd; }
static int  av_start_out(void) { g_av_live = 1; return 0; }
static void av_stop_out(void) { g_av_live = 0; }
static snd_out_t g_av_snd = { g_av_name, g_av_ring, sizeof g_av_ring, av_pos, 0, av_stop_out, av_start_out, 0 };

/* the big ones: media packets, up to the ACL size, in a queue of their own */
#define MQ 6
static uint8_t g_mq[MQ][1100];
static int     g_mqn[MQ], g_mqh, g_mqt;

static void media_flush(void)
{
    while (g_mqh != g_mqt && g_acl_free > 0 && g_txh == g_txt) {   /* signalling goes first */
        if (bt_acl_send(g_mq[g_mqh], g_mqn[g_mqh]) < 0) break;
        g_acl_free--;
        g_mqh = (g_mqh + 1) % MQ;
    }
}

static void av_cmd(conn_t *c, uint8_t sigid, const uint8_t *d, int n)
{
    uint8_t b[64];
    c->av_label = (uint8_t)((c->av_label + 1) & 15);
    b[0] = (uint8_t)(c->av_label << 4);                 /* single packet, command */
    b[1] = sigid;
    if (n) memcpy(b + 2, d, (uint32_t)n);
    l2_send(c, c->avs.rcid, b, 2 + n);
}
static void av_rsp(conn_t *c, uint8_t label, uint8_t sigid, int accept, const uint8_t *d, int n)
{
    uint8_t b[64];
    b[0] = (uint8_t)((label << 4) | (accept ? 2 : 3));
    b[1] = sigid;
    if (n) memcpy(b + 2, d, (uint32_t)n);
    l2_send(c, c->avs.rcid, b, 2 + n);
}

static void av_fail(conn_t *c, const char *why)
{
    c->av = AV_NONE;
    if (pairing_this(c->addr)) pj_fail(why);
    else say("%s: %s", dev_name(c->dev, c->addr), why);
}

/* our SBC capabilities: 48 kHz, stereo or joint, 16 blocks, 8 subbands,
   loudness, bitpool 2..53 */
static int av_our_caps(uint8_t *p)
{
    p[0] = 0x01; p[1] = 0;                              /* media transport */
    p[2] = 0x07; p[3] = 6; p[4] = 0x00; p[5] = 0x00;    /* media codec: audio, SBC */
    p[6] = 0x10 | 0x02 | 0x01; p[7] = 0x10 | 0x04 | 0x01; p[8] = 2; p[9] = 53;
    return 10;
}

/* pick a configuration from what the sink said it can do (the SBC
   information element's four bytes); 0 if it cannot take ours */
static int av_choose(conn_t *c, const uint8_t *sbc)
{
    if (!(sbc[0] & 0x10)) return 0;                     /* no 48 kHz */
    if (!(sbc[1] & 0x10) || !(sbc[1] & 0x04) || !(sbc[1] & 0x01)) return 0;
    c->av_mode = (sbc[0] & 0x01) ? SBC_JOINT : (sbc[0] & 0x02) ? SBC_STEREO : 0;
    if (!c->av_mode) return 0;
    int bp = 53;
    if (bp > sbc[3]) bp = sbc[3];
    if (bp < sbc[2]) return 0;
    c->av_bitpool = (uint8_t)bp;
    return 1;
}

static void av_config_elem(conn_t *c, uint8_t *p)
{
    p[0] = 0x10 | (c->av_mode == SBC_JOINT ? 0x01 : 0x02);
    p[1] = 0x10 | 0x04 | 0x01;
    p[2] = 2; p[3] = c->av_bitpool;
}

/* the stream is on: the mixer plays here */
static void av_go(conn_t *c)
{
    c->av = AV_STREAMING;
    g_av = c;
    sbc_enc_init(&g_sbc, SBC_48K, c->av_mode, c->av_bitpool);
    memset(g_av_ring, 0, sizeof g_av_ring);
    g_av_rd = 0; g_av_frames = 0; g_av_t0 = boot_ms();
    g_mqh = g_mqt = 0;
    klog_snprintf(g_av_name, sizeof g_av_name, "Bluetooth: %s", dev_name(c->dev, c->addr));
    if (g_av_out < 0) g_av_out = snd_register(&g_av_snd);
    klog(KLOG_OK, "bt: streaming to %s: SBC %s, bitpool %u, MTU %u",
         bt_addr_str(c->addr), c->av_mode == SBC_JOINT ? "joint stereo" : "stereo", c->av_bitpool, c->avm.rmtu);
    if (!c->hid_up) {
        c->hid_up = 1;
        if (pairing_this(c->addr)) {
            int i = dev_add(c->addr, 0, 0, BTK_AUDIO, g_pj.name);
            if (g_pj.have_key) { memcpy(g_dev[i].key, g_pj.key, 16); g_dev[i].key_type = g_pj.key_type; g_dev[i].have_key = 1; }
            store_save();
            c->dev = i;
            g_pj.stage = PJ_DONE; g_pj.result = 1;
            say("Paired and connected: %s. Sound plays there now.", dev_name(i, c->addr));
        } else say("Connected: %s. Sound plays there now.", dev_name(c->dev, c->addr));
    }
}

static void av_end(conn_t *c)
{
    if (g_av != c) return;
    g_av = 0;
    if (g_av_out >= 0) { snd_unregister(&g_av_snd); g_av_out = -1; }
    g_mqh = g_mqt = 0;
}

/* encode and send what the clock says is due (from bthost_tick) */
static void av_tick(void)
{
    /* headphones that called us usually open the sound channel
       themselves; if one has not after 3 s, we do */
    for (int i = 0; i < MAXCONN; i++) {
        conn_t *k = &g_conn[i];
        if (!k->used || k->le || !k->encrypted || k->dev < 0 || g_dev[k->dev].kind != BTK_AUDIO) continue;
        if (k->avs.st == CH_NONE && !k->av && boot_ms() - k->up_ms > 3000u) { k->ours = 1; ch_open(k, &k->avs, PSM_AVDTP_); }
    }
    conn_t *c = g_av;
    if (!c || c->av != AV_STREAMING || c->avm.st != CH_OPEN) return;
    int fl = sbc_frame_bytes(&g_sbc);
    int mtu = c->avm.rmtu ? c->avm.rmtu : 672;
    if (mtu > g_acl_len - 4) mtu = g_acl_len - 4;
    if (mtu > (int)sizeof g_mq[0] - 8) mtu = (int)sizeof g_mq[0] - 8;
    int per = (mtu - 13) / fl;
    if (per < 1) per = 1;
    if (per > 15) per = 15;
    /* frames the headphones have had time to play, plus 40 ms ahead */
    uint32_t due = (boot_ms() - g_av_t0 + 40u) * 48u;
    for (int k = 0; k < 4 && g_av_frames + (uint32_t)per * 128u <= due; k++) {
        if ((g_mqt + 1) % MQ == g_mqh) {                /* they are not taking it: let it go */
            g_mqh = (g_mqh + 1) % MQ; g_av_drops++;
        }
        uint8_t *b = g_mq[g_mqt];
        uint8_t *p = b + 8;                             /* ACL 4 + L2CAP 4 */
        p[0] = 0x80; p[1] = 0x60;                       /* RTP 2, payload type 96 */
        p[2] = (uint8_t)(g_av_seq >> 8); p[3] = (uint8_t)g_av_seq; g_av_seq++;
        p[4] = (uint8_t)(g_av_ts >> 24); p[5] = (uint8_t)(g_av_ts >> 16); p[6] = (uint8_t)(g_av_ts >> 8); p[7] = (uint8_t)g_av_ts;
        p[8] = 0; p[9] = 0; p[10] = 0; p[11] = 1;       /* SSRC 1 */
        p[12] = (uint8_t)per;
        int n = 13;
        for (int f = 0; f < per; f++) {
            int16_t pcm[256];
            if (g_av_live)
                for (int i = 0; i < 256; i++) {         /* 128 frames out of the ring */
                    pcm[i] = *(int16_t *)(g_av_ring + g_av_rd);
                    g_av_rd = (g_av_rd + 2u) % sizeof g_av_ring;
                }
            else memset(pcm, 0, sizeof pcm);            /* another output plays: silence */
            n += sbc_encode(&g_sbc, pcm, p + n);
        }
        g_av_ts += (uint32_t)per * 128u;
        g_av_frames += (uint32_t)per * 128u;
        w16(b, (uint16_t)(c->handle | (0x2 << 12)));
        w16(b + 2, (uint16_t)(n + 4));
        w16(b + 4, (uint16_t)n); w16(b + 6, c->avm.rcid);
        g_mqn[g_mqt] = n + 8;
        g_mqt = (g_mqt + 1) % MQ;
        g_av_pkts++;
    }
    /* a long gap (the machine was busy): start again from now rather than
       send seconds of sound in a rush */
    if (due > g_av_frames + 48000u) { g_av_t0 = boot_ms(); g_av_frames = 0; }
    media_flush();
}

/* the signalling channel is open: we start (as the one who called) */
static void av_begin(conn_t *c)
{
    av_cmd(c, 0x01, 0, 0);                              /* DISCOVER */
    c->av = AV_DISCOVER;
}

/* answers to our commands */
static void av_response(conn_t *c, uint8_t type, uint8_t sigid, const uint8_t *d, int n)
{
    if (type == 3 || type == 1) {                       /* rejected */
        klog(KLOG_WARN, "bt: AVDTP %2x rejected (%2x)", sigid, n > 0 ? d[n - 1] : 0);
        if (sigid == 0x07 && c->av == AV_START) return; /* START refused: they will start it */
        av_fail(c, "the headphones refused the sound connection.");
        return;
    }
    switch (sigid) {
    case 0x01:                                          /* DISCOVER: their stream end points */
        if (c->av != AV_DISCOVER) break;
        for (int i = 0; i + 1 < n; i += 2) {
            int seid = d[i] >> 2, inuse = (d[i] >> 1) & 1, media = d[i + 1] >> 4, sink = (d[i + 1] >> 3) & 1;
            if (media == 0 && sink && !inuse) {
                c->av_rseid = (uint8_t)seid;
                uint8_t q = (uint8_t)(seid << 2);
                av_cmd(c, 0x02, &q, 1);                 /* GET_CAPABILITIES */
                c->av = AV_GETCAP;
                return;
            }
        }
        av_fail(c, "it has no free audio sink (is it playing from another device?).");
        break;
    case 0x02: {                                        /* GET_CAPABILITIES */
        if (c->av != AV_GETCAP) break;
        const uint8_t *sbc = 0;
        for (int i = 0; i + 1 < n; ) {
            int cat = d[i], len = d[i + 1];
            if (i + 2 + len > n) break;
            if (cat == 0x07 && len >= 6 && (d[i + 2] >> 4) == 0 && d[i + 3] == 0x00) sbc = d + i + 4;
            i += 2 + len;
        }
        if (!sbc || !av_choose(c, sbc)) { av_fail(c, "it does not take the sound format HavenDOS sends (SBC at 48 kHz)."); break; }
        uint8_t q[12];
        q[0] = (uint8_t)(c->av_rseid << 2); q[1] = AV_SEID << 2;
        q[2] = 0x01; q[3] = 0;
        q[4] = 0x07; q[5] = 6; q[6] = 0x00; q[7] = 0x00; av_config_elem(c, q + 8);
        av_cmd(c, 0x03, q, 12);                         /* SET_CONFIGURATION */
        c->av = AV_SETCONF;
        break;
    }
    case 0x03: {                                        /* SET_CONFIGURATION accepted */
        if (c->av != AV_SETCONF) break;
        uint8_t q = (uint8_t)(c->av_rseid << 2);
        av_cmd(c, 0x06, &q, 1);                         /* OPEN */
        c->av = AV_OPEN;
        break;
    }
    case 0x06:                                          /* OPEN accepted: the media channel */
        if (c->av != AV_OPEN) break;
        c->av = AV_MEDIA;
        ch_open(c, &c->avm, PSM_AVDTP_);
        break;
    case 0x07:                                          /* START accepted */
        if (c->av == AV_START) av_go(c);
        break;
    default: break;
    }
}

/* commands from the headphones */
static void av_command(conn_t *c, uint8_t label, uint8_t sigid, const uint8_t *d, int n)
{
    switch (sigid) {
    case 0x01: {                                        /* DISCOVER: our source */
        uint8_t r[2] = { (uint8_t)((AV_SEID << 2) | (g_av && g_av != c ? 2 : 0)), 0x00 };
        av_rsp(c, label, sigid, 1, r, 2);
        break;
    }
    case 0x02: case 0x0C: {                             /* GET_(ALL_)CAPABILITIES */
        uint8_t r[12]; int k = av_our_caps(r);
        av_rsp(c, label, sigid, 1, r, k);
        break;
    }
    case 0x03: {                                        /* SET_CONFIGURATION, theirs */
        const uint8_t *sbc = 0;
        for (int i = 2; i + 1 < n; ) {
            int cat = d[i], len = d[i + 1];
            if (i + 2 + len > n) break;
            if (cat == 0x07 && len >= 6 && d[i + 3] == 0x00) sbc = d + i + 4;
            i += 2 + len;
        }
        if (n >= 2) c->av_rseid = d[1] >> 2;
        if (!sbc || !(sbc[0] & 0x10) || !(sbc[1] & 0x10) || !(sbc[1] & 0x04)) {
            uint8_t r[2] = { 0x07, 0xC3 };              /* codec: not what we can send */
            av_rsp(c, label, sigid, 0, r, 2);
            break;
        }
        c->av_mode = (sbc[0] & 0x01) ? SBC_JOINT : SBC_STEREO;
        c->av_bitpool = sbc[3] > 53 ? 53 : sbc[3];
        if (c->av_bitpool < 2) c->av_bitpool = 2;
        av_rsp(c, label, sigid, 1, 0, 0);
        c->av = AV_OPEN;
        break;
    }
    case 0x04: {                                        /* GET_CONFIGURATION */
        uint8_t r[10]; r[0] = 0x01; r[1] = 0; r[2] = 0x07; r[3] = 6; r[4] = 0; r[5] = 0; av_config_elem(c, r + 6);
        av_rsp(c, label, sigid, 1, r, 10);
        break;
    }
    case 0x06:                                          /* OPEN: they will open the media channel */
        av_rsp(c, label, sigid, 1, 0, 0);
        c->av = AV_MEDIA;
        break;
    case 0x07:                                          /* START */
        av_rsp(c, label, sigid, 1, 0, 0);
        if (c->avm.st == CH_OPEN) av_go(c);
        else c->av = AV_START;
        break;
    case 0x09:                                          /* SUSPEND */
        av_rsp(c, label, sigid, 1, 0, 0);
        if (c->av == AV_STREAMING) { c->av = AV_START; av_end(c); }
        break;
    case 0x08: case 0x0A:                               /* CLOSE, ABORT */
        av_rsp(c, label, sigid, 1, 0, 0);
        av_end(c);
        c->av = AV_NONE;
        break;
    case 0x0D:                                          /* DELAY_REPORT: thank you */
        av_rsp(c, label, sigid, 1, 0, 0);
        break;
    default: {
        uint8_t r[1] = { 0x19 };                        /* not supported */
        av_rsp(c, label, sigid, 0, r, 1);
    }
    }
}

static void av_signal(conn_t *c, const uint8_t *d, int n)
{
    if (n < 2) return;
    uint8_t label = d[0] >> 4, ptype = (d[0] >> 2) & 3, mtype = d[0] & 3;
    if (ptype != 0) return;                             /* fragmented messages: none of ours are */
    uint8_t sigid = d[1] & 0x3F;
    if (mtype == 0) av_command(c, label, sigid, d + 2, n - 2);
    else av_response(c, mtype, sigid, d + 2, n - 2);
}

/* the media channel opened (either side opened it) */
static void av_media_open(conn_t *c)
{
    if (c->av == AV_MEDIA && c->ours) {
        uint8_t q = (uint8_t)(c->av_rseid << 2);
        av_cmd(c, 0x07, &q, 1);                         /* START */
        c->av = AV_START;
    } else if (c->av == AV_START) av_go(c);
    else c->av = AV_START;                              /* they will START */
}

/* for the `bt` command and Settings */
int bthost_audio_streaming(void) { return g_av && g_av->av == AV_STREAMING; }
uint32_t bthost_audio_packets(void) { return g_av_pkts; }
uint32_t bthost_audio_drops(void) { return g_av_drops; }
