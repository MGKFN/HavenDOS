#include "renderer.h"
#include "images.h"
#include <string.h>
void hb_render(const hb_layout *l,int x,int y,int w,int h,int scroll,hv_theme t,const hb_dom *d,const hb_forms *f) {
    for(int i=0;i<l->count;++i) {
        const hb_run *r=&l->runs[i];int yy=r->y-scroll;
        if(yy<0 || yy+r->h>h || r->x>=w)continue;
        if(r->image) {
            const hv_image *im=hb_image_at(r->image);
            if(im)hv_draw_scaled(im,x+r->x,y+yy,r->w,r->h);
            continue;
        }
        if(r->control) {
            int node=r->control-1,field=hb_form_index(f,node);
            if(field<0)continue;
            const hb_node *n=&d->nodes[node];
            int submit=!strcmp(n->tag,"button") || !strcmp(n->type,"submit");
            unsigned bg=submit?t.raised:t.field;
            hv_round(x+r->x,y+yy,r->w,r->h,6,f->focus==field?t.accent:t.border);
            hv_round(x+r->x+1,y+yy+1,r->w-2,r->h-2,5,bg);
            const char *s=!strcmp(n->type,"password")?"Password disabled":
                submit?(f->fields[field].value[0]?f->fields[field].value:"Submit"):f->fields[field].value;
            hv_text_max(x+r->x+8,y+yy+5,s,15,0,t.text,bg,r->w-16);
            continue;
        }
        unsigned bg=r->style.has_bg?r->style.bg:t.field;
        if(r->style.has_bg)hv_fill(x+r->x,y+yy,r->w,r->h,bg);
        if(r->style.border_width) {
            hv_fill(x+r->x,y+yy,r->w,1,r->style.border);
            hv_fill(x+r->x,y+yy+r->h-1,r->w,1,r->style.border);
        }
        hv_text_max(x+r->x,y+yy,r->text,r->style.size,r->style.bold,r->style.fg,bg,w-r->x);
        if(r->link)hv_fill(x+r->x,y+yy+r->h-2,r->w,1,r->style.fg);
    }
}
int hb_render_control(const hb_layout *l,int x,int y,int scroll) {
    y+=scroll;
    for(int i=0;i<l->count;++i) {
        const hb_run *r=&l->runs[i];
        if(r->control && x>=r->x && x<r->x+r->w && y>=r->y && y<r->y+r->h)return r->control;
    }
    return 0;
}
int hb_render_link(const hb_layout *l,int x,int y,int scroll) {
    y+=scroll;
    for(int i=0;i<l->count;++i) {
        const hb_run *r=&l->runs[i];
        if(r->link && x>=r->x && x<r->x+r->w && y>=r->y && y<r->y+r->h)return r->link;
    }
    return 0;
}
