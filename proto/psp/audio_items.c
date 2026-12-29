/* What the game plays: sound items and the effect playlists (included by vn.c).
 * An item is a file index, or AUD_DYN + slot for a part named at run time. Its name is the converted file's path with
 * the part in front ("<from 1.5 loop 2>aud/0012.mp3", "<silence 1.3>"), in script.bin, in saves and for vn_audio.c.
 * Script operands of -2 and below are expressions (-2 - id): the game builds the name ("<from " + str(pos) + ...). */
#define AUD_DYN 0x40000000
#define NAUDYN 80
typedef struct { char name[180]; int base; } AudDyn;      /* base: the file it is a part of */
static AudDyn *aud_dyn; static int naud_dyn, aud_dyn_next;
enum { CLIP_ITEMS = 16 };
static struct { int n, idx, loop, loop_from, looped, dud, f[CLIP_ITEMS]; unsigned wait_from, wait_ms; } cl[VN_CLIPS];

static int aud_dynamic(int f) { return f >= AUD_DYN && f < AUD_DYN + naud_dyn; }
static int aud_ok(int f) { return (f >= 0 && f < nfile) || aud_dynamic(f); }
static const char *aud_name(int f) { return aud_dynamic(f) ? aud_dyn[f - AUD_DYN].name : f >= 0 && f < nfile ? str[files[f].path] : ""; }
static int aud_fmt(int f) { if (aud_dynamic(f)) f = aud_dyn[f - AUD_DYN].base; return f >= 0 && f < nfile ? files[f].fmt : 0; }
static int aud_slot(int ch) { return ch == 1 ? 0 : ch == 3 ? 1 : 2; }      /* script channel -> effect slot */

static int aud_dyn_used(int f) {
	for (int i = 0; i < cur_music.n; i++) if (cur_music.files[i] == f) return 1;
	for (int i = 0; i < pend_music.n; i++) if (pend_music.files[i] == f) return 1;
	for (int i = 0; i < cut_music.n; i++) if (cut_music.files[i] == f) return 1;
	for (int i = 0; i < voice_n; i++) if (voice_files[i] == f) return 1;
	for (int i = 0; i < line_voice_n; i++) if (line_voice[i] == f) return 1;
	for (int c = 0; c < VN_CLIPS; c++) for (int i = 0; i < cl[c].n; i++) if (cl[c].f[i] == f) return 1;
	return 0;
}
/* the item for a part of file base (-1: silence), spec = "<...>" */
static int aud_part(const char *spec, int len, int base) {
	char nm[180]; snprintf(nm, sizeof nm, "%.*s%s", len, spec, base >= 0 && base < nfile ? str[files[base].path] : "");
	for (int i = 0; i < naud_dyn; i++) if (aud_dyn[i].base == base && !strcmp(aud_dyn[i].name, nm)) return AUD_DYN + i;
	if (!aud_dyn && !(aud_dyn = malloc(NAUDYN * sizeof *aud_dyn))) return -1;
	int at = naud_dyn;
	if (at < NAUDYN) naud_dyn++;
	else {
		int t = 0; do { at = aud_dyn_next; aud_dyn_next = (aud_dyn_next + 1) % NAUDYN; } while (++t < NAUDYN && aud_dyn_used(AUD_DYN + at));
	}
	strcpy(aud_dyn[at].name, nm); aud_dyn[at].base = base;
	return AUD_DYN + at;
}
/* Saves of builds up to 2026-12-29 call a sound by its file number ("aud/0123.mp3"), other in every build. audold.txt (converter:
 * audio_ids.py) has these builds' numbers: "@<length of its script.bin>", then "0123 aud/<name now>" lines. In memory only while a save loads. */
static char *aud_old; static unsigned aud_old_build;
static void aud_old_open(unsigned build) {
	char p[320];
	if (build == script_bytes) return;
	data_path("audold.txt", p, sizeof p); aud_old = (char *)slurp(p, NULL); aud_old_build = build;
}
static void aud_old_close(void) { free(aud_old); aud_old = NULL; }
static const char *aud_old_name(const char *nm) {
	static char out[64]; char *e; int in = 0;
	if (!aud_old || strncmp(nm, "aud/", 4) || nm[4] < '0' || nm[4] > '9') return NULL;
	long num = strtol(nm + 4, &e, 10);
	if (*e != '.') return NULL;
	for (const char *p = aud_old; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : NULL) {
		if (*p == '@') { in = strtoul(p + 1, NULL, 10) == aud_old_build; continue; }
		if (!in || strtol(p, &e, 10) != num || *e != ' ') continue;
		int n = strcspn(++e, "\r\n"); if (n >= (int)sizeof out) return NULL;
		memcpy(out, e, n); out[n] = 0; return out;
	}
	return NULL;
}
static int aud_file(const char *nm) {
	for (int again = 0; nm && again < 2; again++, nm = again < 2 ? aud_old_name(nm) : NULL)
		for (int q = 0; q < nfile; q++) if (files[q].kind >= 2 && files[q].kind <= 4 && !strcmp(str[files[q].path], nm)) return q;
	return -1;
}
/* a name as saves keep it -> item, -1 = this build does not have it */
static int aud_by_path(const char *nm) {
	int q = aud_file(nm); if (q >= 0) return q;
	ASpec a; const char *rest = aspec_parse(nm, &a);
	if (rest == nm || a.bad) return -1;
	if (a.silence) return aud_part(nm, rest - nm, -1);
	return (q = aud_file(rest)) >= 0 ? aud_part(nm, rest - nm, q) : -1;
}
/* the seconds a channel has reached in its file (Ren'Py's get_pos), < 0 = nothing plays */
static double aud_pos(const char *ch) {
	if (!strcmp(ch, "music")) return vn_stream_pos(VN_MUSIC);
	if (!strcmp(ch, "voice")) return vn_stream_pos(VN_VOICE);
	return vn_clip_pos(!strcmp(ch, "sound") ? 0 : !strcmp(ch, "audio") ? 1 : 2);
}
/* a name the game made at run time (original names) -> item for script channel ch, -1 = not in this build */
static int aud_by_name(const char *nm, int ch) {
	static const char *const dir[] = { "", "audio/", "music/", "sound/", "sfx/" };
	ASpec a; const char *rest = aspec_parse(nm, &a); int base = -1, col = ch == 0 ? 1 : ch == 2 ? 2 : 3;
	if (a.bad) { lr_printf("warn", "audio: bad part %.80s", nm); return -1; }
	if (a.silence) return aud_part(nm, rest - nm, -1);
	const char *file = rest; while (*file == '/') file++;      /* as Ren'Py's loader */
	for (int d = 0; d < 5 && base < 0; d++) {
		int l = strlen(dir[d]);
		for (int i = 0; i < nanam && base < 0; i++) { const char *t = S_(anam[i][0]); if (anam[i][col] >= 0 && !strncasecmp(t, dir[d], l) && !strcasecmp(t + l, file)) base = anam[i][col]; }
	}
	if (base < 0) { static unsigned nw; if (nw++ < 12) lr_printf("warn", "audio: not converted: %.100s", nm); return -1; }
	return rest == nm ? base : aud_part(nm, rest - nm, base);
}
/* script operands -> items (expressions are evaluated: a name or a list of names) */
static int aud_items(const int *in, int n, int ch, int *out, int max) {
	int k = 0;
	for (int i = 0; i < n && k < max; i++) {
		if (in[i] >= 0) { out[k++] = in[i]; continue; }
		if (in[i] > -2) continue;
		int f, v = eval_v(-2 - in[i], &f), it;
		if (f == VT_STR) { if ((it = aud_by_name(S_(v), ch)) >= 0) out[k++] = it; }
		else if (f == VT_LIST) { for (int j = 0; j < H(v)->cnt && k < max; j++) if (H(v)->f[j] == VT_STR && (it = aud_by_name(S_(H(v)->v[j]), ch)) >= 0) out[k++] = it; }
	}
	return k;
}
/* the path vn_audio.c opens: the part, then where the file is; "sync <channel>" becomes a from */
static void aud_path(int f, char *out, int n) {
	const char *nm = aud_name(f); ASpec a; const char *rest = aspec_parse(nm, &a); int k = 0;
	if (rest == nm) { data_path(nm, out, n); return; }
	if (a.sync[0]) {
		double p = aud_pos(a.sync); if (p > 0) a.from = p;
		k = snprintf(out, n, "<from %.3f", a.from);
		if (a.to >= 0) k += snprintf(out + k, n - k, " to %.3f", a.to);
		if (a.loop >= 0) k += snprintf(out + k, n - k, " loop %.3f", a.loop);
		k += snprintf(out + k, n - k, " volume %.3f>", a.volume);
	} else k = snprintf(out, n, "%.*s", (int)(rest - nm), nm);
	if (!a.silence && k < n) data_path(rest, out + k, n - k);
}

/* ---- effects: three slots, each with a list like Ren'Py's channels */
static short *clip_pcm[VN_CLIPS]; static char clip_file[VN_CLIPS][100]; static int clip_samples[VN_CLIPS];
static void sound_play(int ch, int f, int loop, int looped) {
	if (!aud_ok(f) || skipping) return;
	if (ch < 0 || ch >= VN_CLIPS) ch = 0;
	ASpec a; const char *nm = aud_name(f), *file = aspec_parse(nm, &a);
	if (debug_flags & 128) lr_printf("clipreq", "slot=%d loop=%d%s %s", ch, loop, looped ? " again" : "", nm);
	vn_clip_stop(ch);
	if (a.silence) return;
	if (a.sync[0]) { double p = aud_pos(a.sync); if (p > 0) a.from = p; }
	if (!clip_pcm[ch] || strcmp(clip_file[ch], file)) {
		sceKernelDelayThread(25000);            /* let the output thread drop the old clip */
		free(clip_pcm[ch]); clip_pcm[ch] = NULL;
		char path[320]; data_path(file, path, sizeof path);
		int len; clip_pcm[ch] = (short *)slurp(path, &len);
		if (clip_pcm[ch]) { snprintf(clip_file[ch], sizeof clip_file[ch], "%s", file); clip_samples[ch] = len / 2; }
	}
	if (clip_pcm[ch]) vn_clip_play(ch, clip_pcm[ch], clip_samples[ch], aud_fmt(f), &a, loop, looped);
	mem_sample();
}
static int clips_waiting(int c) { return cl[c].wait_ms && now_ms() - cl[c].wait_from < cl[c].wait_ms; }
static int clips_busy(int c) { return cl[c].n && (vn_clip_busy(c) || clips_waiting(c) || cl[c].idx + 1 < cl[c].n); }
static void clips_stop(int c) { cl[c].n = 0; vn_clip_stop(c); }
static void clips_start(int c) {               /* item idx; one that loops by itself is repeated by the mixer, without a gap */
	int f = cl[c].f[cl[c].idx], alone = cl[c].loop && cl[c].idx + 1 == cl[c].n && cl[c].loop_from == cl[c].idx;
	ASpec a; aspec_parse(aud_name(f), &a);
	cl[c].wait_ms = 0;
	sound_play(c, f, alone && !a.silence, cl[c].looped);
	if (a.silence) { double s = a.to - aspec_start(&a, cl[c].looped); cl[c].wait_from = now_ms(); cl[c].wait_ms = s > 0 ? (unsigned)(s * 1000) : 0; }
	if (cl[c].wait_ms || vn_clip_busy(c)) cl[c].dud = 0;
}
static void clips_play(int c, const int *f, int n, int loop) {
	if (skipping || n <= 0) return;             /* (effects are left out while skipping) */
	if (n > CLIP_ITEMS) n = CLIP_ITEMS;
	memset(&cl[c], 0, sizeof cl[c]); memcpy(cl[c].f, f, n * 4); cl[c].n = n; cl[c].loop = loop;
	clips_start(c);
}
/* after the current one, in place of what would have followed it */
static void clips_queue(int c, const int *f, int n, int loop) {
	if (!clips_busy(c)) { clips_play(c, f, n, loop); return; }
	if (n <= 0) return;
	if (n > CLIP_ITEMS - 1) n = CLIP_ITEMS - 1;
	vn_clip_unloop(c);
	cl[c].f[0] = cl[c].f[cl[c].idx]; memcpy(cl[c].f + 1, f, n * 4); cl[c].n = n + 1; cl[c].idx = 0; cl[c].loop = loop; cl[c].loop_from = 1; cl[c].looped = 0;
}
static void clips_tick(void) {
	for (int c = 0; c < VN_CLIPS; c++) {
		if (!cl[c].n || vn_clip_busy(c) || clips_waiting(c)) continue;
		if (skipping) { if (cl[c].idx + 1 < cl[c].n) cl[c].n = 0; continue; }
		if (cl[c].idx + 1 < cl[c].n) cl[c].idx++;
		else if (cl[c].loop) { cl[c].idx = cl[c].loop_from; cl[c].looped = 1; }
		else { cl[c].n = 0; continue; }
		if (++cl[c].dud > cl[c].n + 1) { cl[c].n = 0; continue; }       /* a whole round without a sound */
		clips_start(c);
	}
}
/* the item a save keeps for slot c: what loops there, -1 = nothing */
static int clips_saved(int c) { return cl[c].n && cl[c].loop && cl[c].loop_from < cl[c].n && (cl[c].n > 1 || clips_busy(c)) ? cl[c].f[cl[c].loop_from] : -1; }
