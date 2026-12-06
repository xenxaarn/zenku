#include "htmltext.h"

#include <stdlib.h>
#include <string.h>

#define HT_LINE_MAX 1024
#define HT_WORD_MAX 256
#define HT_TAG_MAX 512
#define HT_TITLE_MAX 256
#define HT_ENT_MAX 12
#define HT_LINKS_MAX 128
#define HT_HREF_MAX 320

struct htmltext {
    int width;
    html_out_fn out;
    void *ctx;

    char line[HT_LINE_MAX];
    int line_len;
    char word[HT_WORD_MAX];
    int word_len;
    int style;
    int wrote_any;
    int blanks;

    char tag[HT_TAG_MAX];
    int tag_len;
    int in_tag;

    int in_script;
    int in_style;
    int in_title;
    int in_pre;

    char title[HT_TITLE_MAX];
    int title_len;

    char ent[HT_ENT_MAX];
    int ent_len;
    int in_ent;

    int in_a;
    int link_index;

    char links[HT_LINKS_MAX][HT_HREF_MAX];
    int link_count;
};

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static int ci_eq(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (lower(a[i]) != lower(b[i])) {
            return 0;
        }
    }
    return 1;
}

static void emit_line_now(struct htmltext *h)
{
    h->line[h->line_len] = '\0';
    h->out(h->ctx, h->line, h->line_len, h->style);
    h->line_len = 0;
    h->wrote_any = 1;
    h->blanks = 0;
}

static void flush_word(struct htmltext *h)
{
    int i;

    if (h->word_len == 0) {
        return;
    }
    if (h->line_len > 0) {
        if (h->line_len + 1 + h->word_len > h->width) {
            emit_line_now(h);
        } else {
            h->line[h->line_len++] = ' ';
        }
    }
    for (i = 0; i < h->word_len; i++) {
        if (h->line_len >= h->width) {
            emit_line_now(h);
        }
        h->line[h->line_len++] = h->word[i];
    }
    h->word_len = 0;
}

static void newline(struct htmltext *h)
{
    flush_word(h);
    if (h->line_len > 0) {
        emit_line_now(h);
    } else if (h->wrote_any && h->blanks == 0) {
        h->out(h->ctx, "", 0, h->style);
        h->blanks = 1;
    }
}

static void put_text_char(struct htmltext *h, char c)
{
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        flush_word(h);
        return;
    }
    if (h->word_len >= HT_WORD_MAX - 1) {
        flush_word(h);
    }
    h->word[h->word_len++] = c;
}

static void put_pre_char(struct htmltext *h, char c)
{
    if (c == '\r') {
        return;
    }
    if (c == '\n') {
        emit_line_now(h);
        return;
    }
    if (h->line_len < HT_LINE_MAX - 1) {
        h->line[h->line_len++] = c;
    }
}

static void put_word(struct htmltext *h, const char *s)
{
    while (*s) {
        put_text_char(h, *s++);
    }
}

static void decode_entity(struct htmltext *h)
{
    const char *e = h->ent;

    if (h->ent_len == 0) {
        put_text_char(h, '&');
        return;
    }
    if (e[0] == '#') {
        long v = 0;
        int i = 1;

        if (e[1] == 'x' || e[1] == 'X') {
            i = 2;
            while (e[i]) {
                char c = lower(e[i++]);

                if (c >= '0' && c <= '9') {
                    v = v * 16 + (c - '0');
                } else if (c >= 'a' && c <= 'f') {
                    v = v * 16 + (c - 'a' + 10);
                } else {
                    break;
                }
            }
        } else {
            while (e[i]) {
                if (e[i] >= '0' && e[i] <= '9') {
                    v = v * 10 + (e[i] - '0');
                }
                i++;
            }
        }
        put_text_char(h, (char)(v > 0 && v < 128 ? v : '?'));
        return;
    }
    if (ci_eq(e, "amp", 3) && h->ent_len == 3) {
        put_text_char(h, '&');
    } else if (ci_eq(e, "lt", 2) && h->ent_len == 2) {
        put_text_char(h, '<');
    } else if (ci_eq(e, "gt", 2) && h->ent_len == 2) {
        put_text_char(h, '>');
    } else if (ci_eq(e, "quot", 4) && h->ent_len == 4) {
        put_text_char(h, '"');
    } else if ((ci_eq(e, "apos", 4) && h->ent_len == 4) ||
               (ci_eq(e, "39", 2) && h->ent_len == 2)) {
        put_text_char(h, '\'');
    } else if (ci_eq(e, "nbsp", 4) && h->ent_len == 4) {
        put_text_char(h, ' ');
    } else if (ci_eq(e, "mdash", 5) && h->ent_len == 5) {
        put_text_char(h, '-');
    } else if (ci_eq(e, "ndash", 5) && h->ent_len == 5) {
        put_text_char(h, '-');
    } else if (ci_eq(e, "hellip", 6) && h->ent_len == 6) {
        put_word(h, "...");
    } else if (ci_eq(e, "copy", 4) && h->ent_len == 4) {
        put_text_char(h, 'c');
    } else {
        put_text_char(h, '&');
        for (int i = 0; i < h->ent_len; i++) {
            put_text_char(h, e[i]);
        }
    }
}

static int attr_value(const char *tag, const char *name, char *out, int cap)
{
    const char *p = tag;
    size_t nl = strlen(name);

    while (*p) {
        const char *start;
        size_t len;
        const char *q;

        while (*p && !((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))) {
            p++;
        }
        start = p;
        while (*p && ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                      (*p >= '0' && *p <= '9') || *p == '-' || *p == '_')) {
            p++;
        }
        len = (size_t)(p - start);
        if (len == 0) {
            break;
        }
        q = p;
        while (*q == ' ' || *q == '\t') {
            q++;
        }
        if (*q != '=') {
            continue;
        }
        q++;
        while (*q == ' ' || *q == '\t') {
            q++;
        }
        if (*q == '"' || *q == '\'') {
            char quote = *q++;
            const char *v = q;

            while (*q && *q != quote) {
                q++;
            }
            if (len == nl && ci_eq(start, name, nl)) {
                size_t n = (size_t)(q - v);

                if (n > (size_t)cap - 1) {
                    n = (size_t)cap - 1;
                }
                memcpy(out, v, n);
                out[n] = '\0';
                return 1;
            }
        } else {
            const char *v = q;

            while (*q && *q != ' ' && *q != '>') {
                q++;
            }
            if (len == nl && ci_eq(start, name, nl)) {
                size_t n = (size_t)(q - v);

                if (n > (size_t)cap - 1) {
                    n = (size_t)cap - 1;
                }
                memcpy(out, v, n);
                out[n] = '\0';
                return 1;
            }
        }
    }
    return 0;
}

static int add_link(struct htmltext *h, const char *href)
{
    size_t len = strlen(href);

    if (h->link_count >= HT_LINKS_MAX) {
        return h->link_count;
    }
    if (len > HT_HREF_MAX - 1) {
        len = HT_HREF_MAX - 1;
    }
    memcpy(h->links[h->link_count], href, len);
    h->links[h->link_count][len] = '\0';
    return ++h->link_count;
}

static void flush_title(struct htmltext *h)
{
    int start = 0;
    int end = h->title_len;

    while (start < end && (h->title[start] == ' ' || h->title[start] == '\t')) {
        start++;
    }
    while (end > start &&
           (h->title[end - 1] == ' ' || h->title[end - 1] == '\t')) {
        end--;
    }
    if (end <= start) {
        return;
    }
    newline(h);
    h->style = HTML_STYLE_HEADING;
    for (int i = start; i < end; i++) {
        put_text_char(h, h->title[i]);
    }
    newline(h);
    h->style = HTML_STYLE_NORMAL;
}

static int is_block(const char *name)
{
    static const char *const blocks[] = {
        "p", "div", "br", "tr", "ul", "ol", "table", "blockquote", "form",
        "section", "article", "header", "footer", "nav", "main", "hr",
        "h1", "h2", "h3", "h4", "h5", "h6", "li", "pre", "dl", "dt", "dd",
        NULL
    };

    for (int i = 0; blocks[i]; i++) {
        if (strcmp(name, blocks[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int is_heading(const char *name)
{
    return name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && name[2] == '\0';
}

static void process_tag(struct htmltext *h)
{
    char name[16];
    char href[HT_HREF_MAX];
    const char *t = h->tag;
    int closing = 0;
    int n = 0;

    if (*t == '!') {
        return; /* comment or doctype */
    }
    if (*t == '/') {
        closing = 1;
        t++;
    }
    while (*t && ((*t >= 'a' && *t <= 'z') || (*t >= 'A' && *t <= 'Z') ||
                  (*t >= '0' && *t <= '9')) && n < 15) {
        name[n++] = lower(*t++);
    }
    name[n] = '\0';

    if (h->in_script) {
        if (closing && strcmp(name, "script") == 0) {
            h->in_script = 0;
        }
        return;
    }
    if (h->in_style) {
        if (closing && strcmp(name, "style") == 0) {
            h->in_style = 0;
        }
        return;
    }

    if (strcmp(name, "script") == 0) {
        if (!closing) {
            h->in_script = 1;
        }
        return;
    }
    if (strcmp(name, "style") == 0) {
        if (!closing) {
            h->in_style = 1;
        }
        return;
    }
    if (strcmp(name, "title") == 0) {
        if (closing) {
            h->in_title = 0;
            flush_title(h);
        } else {
            h->in_title = 1;
            h->title_len = 0;
        }
        return;
    }
    if (strcmp(name, "pre") == 0) {
        newline(h);
        h->in_pre = !closing;
        return;
    }
    if (strcmp(name, "a") == 0) {
        if (closing) {
            if (h->in_a) {
                char marker[16];
                int k = 0;

                marker[k++] = '[';
                if (h->link_index >= 10) {
                    marker[k++] = (char)('0' + h->link_index / 10);
                }
                marker[k++] = (char)('0' + h->link_index % 10);
                marker[k++] = ']';
                for (int i = 0; i < k; i++) {
                    put_text_char(h, marker[i]);
                }
                h->in_a = 0;
            }
        } else if (attr_value(h->tag, "href", href, sizeof(href))) {
            h->link_index = add_link(h, href);
            h->in_a = 1;
        }
        return;
    }
    if (strcmp(name, "img") == 0) {
        char alt[64];

        if (attr_value(h->tag, "alt", alt, sizeof(alt)) && alt[0]) {
            put_text_char(h, '[');
            put_word(h, alt);
            put_text_char(h, ']');
        } else {
            put_word(h, "[image]");
        }
        return;
    }
    if (is_heading(name)) {
        if (closing) {
            newline(h);
            h->style = HTML_STYLE_NORMAL;
        } else {
            newline(h);
            h->style = HTML_STYLE_HEADING;
        }
        return;
    }
    if (strcmp(name, "li") == 0) {
        if (!closing) {
            newline(h);
            h->line[h->line_len++] = '-';
            h->line[h->line_len++] = ' ';
        }
        return;
    }
    if (strcmp(name, "br") == 0) {
        newline(h);
        return;
    }
    if (is_block(name)) {
        newline(h);
        return;
    }
}

struct htmltext *htmltext_new(int width, html_out_fn out, void *ctx)
{
    struct htmltext *h;

    if (width < 20) {
        width = 20;
    }
    h = (struct htmltext *)calloc(1, sizeof(*h));
    if (!h) {
        return NULL;
    }
    h->width = width;
    h->out = out;
    h->ctx = ctx;
    return h;
}

void htmltext_reset(struct htmltext *h, int width)
{
    if (!h) {
        return;
    }
    if (width < 20) {
        width = 20;
    }
    h->width = width;
    h->line_len = 0;
    h->word_len = 0;
    h->style = HTML_STYLE_NORMAL;
    h->wrote_any = 0;
    h->blanks = 0;
    h->tag_len = 0;
    h->in_tag = 0;
    h->in_script = 0;
    h->in_style = 0;
    h->in_title = 0;
    h->in_pre = 0;
    h->title_len = 0;
    h->ent_len = 0;
    h->in_ent = 0;
    h->in_a = 0;
    h->link_index = 0;
    h->link_count = 0;
}

void htmltext_feed(struct htmltext *h, const char *data, int len)
{
    for (int i = 0; i < len; i++) {
        char c = data[i];

        if (h->in_tag) {
            if (c == '>') {
                h->tag[h->tag_len] = '\0';
                h->in_tag = 0;
                h->tag_len = 0;
                process_tag(h);
            } else if (h->tag_len < HT_TAG_MAX - 1) {
                h->tag[h->tag_len++] = c;
            }
            continue;
        }
        if (h->in_ent) {
            if (c == ';') {
                h->in_ent = 0;
                h->ent[h->ent_len] = '\0';
                decode_entity(h);
                h->ent_len = 0;
            } else if (h->ent_len < HT_ENT_MAX - 1 &&
                       ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '#')) {
                h->ent[h->ent_len++] = c;
            } else {
                h->in_ent = 0;
                put_text_char(h, '&');
                for (int j = 0; j < h->ent_len; j++) {
                    put_text_char(h, h->ent[j]);
                }
                h->ent_len = 0;
                put_text_char(h, c);
            }
            continue;
        }
        if (c == '<') {
            h->in_tag = 1;
            h->tag_len = 0;
            continue;
        }
        if (c == '&') {
            h->in_ent = 1;
            h->ent_len = 0;
            continue;
        }
        if (h->in_script || h->in_style) {
            continue;
        }
        if (h->in_title) {
            if (h->title_len < HT_TITLE_MAX - 1) {
                h->title[h->title_len++] = c;
            }
            continue;
        }
        if (h->in_pre) {
            put_pre_char(h, c);
            continue;
        }
        put_text_char(h, c);
    }
}

void htmltext_finish(struct htmltext *h)
{
    if (!h) {
        return;
    }
    newline(h);
}

const char *htmltext_title(struct htmltext *h)
{
    h->title[h->title_len] = '\0';
    return h->title;
}

int htmltext_link_count(struct htmltext *h)
{
    return h->link_count;
}

const char *htmltext_link(struct htmltext *h, int index)
{
    if (index < 0 || index >= h->link_count) {
        return NULL;
    }
    return h->links[index];
}
