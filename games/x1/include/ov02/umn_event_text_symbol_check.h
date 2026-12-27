#ifndef INCLUDE_OV02_UMN_EVENT_TEXT_SYMBOL_CHECK_H
#define INCLUDE_OV02_UMN_EVENT_TEXT_SYMBOL_CHECK_H

#include "main/save_block.h"
#include "main/xgl_mc.h"

/* Mails of the mailbox: mail ids index the header table, the save record and the history tree. */
#define UMN_MAIL_COUNT 128

/* UmnHistoryNode.children, UmnMailHeader.reply_ids and UmnMailHeader.kosmos_items counts. */
#define UMN_MAIL_HISTORY_CHILDREN 3
#define UMN_MAIL_REPLY_COUNT 3
#define UMN_MAIL_KOSMOS_ITEMS 5

/* Second byte of the save record: the attachment id (UmnMailHeader.attach) plus this flag once it is taken. */
#define UMN_MAIL_ATTACH_TAKEN 0x80

/* Bytes UmnEventTextInit reserves for uet_text_buf and the event script UmnEventTextMake reads. */
#define UMN_EVENT_TEXT_BUFFER_SIZE 0x2000

/* UmnEventTextRecord.value: the speaker named by a "char" tag of the event text. */
#define UMN_EVENT_SPEAKER_UKUN 1
#define UMN_EVENT_SPEAKER_SHION 2

/*
 * One mail header record per mail_id (UmnMailHeaderCreate clears UMN_MAIL_COUNT
 * of them and fills them from the header.lst records). Sender and subject are
 * enlarged from 0x40 to 0x80 bytes to accommodate translated mail headers.
 */
#define UMN_MAIL_HEADER_TEXT_SIZE 0x80

typedef struct UmnMailHeader {
    char sender[UMN_MAIL_HEADER_TEXT_SIZE];        /* the Sender line of header.lst */
    char subject[UMN_MAIL_HEADER_TEXT_SIZE];       /* the Subject line of header.lst */
    unsigned char reply_ids[UMN_MAIL_REPLY_COUNT]; /* the mails the player can send as a reply, 0 = unused */
    unsigned char unmodeled_83;
    unsigned short scenario_limit;
    unsigned char attach;                              /* attachment id, 0 = none */
    unsigned char kosmos_items[UMN_MAIL_KOSMOS_ITEMS];
    int cost;
} UmnMailHeader;

/* One 8-byte speech record after the record-count header of uet_text_buf. */
typedef struct UmnEventTextRecord {
    short value;
    unsigned char count;
    signed char number;
    char *text;
} UmnEventTextRecord;

/*
 * The umn mail part of the save block (X1_SAVE_UMN_WORK, 168 bytes): the ids of the
 * mails received in arrival order (-1 for a free slot), the shop discount levels, the
 * plugin unlock bit set and the two bit sets of the Gnosis database. The layout is the
 * save block's, so every field has a fixed width.
 */
typedef struct UmnMailSaveData {
    signed char mail_ids[UMN_MAIL_COUNT];              /* +0x00 */
    unsigned char kosmos_items[UMN_MAIL_KOSMOS_ITEMS]; /* +0x80 */
    unsigned char unmodeled_85;
    unsigned short plugin_unlock_flags;    /* +0x86 */
    unsigned char monster_discovered[4];   /* +0x88: one bit per Gnosis met */
    unsigned char unmodeled_8c[0x0C];
    unsigned char monster_analysed[4];     /* +0x98: one bit per Gnosis analysed */
    unsigned char unmodeled_9c[0x0C];
} UmnMailSaveData;
_Static_assert(sizeof(UmnMailSaveData) == X1_SAVE_UMN_WORK_SIZE, "the mail part of the save block");

/* One node of the mail history tree: the ids of up to three child mails, -1 for none. */
typedef struct UmnHistoryNode {
    signed char children[UMN_MAIL_HISTORY_CHILDREN];
    unsigned char unmodeled_03;
} UmnHistoryNode;

/* Functions and data used by other translation units. */
/* The mail part of the save block. The original reached it through a linker alias of the
 * save block (umnMailSaveData). */
static inline UmnMailSaveData *x1_UmnMailSaveData(void) {
    return (UmnMailSaveData *)&x1_SaveData[X1_SAVE_UMN_WORK];
}
extern unsigned char *x1_UmnEventTextMakeWork;
int x1_UmnEventTextMake(int event_no);
UmnEventTextRecord *x1_UmnEventTextNextGet(int delta);
int x1_UmnMailEventCheck(int mail_id);
int x1_UmnEventEndMailCheck(int mail_id);
unsigned char *x1_UmnHistoryTreeLoad(unsigned char *work);
UmnHistoryNode *x1_UmnHistoryTreeGet(unsigned int history_id);
void x1_UmnKosmosSpecialGetCheck(int id);
unsigned char *x1_UmnMailAttachGet(int box_id);
void x1_UmnMailAttachSet(int box_id);
UmnMailHeader *x1_UmnMailHeaderGet(int mail_id);
unsigned char *x1_UmnMailHeaderCreate(unsigned char *work);
char *x1_UmnPluginTextGet(unsigned int plugin_id);
unsigned char *x1_UmnTextLoad(unsigned char *work, int mode);
int x1_UmnMailCompulsionDownLoadCheck(int mail_id);
unsigned char *x1_UmnEventTextInit(unsigned char *work);

#endif /* INCLUDE_OV02_UMN_EVENT_TEXT_SYMBOL_CHECK_H */
