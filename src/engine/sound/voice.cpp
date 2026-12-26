#include "sound/voice.h"

#include <cstdio>

#include "meta/meta.h"

extern "C" {
#include "speex/speex.h"
}

namespace tt {

bool VoiceData::from_meta(const MetaValue &v) {
    const MetaValue *m;
    if ((m = v.member("mbEncrypted"))) encrypted = m->i != 0;
    if ((m = v.member("mLength"))) length = (float)m->f;
    if ((m = v.member("mPacketSamples"))) packet_samples = (int)m->i;
    if ((m = v.member("mSampleRate"))) sample_rate = (int)m->i;
    if ((m = v.member("mMode"))) mode = (int)m->i;
    positions.clear();
    if ((m = v.member("mPacketPositions")))
        for (const MetaValue &p : m->items) positions.push_back((int)p.i);
    m = v.member("packets");
    if (!m) return false;
    packets = m->s;
    return true;
}

bool VoiceData::decode(std::vector<int16_t> &pcm, std::string *error) const {
    auto fail = [&](const std::string &e) { if (error) *error = e; return false; };
    if (encrypted) return fail("encrypted voice data (Blowfish) not handled");
    const SpeexMode *sm = speex_lib_get_mode(mode);   // the original's table: nb, wb, uwb
    if (!sm) return fail("bad Speex mode");
    void *dec = speex_decoder_init(sm);
    if (!dec) return fail("speex_decoder_init failed");
    spx_int32_t enh = 1, frame = 0;
    speex_decoder_ctl(dec, SPEEX_SET_ENH, &enh);
    speex_decoder_ctl(dec, SPEEX_GET_FRAME_SIZE, &frame);
    if (frame <= 0 || (packet_samples && frame != packet_samples)) {
        speex_decoder_destroy(dec);
        return fail("Speex frame size does not match mPacketSamples");
    }
    SpeexBits bits;
    speex_bits_init(&bits);
    std::vector<spx_int16_t> out((size_t)frame);
    bool ok = true;
    pcm.clear();
    int n = (int)positions.size();
    for (int i = 0; i < n && ok; i++) {
        int start = positions[i];
        int end = i + 1 < n ? positions[i + 1] : (int)packets.size();
        if (start < 0 || end < start || end > (int)packets.size()) { ok = fail("bad packet position"); break; }
        speex_bits_read_from(&bits, const_cast<char *>(packets.data()) + start, end - start);
        if (speex_decode_int(dec, &bits, out.data()) != 0) { ok = fail("packet " + std::to_string(i) + " does not decode"); break; }
        pcm.insert(pcm.end(), out.begin(), out.end());
    }
    speex_bits_destroy(&bits);
    speex_decoder_destroy(dec);
    return ok;
}

bool VoiceStream::open(VoiceData vd) {
    close();
    vd_ = std::move(vd);
    return restart();
}

bool VoiceStream::restart() {
    close();
    next_ = 0;
    if (vd_.encrypted) return false;
    const SpeexMode *sm = speex_lib_get_mode(vd_.mode);
    if (!sm || !(dec_ = speex_decoder_init(sm))) return false;
    spx_int32_t enh = 1, frame = 0;
    speex_decoder_ctl(dec_, SPEEX_SET_ENH, &enh);
    speex_decoder_ctl(dec_, SPEEX_GET_FRAME_SIZE, &frame);
    if (frame <= 0 || (vd_.packet_samples && frame != vd_.packet_samples)) { close(); return false; }
    frame_ = frame;
    SpeexBits *b = new SpeexBits;
    speex_bits_init(b);
    bits_ = b;
    return true;
}

bool VoiceStream::next(int16_t *out) {
    if (!dec_ || next_ >= (int)vd_.positions.size()) return false;
    const int n = (int)vd_.positions.size(), i = next_++;
    const int start = vd_.positions[(size_t)i], end = i + 1 < n ? vd_.positions[(size_t)i + 1] : (int)vd_.packets.size();
    if (start < 0 || end < start || end > (int)vd_.packets.size()) return false;
    SpeexBits *b = (SpeexBits *)bits_;
    speex_bits_read_from(b, const_cast<char *>(vd_.packets.data()) + start, end - start);
    return speex_decode_int(dec_, b, out) == 0;
}

void VoiceStream::close() {
    if (bits_) { speex_bits_destroy((SpeexBits *)bits_); delete (SpeexBits *)bits_; bits_ = nullptr; }
    if (dec_) { speex_decoder_destroy(dec_); dec_ = nullptr; }
}

bool write_wav(const std::string &path, const std::vector<int16_t> &pcm, int rate) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return false;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    uint32_t data = (uint32_t)(pcm.size() * 2);
    fwrite("RIFF", 1, 4, f); u32(36 + data); fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32((uint32_t)rate); u32((uint32_t)rate * 2); u16(2); u16(16);
    fwrite("data", 1, 4, f); u32(data);
    fwrite(pcm.data(), 2, pcm.size(), f);
    return fclose(f) == 0;
}

}  // namespace tt
