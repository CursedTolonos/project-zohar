/*
 * OV02 original TU 14: 0x00a0e938..0x00a0f674 (20 functions)
 */
#include "x1_release.h"
#include "common.h"
#include "shared.h"
#include "main/e_message.h"
#include "main/xgl_cd.h"
#include "main/xgl_font.h"
#include "ov02/ov02.h"
#include "ov02/title_hdd_install.h"
#include "ov02/umn_event_text_symbol_check.h"
#include "main/window_tex_load.h"
#include "main/data.h"

/* Tags of the event text, UmnEventTextSymbol.value: the names are in eventTextTagTable. */
#define UMN_EVENT_TAG_SPEECH 1     /* "speech": opens a block */
#define UMN_EVENT_TAG_CHAR 2       /* "char": the speaker of the block */
#define UMN_EVENT_TAG_MSG 3        /* "msg": the message text */
#define UMN_EVENT_TAG_MOT 4        /* "mot": the motion number */
#define UMN_EVENT_TAG_SPEECH_END 5 /* "/speech" */
#define UMN_EVENT_TAG_MEMO 6       /* "memo": skipped up to the closing tag */
#define UMN_EVENT_TAG_MEMO_END 7   /* "/memo" */
#define UMN_EVENT_TAG_COUNT 7
#define UMN_EVENT_SPEAKER_COUNT 2

/* UmnEventTextNumberGet bases. */
#define UMN_EVENT_NUMBER_OCTAL 0
#define UMN_EVENT_NUMBER_DECIMAL 1

/* Mail ids listed in event_tbl and compulsion_down_load_tbl. */
#define UMN_EVENT_MAIL_COUNT 18
#define UMN_COMPULSION_MAIL_COUNT 13

/* Attachment kinds (UmnMailHeader.attach) and the size of an umn_attach_tbl record: kind, id, quantity. */
#define UMN_ATTACH_PLUGIN 1
#define UMN_ATTACH_ITEM 2
#define UMN_ATTACH_WEAPON 3
#define UMN_ATTACH_MONEY 4
#define UMN_ATTACH_RECORD_SIZE 3
#define UMN_ATTACH_COUNT 23

/* Work area blocks the loaders hand back: the history tree is aligned to a CD sector. */
#define UMN_HISTORY_TREE_SIZE 0x800
#define UMN_TEXT_BLOCK_SIZE 0x800
/* umn_text holds one 0x80-byte record for each of the first six plugins. */
#define UMN_PLUGIN_TEXT_COUNT 6
#define UMN_PLUGIN_TEXT_SIZE 0x80

/*
 * event_end_mail (the two bytes 0x1D, 0x1E) is the one configured
 * follow-up mail: UmnEventEndMailCheck unlocks follow_mail_id's data byte 0
 * and registers it into the mailbox once trigger_mail_id has been read.
 */
typedef struct EventEndMail {
    signed char trigger_mail_id;
    signed char follow_mail_id;
} EventEndMail;

/* Record-count header of uet_text_buf; the speech records follow it, and the message texts
 * follow the records. */
typedef struct UmnEventTextRecordBuf {
    short count;
    unsigned short cur;
    UmnEventTextRecord records[];
} UmnEventTextRecordBuf;

/*
 * One record of data\umn\header.lst as read from the disc: a size word (the bytes after
 * it), the mail id, the 96-byte header of the mail's UML page and then its first two text
 * lines, the subject and the sender. Only the header fields UmnMailHeaderCreate reads are
 * modeled. All fields have a fixed width: the record is the file's, read in place.
 */
typedef struct UmnMailListBody {
    unsigned char unmodeled_00[8];
    unsigned char reply_ids[3];
    unsigned char attachment;
    unsigned short scenario_limit;
    unsigned char plugin;
    unsigned char unmodeled_0f;
    int cost;
    unsigned char unmodeled_14[0x4c];
    unsigned char text[]; /* +0x60: the subject line, then the sender line */
} UmnMailListBody;
_Static_assert(sizeof(UmnMailListBody) == 0x60, "the page header of a header.lst record");

typedef struct UmnMailList {
    int size;
    int mail_id;
    UmnMailListBody body;
} UmnMailList;

typedef struct UmnEventTextSymbol {
    unsigned char *text;
    short length;
    short value;
} UmnEventTextSymbol;

typedef struct UmnEventTextSymbolTable {
    UmnEventTextSymbol entry[UMN_EVENT_TAG_COUNT];
} UmnEventTextSymbolTable;

/* Event text tag names and codes, defined in the overlay data rather than in C. */
extern const UmnEventTextSymbolTable x1_eventTextTagTable;

typedef struct UmnEventTextCharTable {
    UmnEventTextSymbol entry[UMN_EVENT_SPEAKER_COUNT];
} UmnEventTextCharTable;

/* Speaker names, defined in the overlay data rather than in C. */
extern const UmnEventTextCharTable x1_eventTextSpeakerTable;

extern char *x1_eMessageNextWaitKeySearch(char *text);


/* File names of the history tree and the mail header list. */
const char x1_historyTreePath[] = "data\\endou\\umn\\histree.bin";
const char x1_mailHeaderListPath[] = "data\\umn\\header.lst";
static unsigned char umn_attach_tbl[UMN_ATTACH_COUNT * UMN_ATTACH_RECORD_SIZE] = {
    1, 1, 1, 1, 2, 1,  1, 3, 1,  2, 2, 5,  2, 6, 5,  2, 10, 5,  4, 4, 1, 4, 6, 1,  2, 23, 2,  3, 20, 1,  4, 4, 1,  4, 8,
    1, 1, 4, 1, 4, 72, 1, 4, 48, 1, 4, 24, 1, 4, 60, 1, 4,  40, 1, 1, 5, 1, 3, 22, 1, 4,  10, 2, 4,  20, 2, 3, 21, 1};
static unsigned char event_tbl[UMN_EVENT_MAIL_COUNT] = {0x00, 0x09, 0x06, 0x05, 0x11, 0x16, 0x1d, 0x29, 0x2c,
                                                        0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x43, 0x44, 0x47, 0x4d};
static EventEndMail event_end_mail = {0x1d, 0x1e};
static unsigned char kosmos_special_tbl[4][4] = {
    {0x29, 0x37, 0x00, 0x00}, {0x42, 0x38, 0x00, 0x00}, {0x46, 0x39, 0x3a, 0x00}, {0x4a, 0x3b, 0x00, 0x00}};
static signed char compulsion_down_load_tbl[UMN_COMPULSION_MAIL_COUNT] = {0x09, 0x11, 0x26, 0x27, 0x2d, 0x2e, 0x35,
                                                                          0x36, 0x37, 0x39, 0x3a, 0x44, 0x4d};
unsigned char *x1_UmnEventTextMakeWork = 0;
UmnEventTextRecordBuf *x1_uet_text_buf = 0;
int x1_uet_flag = 0;
unsigned char *x1_uet_file_end = 0;
UmnHistoryNode *x1_UmnHistoryTreeBuf = 0;
UmnMailHeader *x1_UmnMailHeaderBuf = 0;
char *x1_umn_text = 0;

/*
 * After a '<' the text is compared against the seven symbol names; on a
 * match *cursor advances past the name and its terminator and the symbol's
 * value is returned, otherwise 0.
 */
int x1_UmnEventTextSymbolCheck(unsigned char **x1_cursor) {
    int i;
    int n;

    if (**x1_cursor == '<') {
        UmnEventTextSymbolTable table;

        *x1_cursor = *x1_cursor + 1;
        table = x1_eventTextTagTable;
        for (i = 0; i < UMN_EVENT_TAG_COUNT; i++) {
            unsigned char *input = *x1_cursor;
            unsigned char *text = table.entry[i].text;

            for (n = 0; n < table.entry[i].length; n++) {
                if (input[n] != text[n]) {
                    break;
                }
            }
            if (n == table.entry[i].length) {
                *x1_cursor += n + 1;
                return table.entry[i].value;
            }
        }
    }
    return 0;
}

/* Matches a speaker name at *cursor; on a match advances *cursor past it and returns its value, otherwise 0. */
int x1_UmnEventTextCharCheck(unsigned char **x1_cursor) {
    UmnEventTextCharTable table;
    unsigned char *input;
    unsigned char *text;
    int i;
    int n;

    i = 0;
    table = x1_eventTextSpeakerTable;
    input = *x1_cursor;
    for (; UMN_EVENT_SPEAKER_COUNT > i; i++) {
        text = table.entry[i].text;
        n = 0;
        for (; n < table.entry[i].length; n++) {
            if (input[n] != text[n]) {
                break;
            }
        }
        if (n == table.entry[i].length) {
            *x1_cursor += n;
            return table.entry[i].value;
        }
    }
    return 0;
}

/* Reads digits at *cursor in base 8 or 10 (UMN_EVENT_NUMBER_OCTAL or _DECIMAL), advances *cursor and returns the value.
 */
int x1_UmnEventTextNumberGet(unsigned char **x1_cursor, int base) {
    unsigned char c;
    unsigned char value;
    int radix;
    unsigned int max_digit;

    value = 0;
    if (base == UMN_EVENT_NUMBER_DECIMAL) {
        max_digit = '9';
        radix = 10;
    } else {
        max_digit = '7';
        radix = 8;
    }
    for (;;) {
        unsigned int digit = **x1_cursor;

        if (digit < '0' || digit > max_digit) {
            break;
        }
        c = **x1_cursor;
        value *= radix;
        value += c - '0';
        *x1_cursor = *x1_cursor + 1;
    }
    return value;
}

/* Advances *str past every consecutive newline. */
void x1_UmnEventTextGyouJump(unsigned char **str) {
    unsigned char *x1_cursor = *str;
    unsigned char *next;

    if (*x1_cursor == '\n') {
        do {
            next = x1_cursor + 1;
            *str = next;
            x1_cursor = next;
        } while (*x1_cursor == '\n');
    }
}

/*
 * Copies one message body from *cursor into *dest up to the closing '<'.
 * A '\\' escape stores its numeric value; EMESSAGE_CODE_WAITKEY also skips the newline
 * run that follows. Terminates *dest and leaves *cursor 6 bytes past the '<'.
 */
void x1_UmnEventTextMessageMake(unsigned char **x1_cursor, unsigned char **dest) {
    unsigned char *out;
    unsigned char *p;
    unsigned char c;
    int value;

    p = *x1_cursor;
    if (*p != '<') {
        do {
            c = *p;
            if (c == '\\') {
                unsigned char *out;
                *x1_cursor = p + 1;
                value = x1_UmnEventTextNumberGet(x1_cursor, UMN_EVENT_NUMBER_OCTAL);
                if (value == EMESSAGE_CODE_WAITKEY) {
                    x1_UmnEventTextGyouJump(x1_cursor);
                }
                out = *dest;
                *out++ = value;
                *dest = out;
            } else {
                unsigned char *out;
                out = *dest;
                *out++ = c;
                *x1_cursor = p + 1;
                *dest = out;
            }
            p = *x1_cursor;
        } while (*p != '<');
    }
    out = *dest;
    *out++ = 0;
    *dest = out;
    *x1_cursor += 6;
}

/*
 * Loads event NN's script into the work arena, counts its speech blocks and
 * fills the record table at uet_text_buf from the event text.
 */
int x1_UmnEventTextMake(int event_no) {
    char name[] = "data\\umn\\event00.txt";
    int size;
    unsigned char *aligned;
    int count;
    int index;
    unsigned char *scan;
    unsigned char *x1_cursor;
    unsigned char *write;
    unsigned char *text;
    UmnEventTextRecordBuf *buf;
    UmnEventTextRecordBuf *head;
    UmnEventTextRecord *record;
    unsigned int tag;

    /* Picks the file for event_no and loads it into the aligned work area. */
    name[14] = '0' + event_no / 10;
    name[15] = '0' + event_no % 10;
    aligned = __builtin_align_up(x1_UmnEventTextMakeWork, 16);
    size = x1_xglCdGetFileSize(name);
    if (size < 0) {
        return -1;
    }
    x1_xglCdReadFile(name, aligned, 0, 1);
    x1_cursor = aligned;
    buf = x1_uet_text_buf;
    x1_uet_file_end = aligned + size;

    /* First pass: counts the speech blocks, skipping memo sections. */
    count = 0;
    scan = aligned;
    if (scan < x1_uet_file_end) {
        do {
            switch (x1_UmnEventTextSymbolCheck(&scan)) {
            case UMN_EVENT_TAG_MEMO: do { scan++;
                } while (x1_UmnEventTextSymbolCheck(&scan) != UMN_EVENT_TAG_MEMO_END);
                break;
            case UMN_EVENT_TAG_SPEECH: count++; break;
            }
            scan++;
        } while (scan < x1_uet_file_end);
    }

    head = buf;
    head->count = count;
    head->cur = 0;
    /* The message texts are copied behind the records. */
    write = (unsigned char *)&head->records[count];

    /* Second pass: fills one record per speech block as the tags are read. */
    index = 0;
    x1_UmnEventTextGyouJump(&x1_cursor);
    while (x1_cursor < x1_uet_file_end) {
        record = &buf->records[index];
        tag = x1_UmnEventTextSymbolCheck(&x1_cursor);
        switch (tag) {
        case UMN_EVENT_TAG_MEMO: do { x1_cursor++;
            } while (x1_UmnEventTextSymbolCheck(&x1_cursor) != UMN_EVENT_TAG_MEMO_END);
            break;
        case 0: return -1;
        case UMN_EVENT_TAG_SPEECH:
            x1_UmnEventTextNumberGet(&x1_cursor, UMN_EVENT_NUMBER_DECIMAL);
            record->count = 0;
            record->text = 0;
            do {
                record->number = 0;
            } while (0);
            record->value = 0;
            break;
        case UMN_EVENT_TAG_CHAR: record->value = x1_UmnEventTextCharCheck(&x1_cursor); break;
        case UMN_EVENT_TAG_MOT: record->number = x1_UmnEventTextNumberGet(&x1_cursor, UMN_EVENT_NUMBER_DECIMAL); break;
        case UMN_EVENT_TAG_MSG:
            text = write;
            record->text = (char *)text;
            x1_UmnEventTextGyouJump(&x1_cursor);
            x1_UmnEventTextMessageMake(&x1_cursor, &write);
            if (*text != 0) {
                do {
                    text = (unsigned char *)x1_eMessageNextWaitKeySearch((char *)text);
                    record->count++;
                } while (*text != 0);
            }
            break;
        case UMN_EVENT_TAG_SPEECH_END: index++; break;
        default: break;
        }
        x1_UmnEventTextGyouJump(&x1_cursor);
    }
    x1_uet_flag = 1;
    return 0;
}

/*
 * uet_text_buf holds a signed record count followed by 8-byte records;
 * advances the cursor by delta and returns the record at the new position,
 * or NULL once it runs past count.
 */
UmnEventTextRecord *x1_UmnEventTextNextGet(int delta) {
    UmnEventTextRecordBuf *buf = x1_uet_text_buf;
    UmnEventTextRecord *result;
    int wide_cur;
    short cur;

    wide_cur = buf->cur + delta;
    buf->cur = wide_cur;
    cur = wide_cur;
    result = 0;
    if (cur >= buf->count) {
        return result;
    }
    result = &buf->records[cur];
    return result;
}

/*
 * Returns the 1-based event_tbl index of mail_id, or 0 when mail_id is not listed
 * or its data byte has bit 2 set (already handled).
 */
int x1_UmnMailEventCheck(int mail_id) {
    unsigned char *data;
    int i;

    for (i = 0; i < UMN_EVENT_MAIL_COUNT; i++) {
        if (event_tbl[i] == mail_id) {
            data = x1_UmnMailDataGet(mail_id);
            if (*data & 4) {
                break;
            }
            return i + 1;
        }
    }
    return 0;
}

/*
 * Reading trigger_mail_id unlocks follow_mail_id: its data byte's bit 0 is
 * set once and the mail is registered into the mailbox.
 */
int x1_UmnEventEndMailCheck(int mail_id) {
    unsigned char *data;

    if (event_end_mail.trigger_mail_id == mail_id) {
        signed char *follow_ptr = &event_end_mail.follow_mail_id;

        data = x1_UmnMailDataGet(*follow_ptr);
        if (!(*data & 1)) {
            *data |= 1;
            x1_UmnMailBoxSet(*follow_ptr);
            return 1;
        }
    }
    return 0;
}

/*
 * work is the arena address UmnInit passes (UmnWorkEnd): the tree is read into the next
 * 0x800-aligned block and the address after it returned. The file holds one 4-byte node of
 * child mail ids for each mail id, read in place.
 */
unsigned char *x1_UmnHistoryTreeLoad(unsigned char *work) {
    unsigned char *aligned = __builtin_align_up(work, UMN_HISTORY_TREE_SIZE);
    unsigned char *next = aligned + UMN_HISTORY_TREE_SIZE;

    x1_UmnHistoryTreeBuf = (UmnHistoryNode *)aligned;
    x1_xglCdReadFile(x1_historyTreePath, x1_UmnHistoryTreeBuf, 0, 0);
    return next;
}

/* Returns the history node for history_id, or NULL when it is out of range. */
UmnHistoryNode *x1_UmnHistoryTreeGet(unsigned int history_id) {
    UmnHistoryNode *tree = x1_UmnHistoryTreeBuf;
    UmnHistoryNode *entry = 0;

    if (history_id < UMN_MAIL_COUNT) {
        entry = &tree[history_id];
    }
    return entry;
}

/*
 * The first kosmos_special_tbl record whose id matches copies its reward-code
 * characters, stopping at a 0 character, into UmnKosmosSpecialBox.
 */
void x1_UmnKosmosSpecialGetCheck(int id) {
    int i;
    int copied;
    int column;
    int slot;

    slot = 0;
    for (i = 0; i < 4; i++) {
        if (kosmos_special_tbl[i][0] == id) {
            copied = 0;
            column = 1;
            do {
                if (kosmos_special_tbl[i][column] == 0) {
                    break;
                }
                x1_UmnKosmosSpecialBox[slot] = kosmos_special_tbl[i][column];
                slot++;
                column++;
                copied++;
            } while (copied < 3);
            return;
        }
    }
}

unsigned char *x1_UmnMailAttachGet(int box_id) {
    return umn_attach_tbl + box_id * UMN_ATTACH_RECORD_SIZE;
}

/* Applies the attachment of mail box_id: unlocks a plugin, or adds items, weapons or money. */
void x1_UmnMailAttachSet(int box_id) {
    UmnMailSaveData *state = x1_UmnMailSaveData();
    unsigned char *attachment;
    int index;
    int scale;
    short exponent;
    int quantity;

    if (box_id <= 0) {
        return;
    }

    attachment = x1_UmnMailAttachGet(box_id - 1);
    switch (attachment[0]) {
    case UMN_ATTACH_PLUGIN: state->plugin_unlock_flags |= 1 << attachment[1]; break;
    case UMN_ATTACH_ITEM:
        if (attachment[2] != 0) {
            index = 0;
            do {
                x1_dataItmBoxInc(attachment[1]);
                index++;
                quantity = attachment[2];
            } while (index < (short)quantity);
        }
        break;
    case UMN_ATTACH_WEAPON:
        if (attachment[2] != 0) {
            index = 0;
            do {
                x1_dataWpnBoxInc(attachment[1]);
                index++;
                quantity = attachment[2];
            } while (index < (short)quantity);
        }
        break;
    case UMN_ATTACH_MONEY:
        scale = 10;
        quantity = attachment[2];
        exponent = quantity + 1;
        if (exponent != 0) {
            quantity = exponent;
            do {
                quantity--;
                scale *= 10;
            } while (quantity != 0);
        }
        x1_dataMoneyBoxInc(attachment[1] * scale);
        break;
    }
}

/* One mail header record per mail_id. */
UmnMailHeader *x1_UmnMailHeaderGet(int mail_id) {
    return &x1_UmnMailHeaderBuf[mail_id];
}

/* PORT: scans a PS2-encoded mail header string bounded by end, stepping whole over font
 * control codes (including 2-byte icon codes 0x1E) without stepping past end. */
static unsigned char *umnMailScanStringEnd(unsigned char *cursor, unsigned char *end) {
    while (cursor < end && *cursor != 0) {
        unsigned char code = *cursor;
        size_t step;

        if (code == EMESSAGE_CODE_ICON) {
            step = 2;
        } else if (code < 32) {
            if ((code == 8 || code == 21) && (size_t)(end - cursor) < 2) {
                return end;
            }
            step = (size_t)x1_xglFontGetSPcodeSize(code, cursor) + 1;
        } else {
            step = 1;
        }
        if (step > (size_t)(end - cursor)) {
            return end;
        }
        cursor += step;
    }
    return cursor;
}

/*
 * Builds the mail header table in the work area from the mail list file and
 * returns the address after it.
 */
unsigned char *x1_UmnMailHeaderCreate(unsigned char *work) {
    unsigned char *aligned = x1_UmnWorkAlign(work);
    unsigned char *list = aligned + sizeof(UmnMailHeader) * UMN_MAIL_COUNT;
    unsigned char *record = list;
    unsigned char *x1_cursor = list;
    UmnMailList *entry;
    UmnMailListBody *body;
    UmnMailHeader *header;
    unsigned char *subject;
    unsigned char *subject_end;
    unsigned char *sender;
    unsigned char *sender_end;
    unsigned char *record_end;
    int size;
    int slot;
    int level;
    int i;

    x1_UmnMailHeaderBuf = (UmnMailHeader *)aligned;
    memset(x1_UmnMailHeaderBuf, 0, sizeof(UmnMailHeader) * UMN_MAIL_COUNT);
    x1_xglCdReadFile(x1_mailHeaderListPath, list, 0, 0);
    /* Each record starts with a size and mail_id word, then the body, subject and sender text. */
    size = ((UmnMailList *)x1_cursor)->size;
    while (size != 0) {
        record_end = record + size + 4;
        x1_cursor = x1_cursor + 4;
        entry = (UmnMailList *)(x1_cursor - 4);
        header = x1_UmnMailHeaderBuf;
        header += entry->mail_id;
        x1_cursor = x1_cursor + 4;
        body = (UmnMailListBody *)x1_cursor;
        for (i = 0; i < 3; i++) {
            header->reply_ids[i] = body->reply_ids[i];
        }
        header->scenario_limit = body->scenario_limit;
        header->attach = body->attachment;
        slot = body->plugin >> 5;
        level = (body->plugin & 3) + 1;
        memset(header->kosmos_items, 0, 5);
        if (slot >= 1 && slot <= 4) {
            header->kosmos_items[slot - 1] = level;
        }
        header->cost = body->cost;
        subject = body->text;
        subject_end = umnMailScanStringEnd(subject, record_end);
        sender = (subject_end < record_end && *subject_end == 0) ? subject_end + 1 : record_end;
        sender_end = umnMailScanStringEnd(sender, record_end);
        /* Copies the subject and sender text, skipping their "Subject: " and "Sender: " labels. The
         * Japanese release's subject label has 6 bytes, its sender label 8. */
        {
            size_t subject_prefix = x1_release_is_japanese() ? 6 : 9;
            size_t subject_len = (size_t)(subject_end - subject);
            size_t sender_len = (size_t)(sender_end - sender);

            if (subject_len >= subject_prefix) {
                x1_eMessageCpyNN(header->subject, sizeof(header->subject), (const char *)(subject + subject_prefix),
                                 subject_len - subject_prefix);
            } else {
                header->subject[0] = '\0';
            }
            if (sender_len >= 8) {
                x1_eMessageCpyNN(header->sender, sizeof(header->sender), (const char *)(sender + 8), sender_len - 8);
            } else {
                header->sender[0] = '\0';
            }
        }
        record = record_end;
        x1_cursor = record;
        size = ((UmnMailList *)x1_cursor)->size;
    }
    /* The list stays behind the table: the original returned the end of the table, and the
     * next block (the history tree) is placed over the list once it was read. */
    return aligned + sizeof(UmnMailHeader) * UMN_MAIL_COUNT;
}

/* One 0x80-byte plugin text record for the first six ids, falling back to
 * the text base for anything else. */
char *x1_UmnPluginTextGet(unsigned int plugin_id) {
    char *text = x1_umn_text;
    char *entry = text;

    if (plugin_id < UMN_PLUGIN_TEXT_COUNT) {
        /* The records of the Japanese release's file are one byte shorter. */
        entry = x1_umn_text + plugin_id * (x1_release_is_japanese() ? UMN_PLUGIN_TEXT_SIZE - 1 : UMN_PLUGIN_TEXT_SIZE);
    }
    text = entry;
    return text;
}

/*
 * Loads the umntxt file into the work area at work: from the CD when mode is 0,
 * otherwise through MenuLoadFile. Returns the address after it.
 */
unsigned char *x1_UmnTextLoad(unsigned char *work, int mode) {
    static char f_name[] = "data\\endou\\umn\\umntxt.bin";
    unsigned char *aligned = x1_UmnWorkAlign(work);
    unsigned char *next = aligned + UMN_TEXT_BLOCK_SIZE;

    x1_umn_text = (char *)aligned;
    if (mode == 0) {
        x1_xglCdReadFile(f_name, x1_umn_text, 0, 1);
    } else {
        x1_MenuLoadFile(f_name, x1_umn_text);
    }
    return next;
}

/*
 * compulsion_down_load_tbl lists mail_id values with a forced-download
 * attachment; bit 7 of the mail data's second byte marks it downloaded.
 */
int x1_UmnMailCompulsionDownLoadCheck(int mail_id) {
    unsigned char *data;
    int i;

    for (i = 0; i < UMN_COMPULSION_MAIL_COUNT; i++) {
        if (compulsion_down_load_tbl[i] == mail_id) {
            data = x1_UmnMailDataGet(mail_id);
            if (data[1] & UMN_MAIL_ATTACH_TAKEN) {
                break;
            }
            return 1;
        }
    }
    return 0;
}

/* Points the event text buffer at the work area at work and returns the address after it. */
unsigned char *x1_UmnEventTextInit(unsigned char *work) {
    unsigned char *aligned = x1_UmnWorkAlign(work);

    x1_uet_text_buf = (UmnEventTextRecordBuf *)aligned;
    x1_uet_flag = 0;
    return aligned + UMN_EVENT_TEXT_BUFFER_SIZE;
}

extern const char x1_eventTagSpeech[];
extern const char x1_eventTagChar[];
extern const char x1_eventTagMsg[];
extern const char x1_eventTagMot[];
extern const char x1_eventTagSpeechEnd[];
extern const char x1_eventTagMemo[];
extern const char x1_eventTagMemoEnd[];
extern const char x1_eventSpeakerUkun[];
extern const char x1_eventSpeakerShion[];

const char x1_eventTagSpeech[8] = "speech";

const char x1_eventTagChar[8] = "char";

const char x1_eventTagMsg[8] = "msg";

const char x1_eventTagMot[8] = "mot";

const char x1_eventTagSpeechEnd[8] = "/speech";

const char x1_eventTagMemo[8] = "memo";

const char x1_eventTagMemoEnd[8] = "/memo";

const UmnEventTextSymbolTable x1_eventTextTagTable = {{{(unsigned char *)x1_eventTagSpeech, 6, 1},
                                                    {(unsigned char *)x1_eventTagChar, 4, 2},
                                                    {(unsigned char *)x1_eventTagMsg, 3, 3},
                                                    {(unsigned char *)x1_eventTagMot, 3, 4},
                                                    {(unsigned char *)x1_eventTagSpeechEnd, 7, 5},
                                                    {(unsigned char *)x1_eventTagMemo, 4, 6},
                                                    {(unsigned char *)x1_eventTagMemoEnd, 5, 7}}};

const char x1_eventSpeakerUkun[8] = "UKUN";

const char x1_eventSpeakerShion[8] = "SHION";

const UmnEventTextCharTable x1_eventTextSpeakerTable = {
    {{(unsigned char *)x1_eventSpeakerUkun, 4, 1}, {(unsigned char *)x1_eventSpeakerShion, 5, 2}}};
