// Voice lines: VoiceData (.vox) - Speex packets (iPad GameEngine/VoiceData.cpp).
//
// A .vox is a meta stream: mbEncrypted, mLength (seconds), mAllPacketsSize, mPacketSamples,
// mSampleRate, mMode (Speex mode: 0 narrowband, 1 wideband, 2 ultra-wideband - Ch. 1: 2,
// 32 kHz, 640 samples a packet), mPacketPositions (each packet's offset), then the packets.
// VoiceData::Initialize 0x279710 sets up a Speex decoder (perceptual enhancer on);
// GetPCMPacket 0x279a08 decodes one packet to mPacketSamples 16-bit mono samples (an encrypted
// file Blowfish-decrypts every 64th packet first - none in Ch. 1); GetPCMData 0x279f80 decodes
// the packets a time range needs, resetting the decoder when packets are not consecutive.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tt {

struct MetaValue;

struct VoiceData {
    bool encrypted = false;
    float length = 0;              // seconds
    int packet_samples = 0, sample_rate = 0, mode = 0;
    std::vector<int> positions;    // packet offsets into `packets`
    std::string packets;

    bool from_meta(const MetaValue &v);   // a parsed VoiceData
    // Every packet in order (GetPCMData over the whole line): mono 16-bit samples.
    // false (and `error`) if the file is encrypted or a packet does not decode.
    bool decode(std::vector<int16_t> &pcm, std::string *error = nullptr) const;
};

// A voice line decoded packet by packet as it plays (the same decoder and order as decode(): the
// same samples) - decoding a whole line when it starts took the Vita ~0.27 s for 6.5 s of speech, a
// stall in the game (r50, Elaine's "Not half as much...").
class VoiceStream {
public:
    VoiceStream() = default;
    VoiceStream(const VoiceStream &) = delete;
    VoiceStream &operator=(const VoiceStream &) = delete;
    ~VoiceStream() { close(); }
    // takes the line; false if it cannot be decoded (encrypted, bad mode or frame size)
    bool open(VoiceData vd);
    int frame() const { return frame_; }   // samples a packet
    // the next packet's samples into `out` (frame() of them); false at the end or on a bad packet
    bool next(int16_t *out);
    // from the first packet again
    bool restart();
    const VoiceData &data() const { return vd_; }

private:
    void close();
    VoiceData vd_;
    void *dec_ = nullptr, *bits_ = nullptr;
    int frame_ = 0, next_ = 0;
};

// Writes mono 16-bit PCM as a .wav file (for listening to decoded lines). false on failure.
bool write_wav(const std::string &path, const std::vector<int16_t> &pcm, int rate);

}  // namespace tt
