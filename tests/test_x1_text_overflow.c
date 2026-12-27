/* Regression tests for Episode I translated-text buffer overflow fixes (#149 and related). */
#include "main/e_message.h"
#include "ov02/umn_event_text_symbol_check.h"
#include "ztest.h"

#include <string.h>

#define CANARY_BYTE 0xA5

typedef struct GuardedBuf {
    char data[64];
    unsigned char guard[16];
} GuardedBuf;

static void guarded_reset(GuardedBuf *buf) {
    memset(buf->data, 0x5A, sizeof(buf->data));
    memset(buf->guard, CANARY_BYTE, sizeof(buf->guard));
}

static int guarded_intact(const GuardedBuf *buf, size_t used_size) {
    size_t i;
    for (i = used_size; i < sizeof(buf->data); i++) {
        if ((unsigned char)buf->data[i] != 0x5A) {
            return 0;
        }
    }
    for (i = 0; i < sizeof(buf->guard); i++) {
        if (buf->guard[i] != CANARY_BYTE) {
            return 0;
        }
    }
    return 1;
}

static void test_plain_copy_and_cat(void) {
    GuardedBuf buf;

    /* Normal copy + concat within bounds. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 16, "Simulate ");
    x1_eMessageCatN(buf.data, 16, "KOS-MOS");
    ZTEST_CHECK_STR(buf.data, "Simulate KOS-MO");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Exact fit (15 chars + NUL). */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 16, "0123456789abcde");
    ZTEST_CHECK_STR(buf.data, "0123456789abcde");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Overflow on copy truncates cleanly and preserves canary bytes. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 8, "ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    ZTEST_CHECK_STR(buf.data, "ABCDEFG");
    ZTEST_CHECK(guarded_intact(&buf, 8));

    /* Zero-size and 1-byte buffers and NULL arguments are handled safely. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 0, "hello");
    x1_eMessageCatN(buf.data, 0, "world");
    ZTEST_CHECK(guarded_intact(&buf, 0));

    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 1, "hello");
    ZTEST_CHECK_EQ(buf.data[0], '\0');
    ZTEST_CHECK(guarded_intact(&buf, 1));

    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 8, NULL);
    ZTEST_CHECK_EQ(buf.data[0], '\0');
    x1_eMessageCatN(buf.data, 8, NULL);
    ZTEST_CHECK_EQ(buf.data[0], '\0');
    ZTEST_CHECK(guarded_intact(&buf, 8));

    x1_eMessageCpyN(NULL, 8, "hello");
    x1_eMessageCatN(NULL, 8, "world");
}

static void test_ps2_control_codes_and_embedded_nuls(void) {
    GuardedBuf buf;
    /* FONT_OP_COLOR (0x0C) takes 3 RGB bytes; middle byte is 0x00 (embedded NUL). */
    const char color_prefix[] = {'\x0c', '\x80', '\x00', '\x80', 'A', '\0'};
    const unsigned char expected[] = {0x0c, 0x80, 0x00, 0x80, 'A', 'B', 'C', 0x00};
    const char text_with_color[] = {'A', 'B', '\x0c', '\x80', '\x00', '\x80', 'C', '\0'};
    const unsigned char expected_fit[] = {'A', 'B', 0x0c, 0x80, 0x00, 0x80, 0x00};
    const char icon0[] = {'\x1e', '\x00', '\0'};
    const unsigned char expected_icon[] = {0x1e, 0x00, 'O', 'K', 0x00};

    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 12, color_prefix);
    x1_eMessageCatN(buf.data, 12, "BC");
    ZTEST_CHECK_EQ(memcmp(buf.data, expected, sizeof(expected)), 0);
    ZTEST_CHECK(guarded_intact(&buf, 12));

    /* Truncation must never leave a partial FONT_OP_COLOR at the end. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 6, text_with_color);
    ZTEST_CHECK_STR(buf.data, "AB");
    ZTEST_CHECK(guarded_intact(&buf, 6));

    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 7, text_with_color);
    ZTEST_CHECK_EQ(memcmp(buf.data, expected_fit, sizeof(expected_fit)), 0);
    ZTEST_CHECK(guarded_intact(&buf, 7));

    /* Icon code (0x1E + icon id 0x00): embedded NUL icon id must survive copy+cat and never split. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 8, icon0);
    x1_eMessageCatN(buf.data, 8, "OK");
    ZTEST_CHECK_EQ(memcmp(buf.data, expected_icon, sizeof(expected_icon)), 0);
    ZTEST_CHECK(guarded_intact(&buf, 8));

    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 4, "AB");
    x1_eMessageCatN(buf.data, 4, icon0);
    ZTEST_CHECK_STR(buf.data, "AB");
    ZTEST_CHECK(guarded_intact(&buf, 4));
}

static void test_multibyte_euc_jp_glyphs(void) {
    GuardedBuf buf;
    const char euc[] = {(char)0xa4, (char)0xa2, (char)0xa4, (char)0xa4, '\0'};
    const unsigned char expected[] = {0xa4, 0xa2, 0x00};
    const char truncated_euc[] = {'X', (char)0xa4, '\0'};

    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 4, euc);
    ZTEST_CHECK_EQ(memcmp(buf.data, expected, sizeof(expected)), 0);
    ZTEST_CHECK(guarded_intact(&buf, 4));

    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 8, truncated_euc);
    ZTEST_CHECK_STR(buf.data, "X");
    ZTEST_CHECK(guarded_intact(&buf, 8));
}

static void test_legacy_cursor_consistency(void) {
    GuardedBuf buf;

    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 16, "Hello ");
    x1_eMessageCat("World");
    ZTEST_CHECK_STR(buf.data, "Hello World");
    ZTEST_CHECK(guarded_intact(&buf, 16));
}

static void test_self_copy_and_self_cat(void) {
    GuardedBuf buf;
    const char color_msg[] = {'A', 'B', '\x0c', '\x80', '\x00', '\x80', 'C', '\0'};
    const unsigned char expected_double_color[] = {'A', 'B',  0x0c, 0x80, 0x00, 0x80, 'C', 'A',
                                                   'B', 0x0c, 0x80, 0x00, 0x80, 'C',  0x00};

    /* Self-copy full fit (plain ASCII). */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 16, "Hello");
    x1_eMessageCpyN(buf.data, 16, buf.data);
    ZTEST_CHECK_STR(buf.data, "Hello");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Self-copy in-place truncation (plain ASCII). */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 16, "ABCDEFGHIJ");
    x1_eMessageCpyN(buf.data, 6, buf.data);
    ZTEST_CHECK_STR(buf.data, "ABCDE");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Self-copy in-place truncation drops a partial FONT_OP_COLOR atomically. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 16, color_msg);
    x1_eMessageCpyN(buf.data, 6, buf.data);
    ZTEST_CHECK_STR(buf.data, "AB");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Self-concat copies original content once (does not overwrite NUL and loop to limit). */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 32, "Hi");
    x1_eMessageCatN(buf.data, 32, buf.data);
    ZTEST_CHECK_STR(buf.data, "HiHi");
    ZTEST_CHECK(guarded_intact(&buf, 32));

    /* Suffix self-concat (dst < src <= end). */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 32, "Hi");
    x1_eMessageCatN(buf.data, 32, buf.data + 1);
    ZTEST_CHECK_STR(buf.data, "Hii");
    ZTEST_CHECK(guarded_intact(&buf, 32));

    /* Self-concat with embedded NUL inside FONT_OP_COLOR. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 32, color_msg);
    x1_eMessageCatN(buf.data, 32, buf.data);
    ZTEST_CHECK_EQ(memcmp(buf.data, expected_double_color, sizeof(expected_double_color)), 0);
    ZTEST_CHECK(guarded_intact(&buf, 32));

    /* Self-concat that exceeds capacity truncates cleanly without overflowing. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 8, "12345");
    x1_eMessageCatN(buf.data, 8, buf.data);
    ZTEST_CHECK_STR(buf.data, "1234512");
    ZTEST_CHECK(guarded_intact(&buf, 8));
}

static void test_font_op_glyph_atomic(void) {
    GuardedBuf buf;
    const char glyph0[] = {'\x1b', '\x00', 'O', 'K', '\0'};
    const unsigned char expected_glyph0[] = {0x1b, 0x00, 'O', 'K', '!', 0x00};
    const char text_then_glyph0[] = {'A', 'B', '\x1b', '\x00', 'C', '\0'};
    const unsigned char expected_fit[] = {'A', 'B', 0x1b, 0x00, 0x00};

    /* 0x1B 0x00 (FONT_OP_GLYPH with NUL operand) must survive copy + cat intact. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 12, glyph0);
    x1_eMessageCatN(buf.data, 12, "!");
    ZTEST_CHECK_EQ(memcmp(buf.data, expected_glyph0, sizeof(expected_glyph0)), 0);
    ZTEST_CHECK(guarded_intact(&buf, 12));

    /* Truncation leaving only 1 byte before NUL must omit 0x1B 0x00 atomically. */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 4, text_then_glyph0);
    ZTEST_CHECK_STR(buf.data, "AB");
    ZTEST_CHECK(guarded_intact(&buf, 4));

    /* Exact fit for "AB" + 0x1B 0x00 + NUL (5 bytes). */
    guarded_reset(&buf);
    x1_eMessageCpyN(buf.data, 5, text_then_glyph0);
    ZTEST_CHECK_EQ(memcmp(buf.data, expected_fit, sizeof(expected_fit)), 0);
    ZTEST_CHECK(guarded_intact(&buf, 5));
}

static void test_bounded_source_copy(void) {
    GuardedBuf buf;
    /* Non-NUL-terminated source slice: "ABCD" followed by garbage. */
    const char unterminated[] = {'A', 'B', 'C', 'D', 'X', 'Y'};
    /* Truncated FONT_OP_COLOR at src_len (only 3 bytes of 4-byte command inside slice). */
    const char trunc_color[] = {'A', 'B', '\x0c', '\x80', '\x00', '\x80', 'Z'};
    /* Truncated icon (0x1E) at src_len (only opcode byte inside slice). */
    const char trunc_icon[] = {'A', 'B', '\x1e', '\x01', 'Z'};
    /* Truncated FONT_OP_GLYPH (0x1B) at src_len. */
    const char trunc_glyph[] = {'A', 'B', '\x1b', '\x00', 'Z'};
    /* Truncated FONT_OP_CONFIG (0x15) and FONT_OP_POSITION (0x08) at src_len == 1. */
    const char trunc_config[] = {'\x15', '\x05', '1', '2', '3', '4', '5'};
    const char trunc_pos[] = {'\x08', '\xff', '1', '2'};
    /* Truncated EUC-JP lead byte at src_len. */
    const char trunc_euc[] = {'X', (char)0xa4, (char)0xa2};
    /* Embedded NUL inside source before src_len stops early. */
    const char early_nul[] = {'O', 'K', '\0', 'N', 'O'};
    const unsigned char expected_full_color[] = {'A', 'B', 0x0c, 0x80, 0x00, 0x80, 0x00};

    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, unterminated, 4);
    ZTEST_CHECK_STR(buf.data, "ABCD");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Zero source length produces empty string. */
    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, unterminated, 0);
    ZTEST_CHECK_EQ(buf.data[0], '\0');
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Stops at NUL before src_len. */
    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, early_nul, sizeof(early_nul));
    ZTEST_CHECK_STR(buf.data, "OK");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Truncated FONT_OP_COLOR at src_len (1, 2, or 3 bytes of 4) is omitted atomically. */
    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_color, 3);
    ZTEST_CHECK_STR(buf.data, "AB");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_color, 5);
    ZTEST_CHECK_STR(buf.data, "AB");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Full 4-byte FONT_OP_COLOR inside src_len (6 bytes total) is copied whole. */
    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_color, 6);
    ZTEST_CHECK_EQ(memcmp(buf.data, expected_full_color, sizeof(expected_full_color)), 0);
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Truncated 0x1E icon code at src_len is omitted atomically. */
    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_icon, 3);
    ZTEST_CHECK_STR(buf.data, "AB");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Truncated 0x1B glyph code at src_len is omitted atomically. */
    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_glyph, 3);
    ZTEST_CHECK_STR(buf.data, "AB");
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Truncated variable-length font commands (0x15, 0x08) at src_len == 1 and mid-payload. */
    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_config, 1);
    ZTEST_CHECK_EQ(buf.data[0], '\0');
    ZTEST_CHECK(guarded_intact(&buf, 16));

    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_config, 4);
    ZTEST_CHECK_EQ(buf.data[0], '\0');
    ZTEST_CHECK(guarded_intact(&buf, 16));

    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_pos, 1);
    ZTEST_CHECK_EQ(buf.data[0], '\0');
    ZTEST_CHECK(guarded_intact(&buf, 16));

    /* Truncated EUC-JP lead byte at src_len is omitted atomically. */
    guarded_reset(&buf);
    x1_eMessageCpyNN(buf.data, 16, trunc_euc, 2);
    ZTEST_CHECK_STR(buf.data, "X");
    ZTEST_CHECK(guarded_intact(&buf, 16));
}

static void test_umn_mail_header_capacity(void) {
    UmnMailHeader header;
    ZTEST_CHECK_EQ(sizeof(header.sender), 0x80);
    ZTEST_CHECK_EQ(sizeof(header.subject), 0x80);
}

int main(void) {
    test_plain_copy_and_cat();
    test_ps2_control_codes_and_embedded_nuls();
    test_multibyte_euc_jp_glyphs();
    test_legacy_cursor_consistency();
    test_self_copy_and_self_cat();
    test_font_op_glyph_atomic();
    test_bounded_source_copy();
    test_umn_mail_header_capacity();
    ZTEST_END();
}
