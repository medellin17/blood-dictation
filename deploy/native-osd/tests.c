/* Детерминированные тесты парсера кадров, UTF-8, tail_text и темы. */
#include "osd.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put_u32le(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xffu);
	p[1] = (uint8_t)((v >> 8) & 0xffu);
	p[2] = (uint8_t)((v >> 16) & 0xffu);
	p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static int feed_str(struct frame_parser *p, const char *s,
    struct osd_frame *out)
{
	return frame_parse(p, (const uint8_t *)s, strlen(s), out);
}

int main(void)
{
	struct frame_parser p;
	struct osd_frame f;
	memset(&p, 0, sizeof(p));

	/* 'S' snapshot: state=2, "привет" */
	uint8_t snap[6 + 12];
	snap[0] = 'S';
	snap[1] = 2;
	put_u32le(snap + 2, 12);
	memcpy(snap + 6, "привет\0\0\0\0\0\0", 12);
	assert(frame_parse(&p, snap, sizeof(snap), &f) == 1);
	assert(f.tag == OSD_FRAME_STATE && f.state == 2);
	assert(strcmp(f.text, "привет") == 0);
	assert(p.len == 0);

	/* 'L' level */
	assert(feed_str(&p, "L\x64", &f) == 1);
	assert(f.tag == OSD_FRAME_LEVEL && f.level == 100);

	/* ПоFrames в одном буфере: 'I' + 'D' + 'C' */
	uint8_t stream[80];
	size_t n = 0;
	stream[n++] = 'I';
	put_u32le(stream + n, 6); n += 4;
	memcpy(stream + n, "абв", 6); n += 6;
	stream[n++] = 'D';
	put_u32le(stream + n, 6); n += 4;
	memcpy(stream + n, "где", 6); n += 6;
	stream[n++] = 'C';
	put_u32le(stream + n, 0); n += 4;

	assert(frame_parse(&p, stream, n, &f) == 1);
	assert(f.tag == OSD_FRAME_INTERIM && strcmp(f.text, "абв") == 0);
	assert(frame_parse(&p, NULL, 0, &f) == 1);
	assert(f.tag == OSD_FRAME_DOCUMENT && strcmp(f.text, "где") == 0);
	assert(frame_parse(&p, NULL, 0, &f) == 1);
	assert(f.tag == OSD_FRAME_CLOSE);
	assert(p.len == 0);

	/* Усечённый кадр: 0, затем доза */
	assert(frame_parse(&p, (const uint8_t *)"E\x06\0\0\0", 5u, &f) == 0);
	assert(feed_str(&p, "оши", &f) == 1);
	assert(f.tag == OSD_FRAME_ERROR && strcmp(f.text, "оши") == 0);

	/* Hex-строка (транспорт резидентного сокета) не принимается */
	assert(feed_str(&p, "532e", &f) == -1);
	memset(&p, 0, sizeof(p));

	/* len > лимита */
	uint8_t huge[5] = { 'D', 0xff, 0xff, 0xff, 0x7f };
	assert(frame_parse(&p, huge, sizeof(huge), &f) == -1);
	memset(&p, 0, sizeof(p));

	/* Битый UTF-8 отбрасывается, без падения */
	uint8_t bad[5 + 2] = { 'I', 2, 0, 0, 0, 0xc0, 0xaf };
	assert(frame_parse(&p, bad, sizeof(bad), &f) == 1);
	assert(f.text[0] == '\0');

	/* utf8_valid */
	assert(utf8_valid((const uint8_t *)"привет 🌍", strlen("привет 🌍")) == 1);
	assert(utf8_valid((const uint8_t *)"\xff", 1) == 0);
	assert(utf8_valid((const uint8_t *)"\xed\xa0\x80", 3) == 0);

	/* tail_text ≤110 символов, хвост */
	char src[1024], out[256];
	for (int i = 0; i < 200; i++)
		src[i] = 'a';
	src[200] = '\0';
	const char *t = tail_text(src, out, sizeof(out));
	size_t nchars = 0;
	for (size_t i = 0; t[i]; i++)
		if (((uint8_t)t[i] & 0xc0u) != 0x80u)
			nchars++;
	assert(nchars == 110);

	/* Тема: дефолт и загрузка colors.toml не падают */
	struct osd_theme th;
	memset(&th, 0, sizeof(th));
	osd_theme_load(&th);
	assert(th.bg.r > 0.0 && th.accent.b > 0.0);

	printf("osd-test: all passed\n");
	return 0;
}
