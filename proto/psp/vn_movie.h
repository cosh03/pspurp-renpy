#ifndef VN_MOVIE_H
#define VN_MOVIE_H
enum { VN_MOVIE_NONE, VN_MOVIE_PLAYING, VN_MOVIE_ENDED, VN_MOVIE_FAILED };
typedef struct { unsigned opens, frames, loops, late, max_decode_us, max_read_us; } VnMovieStats;
extern VnMovieStats vn_movie_stats;
/* path: plain file or "@<offset> <size> <pak>" member; frame_ticks: 90 kHz ticks per picture */
int vn_movie_open(const char *path, int loop, unsigned frame_ticks);
/* newest decoded picture (8888, stride in pixels), NULL before the first one; call once per rendered frame */
void *vn_movie_frame(int *w, int *h, int *stride);
int vn_movie_state(void);
void vn_movie_close(void);
void vn_movie_stop(void);    /* asynchronous close (reaped by vn_movie_poll, or by the next open/close) */
void vn_movie_poll(void);
void vn_movie_release_buffers(void);
int vn_movie_unload(void);          /* idle: free the decoder's user memory (sceMpegFinish + MPEGBASE); 1 = freed */
unsigned vn_movie_need_kb(void);    /* user memory a movie start takes (measured, else a guess) */
int vn_movie_loaded(void);
#endif
