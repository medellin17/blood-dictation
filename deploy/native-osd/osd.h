#ifndef BLOOD_OSD_H
#define BLOOD_OSD_H

#include <stddef.h>
#include <stdint.h>

#define OSD_MAX_FRAME 65536u
#define OSD_MAX_TEXT 8192u

/* Кадры демона на fallback-сокете (src/uibridge.blood:394-429):
 *   'S' + state:u8 + len:u32le + text
 *   'I'/'D'/'E'/'C' + len:u32le + text
 *   'L' + level:u8
 * Hex-транспорт используется только для резидентного Quickshell-плагина. */
enum osd_tag {
	OSD_FRAME_NONE = 0,
	OSD_FRAME_STATE,
	OSD_FRAME_INTERIM,
	OSD_FRAME_DOCUMENT,
	OSD_FRAME_ERROR,
	OSD_FRAME_LEVEL,
	OSD_FRAME_CLOSE,
	OSD_FRAME_BAD,
};

struct osd_frame {
	enum osd_tag tag;
	char tag_ch;
	uint8_t state;
	uint8_t level;
	char text[OSD_MAX_TEXT];
};

struct frame_parser {
	uint8_t buf[OSD_MAX_FRAME];
	size_t len;
};

/* 1 — разобран один кадр, 0 — нужно больше байт, -1 — битый/слишком длинный кадр. */
int frame_parse(struct frame_parser *p, const uint8_t *data, size_t n,
    struct osd_frame *out);

/* Проверка UTF-8; возвращает 1 при валидной последовательности. */
int utf8_valid(const uint8_t *s, size_t n);

/* Хвост текста ≤110 символов с обрезкой по слову (канон Service.qml:67-76). */
const char *tail_text(const char *text, char *out, size_t cap);

struct osd_rgb { double r, g, b; };

struct osd_theme {
	struct osd_rgb bg, text, accent, muted, faint, border, hair, error;
};

void osd_theme_load(struct osd_theme *t);

#endif
