#include "osd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t read_u32le(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	    ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int utf8_valid(const uint8_t *s, size_t n)
{
	size_t i = 0;
	while (i < n) {
		uint8_t c = s[i];
		size_t extra;
		uint32_t cp;
		uint32_t min_cp;
		if (c < 0x80u) {
			i++;
			continue;
		} else if ((c & 0xe0u) == 0xc0u) {
			extra = 1;
			cp = c & 0x1fu;
			min_cp = 0x80u;
		} else if ((c & 0xf0u) == 0xe0u) {
			extra = 2;
			cp = c & 0x0fu;
			min_cp = 0x800u;
		} else if ((c & 0xf8u) == 0xf0u) {
			extra = 3;
			cp = c & 0x07u;
			min_cp = 0x10000u;
		} else {
			return 0;
		}
		if (i + extra >= n)
			return 0;
		for (size_t k = 1; k <= extra; k++) {
			uint8_t cc = s[i + k];
			if ((cc & 0xc0u) != 0x80u)
				return 0;
			cp = (cp << 6) | (cc & 0x3fu);
		}
		if (cp < min_cp || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu))
			return 0;
		i += extra + 1;
	}
	return 1;
}

static void copy_text(char *dst, const uint8_t *src, size_t n)
{
	size_t k = n < OSD_MAX_TEXT - 1u ? n : OSD_MAX_TEXT - 1u;
	memcpy(dst, src, k);
	dst[k] = '\0';
	if (!utf8_valid((const uint8_t *)dst, k))
		dst[0] = '\0';
}

int frame_parse(struct frame_parser *p, const uint8_t *data, size_t n,
    struct osd_frame *out)
{
	memset(out, 0, sizeof(*out));
	out->tag_ch = p->len > 0u ? (char)p->buf[0] : '?';
	if (n > OSD_MAX_FRAME - p->len)
		return -1;
	if (n > 0u)
		memcpy(p->buf + p->len, data, n);
	p->len += n;
	if (p->len < 1u)
		return 0;

	uint8_t tag = p->buf[0];
	size_t need;
	size_t text_off;
	switch (tag) {
	case 'S':
		need = 6u;
		text_off = 6u;
		break;
	case 'I':
	case 'D':
	case 'E':
	case 'C':
		need = 5u;
		text_off = 5u;
		break;
	case 'L':
		if (p->len < 2u)
			return 0;
		out->tag = OSD_FRAME_LEVEL;
		out->level = p->buf[1];
		p->len -= 2u;
		memmove(p->buf, p->buf + 2u, p->len);
		return 1;
	default:
		return -1;
	}
	if (p->len < need)
		return 0;

	uint32_t tlen = read_u32le(p->buf + (tag == 'S' ? 2u : 1u));
	if ((size_t)tlen > OSD_MAX_FRAME - text_off)
		return -1;
	size_t total = text_off + (size_t)tlen;
	if (p->len < total)
		return 0;

	switch (tag) {
	case 'S':
		out->tag = OSD_FRAME_STATE;
		out->state = p->buf[1];
		break;
	case 'I':
		out->tag = OSD_FRAME_INTERIM;
		break;
	case 'D':
		out->tag = OSD_FRAME_DOCUMENT;
		break;
	case 'E':
		out->tag = OSD_FRAME_ERROR;
		break;
	case 'C':
		out->tag = OSD_FRAME_CLOSE;
		break;
	default:
		return -1;
	}
	copy_text(out->text, p->buf + text_off, tlen);
	p->len -= total;
	memmove(p->buf, p->buf + total, p->len);
	return 1;
}

/* Хвост текста в символах UTF-8 (не байтах), ≤110 с обрезкой по слову. */
const char *tail_text(const char *text, char *out, size_t cap)
{
	const char *s = text ? text : "";
	const char *end = s + strlen(s);
	const size_t limit = 110u;
	size_t chars = 0;
	const char *start = end;
	while (start > s) {
		const char *prev = start - 1;
		while (prev > s && ((uint8_t)(*prev) & 0xc0u) == 0x80u)
			prev--;
		if (chars == limit)
			break;
		start = prev;
		chars++;
	}
	size_t bytes = (size_t)(end - start);
	if (bytes >= cap)
		bytes = cap - 1u;
	memcpy(out, start, bytes);
	out[bytes] = '\0';
	if (start > s) {
		char *sp = strchr(out, ' ');
		if (sp && (size_t)(sp - out) < 18u)
			memmove(out, sp + 1, strlen(sp + 1) + 1u);
	}
	return out;
}

static struct osd_rgb hex_rgb(const char *s)
{
	struct osd_rgb c = { 0.0, 0.0, 0.0 };
	if (!s || s[0] != '#' || strlen(s) != 7u)
		return c;
	char buf[3] = { 0 };
	for (int i = 0; i < 3; i++) {
		buf[0] = s[1 + i * 2];
		buf[1] = s[2 + i * 2];
		long v = strtol(buf, NULL, 16);
		double *dst = i == 0 ? &c.r : (i == 1 ? &c.g : &c.b);
		*dst = (double)v / 255.0;
	}
	return c;
}

static void theme_set(struct osd_rgb *dst, const char *hex,
    const struct osd_rgb *fallback)
{
	if (hex && hex[0] == '#' && strlen(hex) == 7u)
		*dst = hex_rgb(hex);
	else
		*dst = *fallback;
}

void osd_theme_load(struct osd_theme *t)
{
	/* Tokyo Night по умолчанию (как deploy/blood-overlay.py:63-72). */
	t->bg = hex_rgb("#1a1b26");
	t->text = hex_rgb("#a9b1d6");
	t->accent = hex_rgb("#7aa2f7");
	t->muted = hex_rgb("#414868");
	t->faint = hex_rgb("#565f89");
	t->border = hex_rgb("#292e42");
	t->hair = hex_rgb("#24283b");
	t->error = hex_rgb("#f7768e");

	const char *home = getenv("HOME");
	if (!home)
		return;
	char path[1024];
	int n = snprintf(path, sizeof(path),
	    "%s/.local/state/omarchy/current/theme/colors.toml", home);
	if (n < 0 || (size_t)n >= sizeof(path))
		return;
	FILE *f = fopen(path, "rb");
	if (!f)
		return;
	char line[512];
	while (fgets(line, sizeof(line), f)) {
		char *eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq = '\0';
		char *key = line;
		while (*key == ' ' || *key == '\t' || *key == '\r' || *key == '\n')
			key++;
		char *end = eq - 1;
		while (end >= key && (*end == ' ' || *end == '\t' || *end == '\r'))
			*end-- = '\0';
		char *val = eq + 1;
		while (*val == ' ' || *val == '\t')
			val++;
		char *q1 = strchr(val, '"');
		if (!q1)
			q1 = strchr(val, '\'');
		if (q1) {
			val = q1 + 1;
			char *q2 = strchr(val, *q1);
			if (q2)
				*q2 = '\0';
		}
		struct osd_rgb *slot = NULL;
		const struct osd_rgb *fb = NULL;
		if (strcmp(key, "background") == 0) {
			slot = &t->bg; fb = &t->bg;
		} else if (strcmp(key, "foreground") == 0) {
			slot = &t->text; fb = &t->text;
		} else if (strcmp(key, "accent") == 0) {
			slot = &t->accent; fb = &t->accent;
		} else if (strcmp(key, "dark_foreground") == 0) {
			slot = &t->faint; fb = &t->faint;
		} else if (strcmp(key, "selection") == 0) {
			slot = &t->border; fb = &t->border;
		} else if (strcmp(key, "lighter_background") == 0) {
			slot = &t->hair; fb = &t->hair;
		} else if (strcmp(key, "red") == 0) {
			slot = &t->error; fb = &t->error;
		}
		if (slot)
			theme_set(slot, val, fb);
	}
	fclose(f);
}
