#ifndef INCLUDE_MAIN_E_MESSAGE_H
#define INCLUDE_MAIN_E_MESSAGE_H

#include <stddef.h>

#include "main/open_close_main.h"

/*
 * EMessageParam.flags. Low nibble is kept across eMessageMain's page starts.
 * TYPEWRITER reveals one glyph per frame, LINE_TIMING (set with it) restarts
 * the reveal counter on each line. PAGE_DONE is set once the whole page has
 * been output.
 */
#define EMESSAGE_FLAG_HEADER 0x01
#define EMESSAGE_FLAG_KEEP_MASK 0x0F
#define EMESSAGE_FLAG_TYPEWRITER 0x10
#define EMESSAGE_FLAG_LINE_TIMING 0x20
#define EMESSAGE_FLAG_PAGE_DONE 0x80

/* Modes beyond the shared E_MODE_* set: SHOW (0x20/0x21) prints at once,
 * OPEN (0x22/0x23) types the page glyph by glyph, LINE (0x24/0x25) line by line. */
#define EMESSAGE_MODE_LINE_START 0x24
#define EMESSAGE_MODE_LINE_STEP 0x25

/* Message string bytes: 30 is followed by an icon id, 31 ends a page (wait for a key). */
#define EMESSAGE_CODE_ICON 30
#define EMESSAGE_CODE_WAITKEY 31

typedef struct EMessageParam {
    unsigned char flags;
    unsigned char mode;
    unsigned char visible;
    unsigned char wrap_width_half;
    short x;
    short y;
    int draw_parameter;
    short text_x_offset;
    short text_y_offset;
    unsigned char color_r;
    unsigned char color_g;
    unsigned char color_b;
    unsigned char color_a;
    unsigned short text_timer;
    unsigned short frame;
    const char *text;
    unsigned char page_available;
    unsigned char page_index;
    unsigned char page_count;
    ECursolMainData x1_cursor;
} EMessageParam;

/* Functions and data used by other translation units. */
void x1_eMessageMain(EMessageParam *message);
void x1_eMessageSet(EMessageParam *message, const char *text);
void x1_eMessageTextChange(EMessageParam *message, const char *text);
void x1_eMessageModeChange(EMessageParam *message, unsigned char mode);
int x1_eMessageNextPage(EMessageParam *message, int reset_page);
void x1_eMessageDraw(EMessageParam *message);
void x1_eMessageCpy(char *destination, const char *source);
void x1_eMessageCat(const char *source);
/* PORT: bounded variants of x1_eMessageCpy / x1_eMessageCat that respect PS2 font control
 * sequences and multi-byte glyphs, never write past destination + destination_size - 1, and
 * always NUL-terminate when destination_size > 0. x1_eMessageCpyNN also bounds source reads
 * to source_length bytes. */
void x1_eMessageCpyN(char *destination, size_t destination_size, const char *source);
void x1_eMessageCpyNN(char *destination, size_t destination_size, const char *source, size_t source_length);
void x1_eMessageCatN(char *destination, size_t destination_size, const char *source);
int x1_eMessageNextGyouMaxGet(const char *text);
/* PORT: pixels added to the wrap width of the messages drawn from now on, for a message in a
 * window that a wider picture makes wider. 0 gives the game's own width back. */
void x1_eMessageWrapWiden(int pixels);
/* PORT: the width in pixels of a line of plain text. */
int x1_eMessageTextWidth(const char *text);
/* PORT: puts newlines in plain text so that no line passes max_width pixels. */
void x1_eMessageWrapLines(char *text, int max_width);

#endif /* INCLUDE_MAIN_E_MESSAGE_H */
