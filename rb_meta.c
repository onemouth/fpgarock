#include "rb_meta.h"

#include <ctype.h>
#include <string.h>

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t be64(const uint8_t *p) {
    return ((uint64_t)be32(p) << 32) | (uint64_t)be32(p + 4);
}

static size_t fil_read_at(FIL *fil, uint64_t off, void *dst, size_t len) {
    if (f_lseek(fil, (FSIZE_t)off) != FR_OK) return 0;
    UINT br = 0;
    if (f_read(fil, dst, (UINT)len, &br) != FR_OK) return 0;
    return (size_t)br;
}

static void trim_copy(char *dst, size_t dst_sz, const char *src, size_t src_len) {
    while (src_len > 0 && (src[src_len - 1] == '\0' || src[src_len - 1] == ' ' ||
                           src[src_len - 1] == '\r' || src[src_len - 1] == '\n')) {
        src_len--;
    }
    size_t n = src_len < dst_sz - 1 ? src_len : dst_sz - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void put_utf8(char *dst, size_t dst_sz, size_t *pos, uint32_t cp) {
    if (cp == 0) return;
    if (cp < 0x80) {
        if (*pos + 1 < dst_sz) dst[(*pos)++] = (char)cp;
    } else if (cp < 0x800) {
        if (*pos + 2 < dst_sz) {
            dst[(*pos)++] = (char)(0xC0 | (cp >> 6));
            dst[(*pos)++] = (char)(0x80 | (cp & 0x3F));
        }
    } else if (cp < 0x10000) {
        if (*pos + 3 < dst_sz) {
            dst[(*pos)++] = (char)(0xE0 | (cp >> 12));
            dst[(*pos)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            dst[(*pos)++] = (char)(0x80 | (cp & 0x3F));
        }
    }
}

static void decode_id3_text(const uint8_t *raw, size_t len, char *dst, size_t dst_sz) {
    if (len == 0) return;
    uint8_t enc = raw[0];
    raw++;
    len--;
    size_t out = 0;

    if (enc == 0) {
        /* ISO-8859-1 -> UTF-8 */
        for (size_t i = 0; i < len && raw[i] != 0; i++) {
            put_utf8(dst, dst_sz, &out, raw[i]);
        }
        dst[out] = '\0';
    } else if (enc == 3) {
        /* UTF-8 */
        trim_copy(dst, dst_sz, (const char *)raw, len);
    } else if (enc == 1 || enc == 2) {
        /* UTF-16 (enc=1 with BOM, enc=2 BE without BOM) */
        bool le = false;
        size_t i = 0;
        if (enc == 1 && len >= 2) {
            if (raw[0] == 0xFF && raw[1] == 0xFE) { le = true; i = 2; }
            else if (raw[0] == 0xFE && raw[1] == 0xFF) { le = false; i = 2; }
        }
        for (; i + 1 < len; i += 2) {
            uint16_t u = le ? (uint16_t)(raw[i] | ((uint16_t)raw[i + 1] << 8))
                            : (uint16_t)(((uint16_t)raw[i] << 8) | raw[i + 1]);
            if (u == 0) break;
            if (u >= 0xD800 && u <= 0xDFFF) continue;
            put_utf8(dst, dst_sz, &out, u);
        }
        dst[out] = '\0';
    }
}

/* ── MP4 / M4A container parser ─────────────────────────────────────── */
static void mp4_walk(FIL *fil, uint64_t start, uint64_t end, int depth, rb_meta_t *out) {
    if (depth > 8) return;
    uint64_t pos = start;
    while (pos + 8 <= end) {
        uint8_t hdr[16];
        if (fil_read_at(fil, pos, hdr, 8) < 8) break;
        uint64_t sz = be32(hdr);
        uint32_t tag = be32(hdr + 4);
        uint64_t hdr_len = 8;
        if (sz == 1) {
            if (pos + 16 > end || fil_read_at(fil, pos + 8, hdr + 8, 8) < 8) break;
            sz = be64(hdr + 8);
            hdr_len = 16;
        } else if (sz == 0) {
            sz = end - pos;
        }
        if (sz < hdr_len || pos + sz > end) break;
        uint64_t body = pos + hdr_len;
        uint64_t body_end = pos + sz;

        if (tag == 0x6D6F6F76u /* moov */ || tag == 0x7472616Bu /* trak */ ||
            tag == 0x6D646961u /* mdia */ || tag == 0x6D696E66u /* minf */ ||
            tag == 0x7374626Cu /* stbl */ || tag == 0x75647461u /* udta */ ||
            tag == 0x696C7374u /* ilst */) {
            mp4_walk(fil, body, body_end, depth + 1, out);
        } else if (tag == 0x6D657461u /* meta */) {
            /* FullBox: 4 bytes version/flags before children */
            if (body + 4 <= body_end) {
                mp4_walk(fil, body + 4, body_end, depth + 1, out);
            }
        } else if (tag == 0x6D766864u /* mvhd */ || tag == 0x6D646864u /* mdhd */) {
            uint8_t b[32];
            size_t want = (body_end - body < 32) ? (size_t)(body_end - body) : 32;
            if (fil_read_at(fil, body, b, want) >= 20) {
                uint8_t ver = b[0];
                uint32_t ts = 0;
                uint64_t dur = 0;
                if (ver == 0 && want >= 20) {
                    ts = be32(b + 12);
                    dur = be32(b + 16);
                } else if (ver == 1 && want >= 32) {
                    ts = be32(b + 20);
                    dur = be64(b + 24);
                }
                if (ts > 0 && dur > 0) {
                    uint32_t ms = (uint32_t)((dur * 1000ULL) / ts);
                    if (out->length_ms == 0 || tag == 0x6D646864u) {
                        out->length_ms = ms;
                    }
                    if (tag == 0x6D646864u && (ts == 44100 || ts == 48000 || ts == 32000 || ts == 22050 || ts == 24000)) {
                        out->frequency = ts;
                    }
                }
            }
        } else if (tag == 0x73747364u /* stsd */) {
            /* stsd: 4B ver/flags, 4B count, then sample entry (mp4a has timescale at +24..+26) */
            uint8_t b[48];
            if (body + 40 <= body_end && fil_read_at(fil, body, b, 40) == 40) {
                uint32_t stype = be32(b + 12);
                if (stype == 0x6D703461u /* mp4a */) {
                    uint16_t sr = be16(b + 32);
                    if (sr >= 8000 && sr <= 48000) {
                        out->frequency = sr;
                    }
                }
            }
        } else if (tag == 0xA96E616Du /* ©nam */ || tag == 0xA9415254u /* ©ART */ ||
                   tag == 0xA9616C62u /* ©alb */ || tag == 0x636F7672u /* covr */) {
            /* Find child 'data' atom: 4B len, 4B 'data', 4B type, 4B locale, payload */
            uint64_t cp = body;
            while (cp + 16 <= body_end) {
                uint8_t dh[16];
                if (fil_read_at(fil, cp, dh, 16) < 16) break;
                uint32_t dsz = be32(dh);
                uint32_t dtag = be32(dh + 4);
                if (dsz < 16 || cp + dsz > body_end) break;
                if (dtag == 0x64617461u /* data */) {
                    uint64_t p_off = cp + 16;
                    uint32_t p_len = dsz - 16;
                    if (tag == 0x636F7672u /* covr */) {
                        if (!out->has_cover && p_len >= 64 && p_len <= 1024u * 1024u) {
                            out->has_cover = true;
                            out->cover_offset = p_off;
                            out->cover_size = p_len;
                        }
                    } else {
                        char tmp[128];
                        size_t rlen = p_len < sizeof(tmp) - 1 ? p_len : sizeof(tmp) - 1;
                        size_t got = fil_read_at(fil, p_off, tmp, rlen);
                        char *dst = (tag == 0xA96E616Du) ? out->title :
                                    (tag == 0xA9415254u) ? out->artist : out->album;
                        trim_copy(dst, 128, tmp, got);
                    }
                    break;
                }
                cp += dsz;
            }
        }
        pos += sz;
    }
}

/* ── MP3 / ID3v2 / ID3v1 / frame header parser ──────────────────────── */
static uint32_t syncsafe32(const uint8_t *p) {
    return ((uint32_t)(p[0] & 0x7F) << 21) | ((uint32_t)(p[1] & 0x7F) << 14) |
           ((uint32_t)(p[2] & 0x7F) << 7)  | (uint32_t)(p[3] & 0x7F);
}

static void parse_mp3_meta(FIL *fil, uint64_t fsz, rb_meta_t *out) {
    uint8_t hdr[10];
    uint64_t audio_start = 0;

    if (fsz >= 10 && fil_read_at(fil, 0, hdr, 10) == 10 && memcmp(hdr, "ID3", 3) == 0) {
        uint8_t ver = hdr[3];
        uint32_t tag_sz = syncsafe32(hdr + 6);
        audio_start = 10 + tag_sz;
        if (audio_start > fsz) audio_start = fsz;

        uint64_t pos = 10;
        if ((hdr[5] & 0x40) && pos + 4 <= audio_start) {
            uint8_t eb[4];
            if (fil_read_at(fil, pos, eb, 4) == 4) {
                uint32_t esz = (ver == 4) ? syncsafe32(eb) : be32(eb);
                pos += (ver == 4) ? esz : (4 + esz);
            }
        }

        uint8_t fbuf[256];
        while (pos + (ver == 2 ? 6u : 10u) <= audio_start) {
            uint8_t fh[10];
            size_t fh_len = (ver == 2) ? 6 : 10;
            if (fil_read_at(fil, pos, fh, fh_len) < fh_len) break;
            if (fh[0] == 0) break;

            uint32_t f_sz = (ver == 2) ? (((uint32_t)fh[3] << 16) | ((uint32_t)fh[4] << 8) | fh[5])
                          : (ver == 4) ? syncsafe32(fh + 4)
                                       : be32(fh + 4);
            if (f_sz == 0 || pos + fh_len + f_sz > audio_start) break;
            uint64_t fdata = pos + fh_len;

            bool is_title  = (ver == 2 && memcmp(fh, "TT2", 3) == 0) || (ver >= 3 && memcmp(fh, "TIT2", 4) == 0);
            bool is_artist = (ver == 2 && memcmp(fh, "TP1", 3) == 0) || (ver >= 3 && memcmp(fh, "TPE1", 4) == 0);
            bool is_album  = (ver == 2 && memcmp(fh, "TAL", 3) == 0) || (ver >= 3 && memcmp(fh, "TALB", 4) == 0);
            bool is_apic   = (ver >= 3 && memcmp(fh, "APIC", 4) == 0);

            if (is_title || is_artist || is_album) {
                size_t rlen = f_sz < sizeof(fbuf) ? f_sz : sizeof(fbuf);
                size_t got = fil_read_at(fil, fdata, fbuf, rlen);
                char *dst = is_title ? out->title : (is_artist ? out->artist : out->album);
                decode_id3_text(fbuf, got, dst, 128);
            } else if (is_apic && !out->has_cover && f_sz > 16 && f_sz <= 1024u * 1024u) {
                size_t hlen = f_sz < sizeof(fbuf) ? f_sz : sizeof(fbuf);
                size_t got = fil_read_at(fil, fdata, fbuf, hlen);
                /* APIC: [enc:1][mime\0][pic_type:1][desc(\0 or \0\0)][image_data] */
                if (got > 8) {
                    uint8_t enc = fbuf[0];
                    size_t i = 1;
                    while (i < got && fbuf[i] != 0) i++;
                    i++; /* skip mime NUL */
                    if (i < got) i++; /* skip pic_type */
                    if (enc == 1 || enc == 2) {
                        while (i + 1 < got && !(fbuf[i] == 0 && fbuf[i + 1] == 0)) i += 2;
                        i += 2;
                    } else {
                        while (i < got && fbuf[i] != 0) i++;
                        i++;
                    }
                    if (i < f_sz) {
                        out->has_cover = true;
                        out->cover_offset = fdata + i;
                        out->cover_size = f_sz - (uint32_t)i;
                    }
                }
            }
            pos += fh_len + f_sz;
        }
    }

    /* ID3v1 fallback if title/artist/album empty */
    if (!out->title[0] && fsz >= 128) {
        uint8_t v1[128];
        if (fil_read_at(fil, fsz - 128, v1, 128) == 128 && memcmp(v1, "TAG", 3) == 0) {
            if (!out->title[0])  trim_copy(out->title,  sizeof(out->title),  (const char *)(v1 + 3),  30);
            if (!out->artist[0]) trim_copy(out->artist, sizeof(out->artist), (const char *)(v1 + 33), 30);
            if (!out->album[0])  trim_copy(out->album,  sizeof(out->album),  (const char *)(v1 + 63), 30);
        }
    }

    /* Scan for first valid MPEG audio frame header */
    static const uint16_t sr_tab[4][3] = {
        {11025, 12000,  8000}, /* MPEG 2.5 */
        {    0,     0,     0},
        {22050, 24000, 16000}, /* MPEG 2 */
        {44100, 48000, 32000}, /* MPEG 1 */
    };
    static const uint16_t br_m1_l3[16] = {
        0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0
    };
    static const uint16_t br_m2_l3[16] = {
        0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0
    };

    uint8_t scan[2048];
    size_t got = fil_read_at(fil, audio_start, scan, sizeof(scan));
    for (size_t i = 0; i + 4 <= got; i++) {
        if (scan[i] == 0xFF && (scan[i + 1] & 0xE0) == 0xE0) {
            uint8_t ver_id = (scan[i + 1] >> 3) & 3;
            uint8_t lay_id = (scan[i + 1] >> 1) & 3;
            uint8_t br_idx = (scan[i + 2] >> 4) & 0xF;
            uint8_t sr_idx = (scan[i + 2] >> 2) & 3;
            uint8_t ch_mode = (scan[i + 3] >> 6) & 3;
            if (ver_id == 1 || lay_id == 0 || br_idx == 0 || br_idx == 15 || sr_idx == 3) continue;

            uint32_t sr = sr_tab[ver_id][sr_idx];
            uint32_t br = (ver_id == 3) ? br_m1_l3[br_idx] : br_m2_l3[br_idx];
            if (sr == 0 || br == 0) continue;

            out->first_frame_offset = (uint32_t)(audio_start + i);
            out->frequency = sr;
            out->bitrate_kbps = br;
            out->layer = (lay_id == 1) ? 2 : (lay_id == 2 ? 1 : 0);

            /* Check Xing / Info header for exact VBR frame count */
            size_t xoff = (ver_id == 3) ? (ch_mode == 3 ? 21 : 36) : (ch_mode == 3 ? 13 : 21);
            if (i + xoff + 12 <= got &&
                (memcmp(scan + i + xoff, "Xing", 4) == 0 || memcmp(scan + i + xoff, "Info", 4) == 0)) {
                uint32_t flags = be32(scan + i + xoff + 4);
                if (flags & 1) {
                    uint32_t frames = be32(scan + i + xoff + 8);
                    uint32_t spf = (ver_id == 3) ? 1152u : 576u;
                    out->length_ms = (uint32_t)(((uint64_t)frames * spf * 1000ULL) / sr);
                }
            }
            if (out->length_ms == 0 && fsz > out->first_frame_offset) {
                uint64_t audio_bytes = fsz - out->first_frame_offset;
                out->length_ms = (uint32_t)((audio_bytes * 8ULL) / br);
            }
            break;
        }
    }
}

void rb_meta_parse(FIL *fil, rb_codec_kind_t kind, const char *fallback_name, rb_meta_t *out) {
    memset(out, 0, sizeof(*out));
    out->frequency = 44100;
    out->bitrate_kbps = 192;
    out->layer = 2;
    out->lead_trim = (kind == RB_CODEC_AAC) ? 2112 : -1;
    out->tail_trim = (kind == RB_CODEC_AAC) ? 1000 : -1;

    uint64_t fsz = (uint64_t)f_size(fil);
    if (kind == RB_CODEC_AAC) {
        mp4_walk(fil, 0, fsz, 0, out);
    } else if (kind == RB_CODEC_MPA) {
        parse_mp3_meta(fil, fsz, out);
    }

    if (!out->title[0] && fallback_name) {
        const char *dot = strrchr(fallback_name, '.');
        size_t n = dot ? (size_t)(dot - fallback_name) : strlen(fallback_name);
        trim_copy(out->title, sizeof(out->title), fallback_name, n);
    }
    f_lseek(fil, 0);
}
