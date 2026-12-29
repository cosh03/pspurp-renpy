#ifndef VN_AUDIO_H
#define VN_AUDIO_H
/* underruns = dropouts: the ring ran dry while a track was playing (voice_underruns: those of the voice stream).
 * Not in it: changes (the ring emptied for another track or a stop) and wake_gaps (ran dry while the file was being
 * reopened after a sleep). gap_blocks: silence after the dropouts, in blocks of 1024 samples. mix_us: time spent mixing */
typedef struct { unsigned blocks, underruns, voice_underruns, loops, decoded, max_decode_us, max_read_us, reopens, changes, wake_gaps, gap_blocks, mix_us, max_mix_us; } VnAudioStats;
extern VnAudioStats vn_audio_stats;
/* sleep/resume: set by the power callback (vn.c); the decoders close their files while vn_suspending and reopen
 * the current track at its position when vn_resume_gen changes */
extern volatile int vn_suspending;
extern volatile unsigned vn_resume_gen;
enum { VN_PLAY, VN_QUEUE, VN_STOP };
enum { VN_MUSIC, VN_VOICE };
#include "vn_aspec.h"
#define VN_CLIPS 3              /* sound effect slots: sound, audio, other channels */
int vn_audio_init(void);
/* stream VN_MUSIC / VN_VOICE: play (replace), queue (after the current track) or stop; loop = repeat the list.
 * A path may have a part of the file in front: "<from 1.5 loop 2>path"; "<silence 1.3>" needs no path */
void vn_stream_request(int stream, int kind, const char *const *paths, int n, int fadein_ms, int fadeout_ms, int loop);
int vn_stream_playing(int stream);
double vn_stream_pos(int stream);       /* seconds into the file (Ren'Py's get_pos), < 0 = nothing plays */
void vn_audio_volumes(int music, int sfx, int voice);        /* percent */
/* a clip's format = its file's fmt in script.bin: rate, + VN_CLIP_STEREO (interleaved). Above 1: script format 8 */
/* VN_CLIP_CUT: only the beginning of a long sound, as a loop */
enum { VN_CLIP_22K, VN_CLIP_11K, VN_CLIP_44K, VN_CLIP_STEREO = 4, VN_CLIP_CUT = 8 };
void vn_clip_play(int ch, const short *pcm, int samples, int fmt, const ASpec *a, int loop, int looped);       /* s16, samples of all channels; stays allocated while busy */
void vn_clip_unloop(int ch);            /* this round is its last (something is queued behind it) */
double vn_clip_pos(int ch);
int vn_clip_busy(int ch);
void vn_clip_stop(int ch);
const char *vn_audio_status(void);
void vn_audio_shutdown(void);
void vn_audio_dump(const char *dir, unsigned seconds);   /* debug: raw PCM of each stream + the mix */
const char *vn_audio_debug(int stream);
int vn_voice_opens(void);
/* wake trace: audio / callback threads queue lines, the main thread logs them; sleeps seen by the clock detector */
void vn_audio_tracef(const char *fmt, ...);
void vn_audio_trace_flush(void (*out)(const char *));
unsigned vn_audio_sleeps(void);
const char *vn_audio_state(void);
#endif
