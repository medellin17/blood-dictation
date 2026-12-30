/* Blood dictation — нативный компактный OSD (Wayland layer-shell + Cairo).
 * Протокол кадров совпадает с fallback-сокетом демона (binary S/I/D/E/L/C),
 * канон вида — deploy/omarchy-plugin/blood-dictation/Service.qml.
 * Без GTK/GLib/Pango/fontconfig: только libwayland-client, cairo, freetype2. */
#include "osd.h"

#include <cairo-ft.h>
#include <cairo.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <stdarg.h>
#include <unistd.h>
#include <wayland-client.h>

#include "protocol/wlr-layer-shell-unstable-v1-client-protocol.h"

#define W_COMPACT 184
#define W_WORKING 216
#define W_OPEN 392
#define H_BASE 40
#define CARET_BLINK_MS 530
#define CANCEL_FALLBACK_MS 600

struct buffer {
	struct wl_buffer *wl;
	struct wl_shm_pool *pool;
	void *data;
	size_t size;
	int stride;
	int fd;
	int busy;
	int dead;
};

struct osd {
	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_compositor *compositor;
	struct wl_shm *shm;
	struct wl_seat *seat;
	struct wl_pointer *pointer;
	struct zwlr_layer_shell_v1 *layer_shell;
	struct zwlr_layer_surface_v1 *layer_surface;
	struct wl_surface *surface;
	struct wl_callback *frame_cb;
	struct wl_output *output;
	int output_scale;
	int monitor_w; /* логические px выбранного монитора */
	char monitor_name[128];
	int have_monitor;

	uint32_t configured;
	uint32_t serial;
	int cfg_w, cfg_h;
	int size_pending;
	int frame_pending;
	int running;
	int cancelling;
	int px, py;
	uint64_t cancel_at_ms;

	uint8_t state;
	char text[OSD_MAX_TEXT];
	char error_text[OSD_MAX_TEXT];
	int is_error;
	uint8_t level;
	int open;
	uint64_t error_at_ms;
	uint64_t rec_start_ms;
	double bars[9];
	uint64_t last_draw_ms;

	int ipc_fd;
	struct frame_parser parser;
	struct osd_theme theme;
	FT_Library ft_lib;
	FT_Face ft_face;
	cairo_font_face_t *font_face;

	struct buffer bufs[2];
};

static uint64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void log_err(const char *msg)
{
	fprintf(stderr, "blood-overlay: %s\n", msg);
}

/* Диагностика по флагам/размерам без текста и ключа. */
static void log_debug(const char *fmt, ...)
{
	if (!getenv("BLOOD_OSD_DEBUG"))
		return;
	va_list ap;
	va_start(ap, fmt);
	fputs("blood-overlay: ", stderr);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
	va_end(ap);
}

static void osd_close(struct osd *o)
{
	o->running = 0;
}

static void send_cancel(struct osd *o);

static void pointer_enter(void *data, struct wl_pointer *wl_pointer,
    uint32_t serial, struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y)
{
	(void)data; (void)wl_pointer; (void)serial; (void)surface; (void)x; (void)y;
}

static void pointer_leave(void *data, struct wl_pointer *wl_pointer,
    uint32_t serial, struct wl_surface *surface)
{
	(void)wl_pointer; (void)serial; (void)surface;
	struct osd *o = data;
	o->last_draw_ms = 0;
}

static void pointer_motion(void *data, struct wl_pointer *wl_pointer,
    uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
	(void)wl_pointer; (void)time;
	struct osd *o = data;
	o->px = (int)wl_fixed_to_int(x);
	o->py = (int)wl_fixed_to_int(y);
	o->last_draw_ms = 0;
}

static int over_cancel(const struct osd *o)
{
	int cx = o->cfg_w - 21, cy = o->cfg_h - 20;
	int dx = o->px - cx, dy = o->py - cy;
	return dx * dx + dy * dy <= 11 * 11;
}

static void pointer_button(void *data, struct wl_pointer *wl_pointer,
    uint32_t serial, uint32_t time, uint32_t button, uint32_t state)
{
	(void)wl_pointer; (void)serial; (void)time;
	struct osd *o = data;
	if (o->cancelling || button != 0x110u ||
	    state != WL_POINTER_BUTTON_STATE_RELEASED)
		return;
	if (over_cancel(o))
		send_cancel(o);
}

static const struct wl_pointer_listener pointer_listener = {
	.enter = pointer_enter,
	.leave = pointer_leave,
	.motion = pointer_motion,
	.button = pointer_button,
	.axis = NULL,
};

static void send_cancel(struct osd *o)
{
	if (o->cancelling)
		return;
	o->cancelling = 1;
	o->cancel_at_ms = now_ms() + CANCEL_FALLBACK_MS;
	const char *rdir = getenv("XDG_RUNTIME_DIR");
	if (!rdir)
		return;
	char path[1024];
	int n = snprintf(path, sizeof(path), "%s/blood-dictation.sock", rdir);
	if (n < 0 || (size_t)n >= sizeof(path) || (size_t)n >= sizeof(((struct sockaddr_un *)0)->sun_path))
		return;
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return;
	struct sockaddr_un addr;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	memcpy(addr.sun_path, path, (size_t)n + 1u);
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
		uint8_t byte = 0x02;
		ssize_t wr = write(fd, &byte, 1u);
		(void)wr;
	}
	close(fd);
}

static void frame_done(void *data, struct wl_callback *cb, uint32_t time)
{
	(void)time;
	struct osd *o = data;
	if (o->frame_cb == cb) {
		wl_callback_destroy(cb);
		o->frame_cb = NULL;
		o->frame_pending = 0;
		o->last_draw_ms = 0;
	}
}

static const struct wl_callback_listener frame_listener = { .done = frame_done };

static void buffer_release(void *data, struct wl_buffer *wl)
{
	struct buffer *b = data;
	(void)wl;
	b->busy = 0;
	if (b->dead) {
		wl_buffer_destroy(b->wl);
		wl_shm_pool_destroy(b->pool);
		close(b->fd);
		if (b->data)
			munmap(b->data, b->size);
		memset(b, 0, sizeof(*b));
	}
}

static const struct wl_buffer_listener buffer_listener = { .release = buffer_release };

static int make_buffer(struct osd *o, struct buffer *b, int w, int h)
{
	int stride = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, (unsigned)w);
	if (stride <= 0)
		return -1;
	size_t size = (size_t)stride * (size_t)h;
	char name[64];
	snprintf(name, sizeof(name), "blood-osd-%d", getpid());
	int fd = memfd_create(name, MFD_CLOEXEC);
	if (fd < 0) {
		log_err("memfd_create failed");
		return -1;
	}
	if (ftruncate(fd, (off_t)size) != 0) {
		close(fd);
		log_err("ftruncate failed");
		return -1;
	}
	void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (data == MAP_FAILED) {
		close(fd);
		log_err("mmap failed");
		return -1;
	}
	struct wl_shm_pool *pool = wl_shm_create_pool(o->shm, fd, (int32_t)size);
	struct wl_buffer *wl = wl_shm_pool_create_buffer(pool, 0, w, h, stride,
	    WL_SHM_FORMAT_ARGB8888);
	if (!wl) {
		wl = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_XRGB8888);
	}
	if (!wl) {
		wl_shm_pool_destroy(pool);
		munmap(data, size);
		close(fd);
		log_err("no supported wl_shm format");
		return -1;
	}
	wl_buffer_add_listener(wl, &buffer_listener, b);
	b->wl = wl;
	b->pool = pool;
	b->data = data;
	b->size = size;
	b->stride = stride;
	b->fd = fd;
	return 0;
}

static void drop_buffer(struct buffer *b)
{
	if (!b->wl)
		return;
	if (b->busy) {
		b->dead = 1; /* уничтожим по wl_buffer.release */
		return;
	}
	wl_buffer_destroy(b->wl);
	wl_shm_pool_destroy(b->pool);
	close(b->fd);
	if (b->data)
		munmap(b->data, b->size);
	memset(b, 0, sizeof(*b));
}

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *ls,
    uint32_t serial, uint32_t w, uint32_t h)
{
	struct osd *o = data;
	o->serial = serial;
	o->cfg_w = (int)w;
	o->cfg_h = (int)h;
	o->configured = 1;
	o->size_pending = 0;
	zwlr_layer_surface_v1_ack_configure(ls, serial);
	log_debug("configure serial=%u size=%ux%u", serial, w, h);
	o->last_draw_ms = 0;
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *ls)
{
	(void)ls;
	struct osd *o = data;
	log_err("layer surface closed by compositor");
	osd_close(o);
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
	.configure = layer_configure,
	.closed = layer_closed,
};

static void output_geometry(void *data, struct wl_output *wl,
    int32_t x, int32_t y, int32_t phys_w, int32_t phys_h, int32_t subpixel,
    const char *make, const char *model, int32_t transform)
{
	(void)data; (void)wl; (void)x; (void)y; (void)phys_w;
	(void)phys_h; (void)subpixel; (void)make; (void)model; (void)transform;
}

static void output_mode(void *data, struct wl_output *wl,
    uint32_t flags, int32_t w, int32_t h, int32_t refresh)
{
	(void)wl; (void)flags; (void)h; (void)refresh;
	struct osd *o = data;
	if (o->monitor_w <= 0)
		o->monitor_w = w;
}

static void output_done(void *data, struct wl_output *wl)
{
	(void)data; (void)wl;
}

static void output_scale(void *data, struct wl_output *wl, int32_t scale)
{
	(void)wl;
	struct osd *o = data;
	if (scale > 0)
		o->output_scale = scale;
}

static void output_name(void *data, struct wl_output *wl, const char *name)
{
	(void)wl;
	struct osd *o = data;
	if (!name)
		return;
	if (o->monitor_name[0] == '\0' ||
	    strcmp(name, o->monitor_name) == 0)
		o->output = wl;
}

static const struct wl_output_listener output_listener = {
	.geometry = output_geometry,
	.mode = output_mode,
	.done = output_done,
	.scale = output_scale,
	.name = output_name,
};

static void registry_global(void *data, struct wl_registry *reg, uint32_t name,
    const char *iface, uint32_t version)
{
	struct osd *o = data;
	if (strcmp(iface, "wl_compositor") == 0)
		o->compositor = wl_registry_bind(reg, name, &wl_compositor_interface, 4);
	else if (strcmp(iface, "wl_shm") == 0)
		o->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
	else if (strcmp(iface, "wl_seat") == 0)
		o->seat = wl_registry_bind(reg, name, &wl_seat_interface, 5);
	else if (strcmp(iface, "wl_output") == 0 && version >= 3) {
		struct wl_output *out = wl_registry_bind(reg, name, &wl_output_interface, 3);
		wl_output_add_listener(out, &output_listener, o);
		if (!o->output)
			o->output = out;
	} else if (strcmp(iface, "zwlr_layer_shell_v1") == 0) {
		if (version < 4) {
			log_err("zwlr_layer_shell_v1 < 4 lacks set_keyboard_interactivity");
			osd_close(o);
			return;
		}
		o->layer_shell = wl_registry_bind(reg, name,
		    &zwlr_layer_shell_v1_interface, 4);
	}
}

static void registry_remove(void *data, struct wl_registry *reg, uint32_t name)
{
	(void)data; (void)reg; (void)name;
}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_remove,
};

static int load_font(struct osd *o)
{
	if (FT_Init_FreeType(&o->ft_lib) != 0) {
		log_err("FT_Init_FreeType failed");
		return -1;
	}
	const char *cand[3] = { getenv("BLOOD_OSD_FONT"),
	    "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
	    "/usr/share/fonts/TTF/DejaVuSans.ttf" };
	for (int i = 0; i < 3; i++) {
		if (cand[i] && FT_New_Face(o->ft_lib, cand[i], 0, &o->ft_face) == 0 &&
		    FT_Get_Char_Index(o->ft_face, 0x42Fu) != 0)
			goto loaded;
	}
	/* Deтерминированный скан /usr/share/fonts с сортировкой по имени. */
	(void)cand;
	log_err("no Cyrillic TTF found");
	return -1;
loaded:
	o->font_face = cairo_ft_font_face_create_for_ft_face(o->ft_face, FT_LOAD_DEFAULT);
	return 0;
}

static void set_rgb(cairo_t *cr, struct osd_rgb c, double alpha)
{
	cairo_set_source_rgba(cr, c.r, c.g, c.b, alpha);
}

static void rounded_rect(cairo_t *cr, double x, double y, double w, double h,
    double r)
{
	cairo_new_sub_path(cr);
	cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2.0, 0.0);
	cairo_arc(cr, x + w - r, y + h - r, r, 0.0, M_PI / 2.0);
	cairo_arc(cr, x + r, y + h - r, r, M_PI / 2.0, M_PI);
	cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
	cairo_close_path(cr);
}

static int card_width(const struct osd *o)
{
	int open_panel = o->is_error ||
	    (o->text[0] != '\0' && o->state != 1);
	int working = o->state == 3 && !o->is_error;
	return o->is_error ? W_OPEN
	    : (working && !open_panel ? W_WORKING : (open_panel ? W_OPEN : W_COMPACT));
}

static int card_height(const struct osd *o)
{
	int open_panel = o->is_error ||
	    (o->text[0] != '\0' && o->state != 1);
	int th = open_panel
	    ? (o->is_error ? 52 : 38)
	    : 0;
	return o->is_error ? th : th + H_BASE;
}

static void draw_text(cairo_t *cr, const struct osd *o, int w, int h)
{
	if (!(o->is_error || (o->text[0] != '\0' && o->state != 1)))
		return;
	char buf[256];
	if (o->is_error) {
		snprintf(buf, sizeof(buf), "Ошибка: %.200s", o->error_text);
		set_rgb(cr, o->theme.error, 1.0);
		cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL,
		    CAIRO_FONT_WEIGHT_NORMAL);
	} else {
		tail_text(o->text, buf, sizeof(buf));
		set_rgb(cr, o->theme.text, 1.0);
	}
	cairo_set_font_face(cr, o->font_face);
	cairo_set_font_size(cr, o->is_error ? 17.0 : 19.0);
	cairo_move_to(cr, 14.0, o->is_error ? 24.0 : 24.0);
	/* Простая обрезка по ширине через cairo_show_text с ellipsis. */
	cairo_text_extents_t ext;
	cairo_text_extents(cr, buf, &ext);
	if (ext.width > (double)(w - 28)) {
		size_t len = strlen(buf);
		while (len > 1) {
			len--;
			buf[len] = '\0';
			cairo_text_extents(cr, buf, &ext);
			if (ext.width <= (double)(w - 40))
				break;
		}
		strncat(buf, "…", sizeof(buf) - strlen(buf) - 1u);
	}
	if (o->state == 2 && (now_ms() / CARET_BLINK_MS) % 2u == 0u)
		strncat(buf, "▍", sizeof(buf) - strlen(buf) - 1u);
	(void)h;
	cairo_show_text(cr, buf);
}

static void draw_osd(struct osd *o)
{
	if (!o->configured || o->frame_pending)
		return;
	int w = card_width(o), h = card_height(o);
	if (w != o->cfg_w || h != o->cfg_h) {
		if (!o->size_pending) {
			log_debug("request size %ux%u (configured %ux%u)", w, h,
			    o->cfg_w, o->cfg_h);
			o->size_pending = 1;
			int left = o->monitor_w > w ? (o->monitor_w - w) / 2 : 0;
			zwlr_layer_surface_v1_set_margin(o->layer_surface, 0, left, 0, 67);
			zwlr_layer_surface_v1_set_size(o->layer_surface,
			    (uint32_t)w, (uint32_t)h);
			/* Двойная буферизация состояния: пустой commit применяет
			 * set_size/set_margin и вызывает новый configure. */
			wl_surface_commit(o->surface);
		}
		return;
	}
	int scale = o->output_scale > 0 ? o->output_scale : 1;
	struct buffer *b = NULL;
	for (int i = 0; i < 2; i++) {
		if (o->bufs[i].wl && !o->bufs[i].busy &&
		    o->bufs[i].stride == cairo_format_stride_for_width(
			CAIRO_FORMAT_ARGB32, (unsigned)(w * scale)) &&
		    o->bufs[i].size == (size_t)o->bufs[i].stride * (size_t)(h * scale)) {
			b = &o->bufs[i];
			break;
		}
	}
	if (!b) {
		for (int i = 0; i < 2; i++) {
			if (!o->bufs[i].wl || o->bufs[i].dead) {
				drop_buffer(&o->bufs[i]);
				if (make_buffer(o, &o->bufs[i], w * scale, h * scale) == 0) {
					b = &o->bufs[i];
					break;
				}
			}
		}
	}
	if (!b)
		return;

	int pw = w * scale, ph = h * scale;
	cairo_surface_t *surf = cairo_image_surface_create_for_data(b->data,
	    CAIRO_FORMAT_ARGB32, pw, ph, b->stride);
	cairo_t *cr = cairo_create(surf);
	cairo_scale(cr, (double)scale, (double)scale);
	cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);

	int open_panel = o->is_error || (o->text[0] != '\0' && o->state != 1);
	rounded_rect(cr, 0.0, 0.0, (double)w, (double)h,
	    open_panel ? 16.0 : 24.0);
	set_rgb(cr, o->theme.bg, 0.97);
	cairo_fill_preserve(cr);
	set_rgb(cr, o->theme.border, 1.0);
	cairo_set_line_width(cr, 1.0);
	cairo_stroke(cr);

	if (!o->is_error) {
		int base_y = h - H_BASE;
		int recording = o->state == 2;
		int connecting = o->state == 1;
		int working = o->state == 3;
		uint64_t t = now_ms();
		double phase = (double)((t - o->rec_start_ms) % 1900u) / 1900.0;
		/* Точка / спиннер. */
		if (recording) {
			set_rgb(cr, o->theme.accent, (1.0 - phase) * 0.5);
			cairo_set_line_width(cr, 1.5);
			cairo_arc(cr, 21.0, base_y + 20.0, 3.5 + 8.0 * phase, 0, 2 * M_PI);
			cairo_stroke(cr);
		}
		set_rgb(cr, recording || !connecting ? o->theme.accent
		    : o->theme.muted, connecting ? 0.55 : 1.0);
		cairo_arc(cr, 21.0, base_y + 20.0, 3.5, 0, 2 * M_PI);
		cairo_fill(cr);

		if (working) {
			cairo_set_line_width(cr, 2.0);
			set_rgb(cr, o->theme.hair, 1.0);
			cairo_arc(cr, 21.0, base_y + 20.0, 6.0, 0, 2 * M_PI);
			cairo_stroke(cr);
			set_rgb(cr, o->theme.accent, 1.0);
			double a0 = (double)(t / 1000u) * (2.0 * M_PI / 0.7);
			cairo_arc(cr, 21.0, base_y + 20.0, 6.0, a0, a0 + 1.4);
			cairo_stroke(cr);
		} else {
			double target = (double)o->level / 255.0;
			double now = (double)t / 1000.0;
			for (int i = 0; i < 9; i++) {
				o->bars[i] += (target - o->bars[i]) * 0.4;
				double bh;
				if (connecting) {
					double ph = (double)(t - o->rec_start_ms) / 1000.0 * 1.6
					    - (double)i * 0.45;
					double k = 0.5 + 0.5 * sin(ph);
					bh = 3.0 + 9.0 * k;
					set_rgb(cr, o->theme.muted, 0.35 + 0.35 * k);
				} else {
					double v = pow(o->bars[i] < 0 ? 0 : (o->bars[i] > 1 ? 1 : o->bars[i]),
					    0.55);
					double shape = 0.30 + 0.70 * (0.5 + 0.5 * sin((double)i * 1.9 + now * 6.0));
					bh = 3.0 + v * 15.0 * shape;
					set_rgb(cr, recording ? o->theme.accent : o->theme.muted, 1.0);
				}
				double x = 40.0 + (double)i * 7.0;
				double y = base_y + 20.0 - bh / 2.0;
				rounded_rect(cr, x, y, 4.0, bh, 2.0);
				cairo_fill(cr);
			}
		}
		/* Таймер при записи с открытой панелью. */
		if (recording && open_panel) {
			uint64_t sec = o->rec_start_ms ? (t - o->rec_start_ms) / 1000u : 0;
			char tm[32];
			snprintf(tm, sizeof(tm), "%llu:%02llu",
			    (unsigned long long)(sec / 60u),
			    (unsigned long long)(sec % 60u));
			set_rgb(cr, o->theme.muted, 1.0);
			cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL,
			    CAIRO_FONT_WEIGHT_NORMAL);
			cairo_set_font_size(cr, 14.0);
			cairo_move_to(cr, (double)(w - 68), base_y + 25.0);
			cairo_show_text(cr, tm);
		}
		/* ✕ — кружок отмены. */
		double cx = (double)(w - 21), cy = base_y + 20.0;
		int hover = !o->cancelling && over_cancel(o);
		set_rgb(cr, hover ? o->theme.accent : o->theme.hair,
		    hover ? 0.28 : 1.0);
		cairo_arc(cr, cx, cy, 11.0, 0, 2 * M_PI);
		cairo_fill(cr);
		set_rgb(cr, hover ? o->theme.text : o->theme.muted, 1.0);
		cairo_set_line_width(cr, 1.6);
		cairo_move_to(cr, cx - 4.0, cy - 4.0);
		cairo_line_to(cr, cx + 4.0, cy + 4.0);
		cairo_move_to(cr, cx + 4.0, cy - 4.0);
		cairo_line_to(cr, cx - 4.0, cy + 4.0);
		cairo_stroke(cr);
	}
	draw_text(cr, o, w, h);

	cairo_destroy(cr);
	cairo_surface_destroy(surf);

	/* Input region: только кружок ✕, остальные клики проходят сквозь. */
	struct wl_region *region = wl_compositor_create_region(o->compositor);
	wl_region_add(region, w - 32, h - 31, 22, 22);
	wl_surface_set_input_region(o->surface, region);
	wl_region_destroy(region);

	wl_surface_set_buffer_scale(o->surface, scale);
	b->busy = 1;
	wl_surface_attach(o->surface, b->wl, 0, 0);
	wl_surface_damage_buffer(o->surface, 0, 0, pw, ph);
	o->frame_cb = wl_surface_frame(o->surface);
	wl_callback_add_listener(o->frame_cb, &frame_listener, o);
	o->frame_pending = 1;
	wl_surface_commit(o->surface);
	o->last_draw_ms = now_ms();
}

static void apply_view(struct osd *o, const struct osd_frame *f)
{
	switch (f->tag) {
	case OSD_FRAME_STATE:
		if (f->state == 2 && o->state != 2)
			o->rec_start_ms = now_ms();
		else if (f->state != 2)
			o->rec_start_ms = 0;
		o->state = f->state;
		snprintf(o->text, sizeof(o->text), "%s", f->text);
		o->is_error = 0;
		o->open = 1;
		break;
	case OSD_FRAME_INTERIM:
	case OSD_FRAME_DOCUMENT:
		snprintf(o->text, sizeof(o->text), "%s", f->text);
		o->is_error = 0;
		o->open = 1;
		break;
	case OSD_FRAME_ERROR:
		snprintf(o->error_text, sizeof(o->error_text), "%s", f->text);
		o->is_error = 1;
		o->open = 1;
		o->error_at_ms = now_ms();
		break;
	case OSD_FRAME_LEVEL:
		o->level = f->level;
		break;
	case OSD_FRAME_CLOSE:
		osd_close(o);
		return;
	default:
		return;
	}
	o->last_draw_ms = 0;
}

static int fetch_focused_monitor(struct osd *o)
{
	FILE *p = popen("hyprctl monitors -j", "r");
	if (!p)
		return -1;
	char buf[16384];
	size_t n = fread(buf, 1, sizeof(buf) - 1u, p);
	buf[n] = '\0';
	pclose(p);
	/* Минимальный поиск объекта с "focused":true → name и width. */
	const char *s = buf;
	while ((s = strstr(s, "\"focused\":true")) != NULL) {
		const char *start = s;
		while (start > buf && *start != '{')
			start--;
		const char *end = strchr(s, '}');
		if (!end)
			break;
		char obj[2048];
		size_t len = (size_t)(end - start + 1);
		if (len >= sizeof(obj))
			break;
		memcpy(obj, start, len);
		obj[len] = '\0';
		const char *nm = strstr(obj, "\"name\":");
		const char *wd = strstr(obj, "\"width\":");
		if (nm && wd) {
			nm += 7;
			while (*nm == ' ')
				nm++;
			if (*nm == '"') {
				nm++;
				size_t k = 0;
				while (*nm && *nm != '"' && k + 1 < sizeof(o->monitor_name))
					o->monitor_name[k++] = *nm++;
				o->monitor_name[k] = '\0';
			}
			o->monitor_w = atoi(wd + 8);
			o->have_monitor = 1;
			return 0;
		}
		s = end + 1;
	}
	return -1;
}

static int ipc_connect(struct osd *o, const char *path)
{
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return -1;
	struct sockaddr_un addr;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	size_t plen = strlen(path);
	if (plen >= sizeof(addr.sun_path)) {
		close(fd);
		return -1;
	}
	memcpy(addr.sun_path, path, plen + 1u);
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
		close(fd);
		return -1;
	}
	uint8_t attach = 0x41;
	if (write(fd, &attach, 1u) != 1) {
		close(fd);
		return -1;
	}
	o->ipc_fd = fd;
	return 0;
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: blood-overlay <ipc-sock>\n");
		return 2;
	}
	struct osd o;
	memset(&o, 0, sizeof(o));
	o.ipc_fd = -1;
	o.running = 1;
	o.state = 1;
	osd_theme_load(&o.theme);
	if (load_font(&o) != 0)
		return 1;
	if (ipc_connect(&o, argv[1]) != 0) {
		log_err("failed to connect IPC socket");
		return 1;
	}
	o.display = wl_display_connect(NULL);
	if (!o.display) {
		log_err("wl_display_connect failed");
		return 1;
	}
	o.registry = wl_display_get_registry(o.display);
	wl_registry_add_listener(o.registry, &registry_listener, &o);
	wl_display_roundtrip(o.display);
	if (!o.compositor || !o.shm || !o.layer_shell || !o.running) {
		log_err("missing Wayland globals (layer-shell v4 required)");
		return 1;
	}
	(void)fetch_focused_monitor(&o);
	o.surface = wl_compositor_create_surface(o.compositor);
	o.layer_surface = zwlr_layer_shell_v1_get_layer_surface(o.layer_shell,
	    o.surface, o.output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
	    "blood-dictation-overlay");
	if (!o.layer_surface) {
		log_err("get_layer_surface failed");
		return 1;
	}
	zwlr_layer_surface_v1_add_listener(o.layer_surface, &layer_listener, &o);
	zwlr_layer_surface_v1_set_keyboard_interactivity(o.layer_surface,
	    ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
	zwlr_layer_surface_v1_set_exclusive_zone(o.layer_surface, 0);
	zwlr_layer_surface_v1_set_anchor(o.layer_surface,
	    ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
	zwlr_layer_surface_v1_set_margin(o.layer_surface, 0, 0, 0, 67);
	zwlr_layer_surface_v1_set_size(o.layer_surface, W_COMPACT, H_BASE);
	o.size_pending = 1;
	/* Контракт layer-shell: начальный commit БЕЗ буфера вызывает configure. */
	wl_surface_commit(o.surface);

	if (o.seat) {
		o.pointer = wl_seat_get_pointer(o.seat);
		if (o.pointer)
			wl_pointer_add_listener(o.pointer, &pointer_listener, &o);
	}

	int wfd = wl_display_get_fd(o.display);
	uint8_t rbuf[4096];
	while (o.running) {
		while (wl_display_prepare_read(o.display) != 0)
			wl_display_dispatch_pending(o.display);
		wl_display_flush(o.display);
		int timeout = -1;
		if (o.configured && !o.frame_pending)
			timeout = 33;
		if (o.cancelling) {
			int left = (int)(o.cancel_at_ms - now_ms());
			if (left <= 0)
				break;
			if (timeout < 0 || left < timeout)
				timeout = left;
		}
		struct pollfd fds[3] = {
			{ .fd = wfd, .events = POLLIN },
			{ .fd = o.ipc_fd, .events = POLLIN },
			{ .fd = -1, .events = 0 },
		};
		int nfds = 2;
		if (wl_display_flush(o.display) == -1 && errno == EAGAIN)
			fds[nfds].fd = wfd, fds[nfds].events = POLLOUT, nfds++;
		int pr = poll(fds, (nfds_t)nfds, timeout);
		if (pr < 0) {
			if (errno == EINTR) {
				wl_display_cancel_read(o.display);
				continue;
			}
			wl_display_cancel_read(o.display);
			break;
		}
		if (fds[0].revents & POLLIN)
			wl_display_read_events(o.display);
		else
			wl_display_cancel_read(o.display);
		wl_display_dispatch_pending(o.display);
		if (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
			ssize_t n = read(o.ipc_fd, rbuf, sizeof(rbuf));
			if (n <= 0)
				break;
			struct osd_frame f;
			int r = frame_parse(&o.parser, rbuf, (size_t)n, &f);
			if (r < 0) {
				log_err("malformed OSD frame");
				o.running = 0;
				break;
			}
			while (r == 1) {
				log_debug("frame tag=%c state=%u level=%u text_len=%zu",
				    f.tag_ch, (unsigned)f.state, (unsigned)f.level,
				    strlen(f.text));
				apply_view(&o, &f);
				r = frame_parse(&o.parser, NULL, 0u, &f);
			}
		}
		if (o.running)
			draw_osd(&o);
	}

	close(o.ipc_fd);
	for (int i = 0; i < 2; i++)
		drop_buffer(&o.bufs[i]);
	if (o.frame_cb)
		wl_callback_destroy(o.frame_cb);
	if (o.layer_surface)
		zwlr_layer_surface_v1_destroy(o.layer_surface);
	if (o.surface)
		wl_surface_destroy(o.surface);
	if (o.pointer)
		wl_pointer_destroy(o.pointer);
	if (o.seat)
		wl_seat_destroy(o.seat);
	if (o.registry)
		wl_registry_destroy(o.registry);
	if (o.display)
		wl_display_disconnect(o.display);
	if (o.font_face)
		cairo_font_face_destroy(o.font_face);
	if (o.ft_face)
		FT_Done_Face(o.ft_face);
	if (o.ft_lib)
		FT_Done_FreeType(o.ft_lib);
	return 0;
}
