#ifndef HB_DOM_H
#define HB_DOM_H
#define HB_NODES 8192
#define HB_TEXT (512 * 1024)
#define HB_LINK 512
enum { HB_CHECKED=1, HB_SELECTED=2, HB_DISABLED=4, HB_STYLESHEET=8, HB_HIDDEN=16 };
typedef struct {
    int parent, first, last, next, text, href, image, image_w, image_h, name, value;
    int attr_width, attr_height, alt;
    unsigned flags;
    char tag[16], id[32], cls[64], style[160], type[16], method[8];
} hb_node;
typedef struct {
    hb_node nodes[HB_NODES];
    char text[HB_TEXT];
    int count, used, truncated;
} hb_dom;
void hb_dom_init(hb_dom *d);
int hb_dom_add(hb_dom *d, int parent, const char *tag);
int hb_dom_string(hb_dom *d, const char *s, int len);
/* Concatenate descendant text in document order. Always terminate when cap > 0. */
int hb_dom_text_content(const hb_dom *d, int node, char *out, int cap);
#endif
