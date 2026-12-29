/* particles.c (part of vn.c): moving particles (section PART, convert.py particles.py): Ren'Py's SnowBlossom. Every effect is one
 * picture drawn up to PT_MAX times; the flakes live in one array per effect, made at its first drawn frame, so a game or a scene
 * without particles pays nothing. All flakes of an effect go out in one draw call per texture slice. */
static unsigned pt_seed = 0x2F6E2B1;
static float pt_rnd(float a, float b) { pt_seed = pt_seed * 1664525u + 1013904223u; return a + (b - a) * ((pt_seed >> 8) & 0xFFFF) / 65535.f; }
/* Ren'Py's SnowBlossomParticle: in at the edge it comes from, or (fast) anywhere */
static void pt_new(const PartRec *p, Flake *f, int fast, float W, float H) {
	float sw = p->flags & 2 ? H : W, sh = p->flags & 2 ? W : H, b = p->border;
	float vy = pt_rnd(p->ys[0], p->ys[1]), vx = pt_rnd(p->xs[0], p->xs[1]); if (vy > -.25f && vy < .25f) vy = vy < 0 ? -.25f : .25f;
	float dist = vx * (2 * b + sh) / (vy < 0 ? -vy : vy), x0 = dist > 0 ? -dist : 0, x1 = sw + dist > sw ? sw + dist : sw;
	f->vx = vx; f->vy = vy; f->zoom = pt_rnd(p->zo[0], p->zo[1]); f->alpha = (unsigned char)(pt_rnd(p->al[0], p->al[1]) * 255 + .5f);
	if (fast) { f->x = pt_rnd(0, sw); f->y = pt_rnd(-b, sh + b); }
	else { f->x = pt_rnd(x0, x1); f->y = vy > 0 ? -b : sh + b; }
}
static void pt_step(PartRec *p, float W, float H) {
	unsigned now = now_ms(), el = now - p->last_ms;
	if (p->last_frame == (unsigned)frame_no) return;              /* drawn twice in a frame (both sides of a transition) */
	if (!p->live || el > 1000) {                                  /* shown (again): from the start */
		p->t = 0; p->live = 0; el = 0;
		for (int i = 0; i < p->n; i++) {                          /* when each may come in, sorted */
			float s = pt_rnd(0, p->start); int j = i;
			for (; j > 0 && p->starts[j - 1] > s; j--) p->starts[j] = p->starts[j - 1];
			p->starts[j] = s;
		}
		if (p->flags & 1) for (; p->live < p->n; p->live++) pt_new(p, &p->fl[p->live], 1, W, H);
	}
	p->last_ms = now; p->last_frame = frame_no;
	float dt = el / 1000.f, sh = p->flags & 2 ? W : H, b = p->border; if (dt > .25f) dt = .25f; p->t += dt;
	for (int i = 0; i < p->live; i++) {
		Flake *f = &p->fl[i]; f->x += f->vx * dt; f->y += f->vy * dt;
		if (f->y > sh + b || f->y < -b) pt_new(p, f, 0, W, H);
	}
	if (p->live < p->n && p->t >= p->starts[p->live]) pt_new(p, &p->fl[p->live++], 0, W, H);       /* one a frame, as Ren'Py */
}
static int part_of(int f) { for (int k = 0; k < npart; k++) if (parts[k].fid == f) return k; return -1; }
typedef struct { float x, y, zoom; unsigned alpha, shade; int pic; } FlakeDraw;
/* the flakes of picture `pic` (file img), all in one draw call per texture slice */
static void draw_flakes(const PartRec *p, int img, int pic, const FlakeDraw *d, int nd, float x, float y, float sx, float sy, unsigned color, const FileRec *fr) {
	int ef = ent_file(img); if (ef < 0 || ef >= nfile || files[ef].kind != 0) return;
	Tex *tx = get_tex(ef); if (!tx) return;
	FileRec *c = &files[ef]; float ex = tx->extra / 1000.f; int fmt = tex_psm(tx), bpp = fmt == GU_PSM_8888 ? 4 : fmt == GU_PSM_T8 ? 1 : 2;
	static short vis[PT_MAX]; static unsigned col[PT_MAX]; int nv = 0;
	for (int i = 0; i < nd; i++) {                                /* on the screen, and how strong */
		const FlakeDraw *q = &d[i]; if (q->pic != pic) continue;
		float fx = q->x, fy = q->y, fw = c->ow * q->zoom, fh = c->oh * q->zoom;
		if (fx + fw <= 0 || fy + fh <= 0 || fx >= fr->ow || fy >= fr->oh) continue;
		unsigned a = (color >> 24) * q->alpha / 255;
		if (p->mask) {
			int mx = (int)((fx + fw / 2) / p->cell), my = (int)((fy + fh / 2) / p->cell);
			mx = mx < 0 ? 0 : mx >= p->mw ? p->mw - 1 : mx; my = my < 0 ? 0 : my >= p->mh ? p->mh - 1 : my;
			a = a * p->mask[my * p->mw + mx] / 255;
		}
		if (a < 4) continue;
		unsigned rgb = color & 0xFFFFFF, k = q->shade;
		if (k < 255) rgb = (rgb >> 16) * k / 255 << 16 | (rgb >> 8 & 255) * k / 255 << 8 | (rgb & 255) * k / 255;
		vis[nv] = i; col[nv++] = a << 24 | rgb;
	}
	if (!nv || (debug_flags & 4)) return;
	sceGuTexMode(fmt, 0, 0, 0); sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA); sceGuTexFilter(GU_LINEAR, GU_LINEAR); sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	for (int ti = 0; ti < tx->ntiles; ti++) {                     /* the slices of blit(): rows of a power of two, 64 px wide */
		Tile *t = &tx->tl[ti]; int pw = p2(t->w) > 512 ? 512 : p2(t->w);
		for (int row = 0, bh; row < t->h; row += bh) {
			bh = 1; while (bh * 2 <= t->h - row && bh * 2 <= 512) bh *= 2;
			sceGuTexImage(0, pw, bh, t->stride, (char *)t->px + row * t->stride * bpp); fc.texs++; sceGuTexFlush();
			for (int u0 = 0; u0 < t->w; u0 += 64) {
				int u1 = u0 + 64 > t->w ? t->w : u0 + 64; TV *v0 = gu_mem(2 * nv * sizeof(TV)), *v = v0;
				for (int i = 0; i < nv; i++, v += 2) {
					const FlakeDraw *q = &d[vis[i]]; float zx = q->zoom * sx, zy = q->zoom * sy;
					float px = x + q->x * sx + (c->ox + t->x * ex) * zx, py = y + q->y * sy + (c->oy + t->y * ex) * zy;
					v[0].u = u0; v[0].v = 0; v[1].u = u1; v[1].v = bh; v[0].c = v[1].c = col[i]; v[0].z = v[1].z = 0;
					v[0].x = px + u0 * ex * zx; v[1].x = px + u1 * ex * zx; v[0].y = py + row * ex * zy; v[1].y = py + (row + bh) * ex * zy;
				}
				gu_draw(GU_SPRITES, TVT, 2 * nv, 0, v0);
			}
		}
	}
}
/* the recorded paths of the games' own particle classes, after the effects; p moves past them (a damaged file: none) */
static unsigned char *paths_read(unsigned char *p, unsigned char *end) {
	int n; memcpy(&n, p, 4); p += 4; nppath = 0;
	if (n < 1 || n > 64 || !(ppath = calloc(n, sizeof(PartPath)))) return p;
	for (int i = 0; i < n; i++) {
		PartPath *r = &ppath[i]; if (end - p < 32) break;
		memcpy(r, p, 32); p += 32;
		if (r->once < 0 || r->loop < 1 || r->end < r->once || r->end > 1 << 20 || r->loop > 1 << 20 || r->rate < 1 || r->rate > 100 || r->every < 1 || r->every > 100 || r->npic < 1 || r->npic > 8 || r->nseg < 1 || r->nseg > 1 << 18
			|| r->npt < 1 || r->npt > 1 << 20 || end - p < r->npic * 4 + r->nseg * (int)sizeof(RecSeg) + r->npt * 4) break;
		memcpy(r->pic, p, r->npic * 4); p += r->npic * 4;
		r->seg = malloc(r->nseg * sizeof(RecSeg)); r->pt = malloc(r->npt * 4);
		if (!r->seg || !r->pt) { free(r->seg); free(r->pt); break; }
		memcpy(r->seg, p, r->nseg * sizeof(RecSeg)); p += r->nseg * sizeof(RecSeg); memcpy(r->pt, p, r->npt * 4); p += r->npt * 4;
		int ok = 1;
		for (int j = 0; j < r->npic; j++) if (r->pic[j] < 0 || r->pic[j] >= nfile) ok = 0;
		for (int j = 0; j < r->nseg; j++) {
			const RecSeg *s = &r->seg[j];
			if (s->first < 0 || s->first > r->end || s->n < 2 || s->pic >= r->npic || s->pt < 0 || s->pt > r->npt || s->pt + (s->n - 2) / r->every + 2 > r->npt || !s->zoom) ok = 0;
		}
		if (!ok) { free(r->seg); free(r->pt); break; }
		nppath = i + 1;
	}
	return p;
}
/* the recorded flakes at the effect's time: one from the first steps (the screen fills) comes once, the others again every loop.
 * -> how many are in d, at most PT_MAX */
static int path_flakes(PartRec *p, const PartPath *r, FlakeDraw *d) {
	unsigned now = now_ms(), el = now - p->last_ms;
	if (p->last_frame != (unsigned)frame_no) {
		if (!p->live || el > 1000) { p->t = 0; p->live = 1; el = 0; }              /* shown (again): from the start */
		p->last_ms = now; p->last_frame = frame_no; p->t += (el > 250 ? 250 : el) * r->rate / 1000.f;
		while (p->t > r->end + r->loop) p->t -= r->loop;              /* all that came once are gone by then */
	}
	int nd = 0, ev = r->every; float t = p->t, loop = r->loop;
	for (int i = 0; i < r->nseg; i++) {
		const RecSeg *s = &r->seg[i]; float v = t - s->first, full = v, last = s->n - 1;
		if (v < 0) break;                                             /* sorted by their first step */
		if (s->first >= r->once) { if (v >= loop) v -= (int)(v / loop) * loop; } else full = 0;
		for (; v < last; v += loop) {
			if (nd == PT_MAX) return nd;
			int j = (int)v / ev, a = j * ev, b = a + ev; if (b > s->n - 1) b = s->n - 1;
			const short *q = r->pt + 2 * (s->pt + j); float f = (v - a) / (b - a);
			d[nd].x = (q[0] + (q[2] - q[0]) * f) * .0625f; d[nd].y = (q[1] + (q[3] - q[1]) * f) * .0625f;
			d[nd].zoom = s->zoom / 4096.f; d[nd].alpha = s->alpha; d[nd].shade = s->shade; d[nd++].pic = s->pic;
			if (v + loop > full) break;
		}
	}
	return nd;
}
/* effect f in the box (x, y, w, h); the box is the whole game screen unless a group or a zoom made it smaller */
static void draw_parts(int f, float x, float y, float w, float h, unsigned color) {
	int k = part_of(f); if (k < 0 || w <= 0 || h <= 0) return;
	PartRec *p = &parts[k]; FileRec *fr = &files[f]; const PartPath *r = p->path >= 0 ? &ppath[p->path] : NULL;
	if (!fr->ow || !fr->oh || p->path < -1) return;
	static FlakeDraw fd[PT_MAX]; int nd = 0;
	if (r) nd = path_flakes(p, r, fd);
	else {
		if (!p->fl) {
			p->fl = calloc(p->n, sizeof(Flake)); p->starts = calloc(p->n, sizeof(float));
			if (!p->fl || !p->starts) { free(p->fl); free(p->starts); p->fl = NULL; p->starts = NULL; return; }
		}
		pt_step(p, fr->ow, fr->oh);
		for (int i = 0; i < p->live; i++) {
			Flake *q = &p->fl[i]; FlakeDraw *d = &fd[nd++];
			d->x = p->flags & 2 ? q->y : q->x; d->y = p->flags & 2 ? q->x : q->y; d->zoom = q->zoom; d->alpha = q->alpha; d->shade = 255; d->pic = 0;
		}
	}
	for (int i = 0; i < (r ? r->npic : 1); i++) draw_flakes(p, r ? r->pic[i] : p->img, i, fd, nd, x, y, w / fr->ow, h / fr->oh, color, fr);
}
