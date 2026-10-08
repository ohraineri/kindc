#ifndef KINDC_CORE_DOCUMENT_H
#define KINDC_CORE_DOCUMENT_H

typedef struct {
    float x, y;
} DPoint;

typedef struct {
    float x0, y0, x1, y1;
} DRect;

typedef struct {
    DPoint ul, ur, ll, lr;
} DQuad;

typedef struct {
    char *title;
    int page;
    int level;
} DocTocEntry;

typedef struct {
    DRect rect;
    char *uri;
    int page;
    int external;
} DocLink;

typedef struct {
    float em;
    const char *family;
    float line_height;
    const char *align;
    float margin;
    int publisher_css;
} DocStyle;

typedef struct {
    float scale;
    DRect src;
    int w, h;
} DocView;

typedef struct {
    unsigned char *px;
    int w, h, stride;
} Bitmap;

typedef struct {
    char *title;
    char *author;
    char *format;
    int pages;
    int reflowable;
} DocInfo;

typedef enum {
    DOC_OK,
    DOC_ERR_OPEN,
    DOC_ERR_PASSWORD,
    DOC_ERR_EMPTY,
} DocStatus;

typedef struct Doc Doc;

int doc_init(void);
void doc_shutdown(void);
int doc_supported(const char *name);
const char *const *doc_extensions(void);

Doc *doc_open(const char *path, const char *password, DocStatus *status);
void doc_close(Doc *d);

int doc_reflowable(const Doc *d);
void doc_set_style(Doc *d, const DocStyle *style, float page_w, float page_h);
unsigned doc_layout_key(const Doc *d);

int doc_pages(const Doc *d);
const char *doc_path(const Doc *d);
const char *doc_title(const Doc *d);
const char *doc_author(const Doc *d);
const char *doc_format(const Doc *d);

int doc_toc_count(const Doc *d);
const DocTocEntry *doc_toc(const Doc *d, int i);
int doc_chapter_index(const Doc *d, int page);
const char *doc_chapter_title(const Doc *d, int page);
int doc_chapter_end(const Doc *d, int page);

long doc_mark(Doc *d, int page);
int doc_find_mark(Doc *d, long mark);

int doc_render(Doc *d, int page, int box_w, int box_h, int fit_width, int crop, float zoom,
               Bitmap *out, DocView *view);

char *doc_page_text(Doc *d, int page);
int doc_search(Doc *d, int page, const char *needle, DQuad *out, int max);
int doc_select(Doc *d, int page, DPoint a, DPoint b, DQuad *out, int max);
int doc_find_span(Doc *d, int page, const char *head, const char *tail, DPoint *a, DPoint *b);
char *doc_copy(Doc *d, int page, DPoint a, DPoint b);
int doc_snap_word(Doc *d, int page, DPoint p, DPoint *a, DPoint *b);
int doc_snap_range(Doc *d, int page, DPoint *a, DPoint *b);
int doc_hit_text(Doc *d, int page, DPoint p);
char *doc_sentence_at(Doc *d, int page, DPoint a, DPoint b);

int doc_links(Doc *d, int page, DocLink **out);
void doc_links_free(DocLink *links, int n);

int doc_peek(const char *path, int box_w, int box_h, Bitmap *cover, DocInfo *info);
void doc_info_free(DocInfo *info);
void bitmap_free(Bitmap *bm);

#endif
