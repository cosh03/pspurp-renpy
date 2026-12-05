#ifndef VN_AUDIO_H
#define VN_AUDIO_H
typedef struct { unsigned blocks, underruns, voice_underruns, loops, decoded, max_decode_us, max_read_us, reopens; } VnAudioStats;
extern VnAudioStats vn_audio_stats;
/* sleep/resume: set by the power callback (vn.c); the decoders close their files while vn_suspending and reopen
 * the current track at its position when vn_resume_gen changes */
extern volatile int vn_suspending;
extern volatile unsigned vn_resume_gen;
enum { VN_PLAY, VN_QUEUE, VN_STOP };
enum { VN_MUSIC, VN_VOICE };
#define VN_CLIPS 3              /* sound effect slots: sound, audio, other channels */
int vn_audio_init(void);
/* stream VN_MUSIC / VN_VOICE: play (replace), queue (after the current track) or stop; loop = repeat the list */
void vn_stream_request(int stream, int kind, const char *const *paths, int n, int fadein_ms, int fadeout_ms, int loop);
int vn_stream_playing(int stream);
void vn_audio_volumes(int music, int sfx, int voice);        /* percent */
void vn_clip_play(int ch, const short *pcm, int frames, int div, int loop); /* s16 mono 22.05 kHz (div 1) or 11.025 kHz (div 2); stays allocated while busy */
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
