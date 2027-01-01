#include "renderer.h"
#include "images.h"
#include "text.h"
#include <string.h>
static void paint(int x,int y,int w,int h,int scroll,int ox,int oy,int vw,int vh,unsigned color) {
    hb_clip c;
    if(hb_clip_rect(x,y,w,h,scroll,vw,vh,&c))hv_fill(ox+c.x,oy+c.y,c.w,c.h,color);
}
static int light(unsigned c) { return (int)(((c>>16&255)*3+(c>>8&255)*6+(c&255))/10); }
/* A page that sets only its text or only its background counts on the other one
   being black on white. Keep the page's colour where it can be read. */
unsigned hb_readable(unsigned fg,unsigned bg) {
    int d=light(fg)-light(bg);
    if(d>=60 || d<=-60)return fg;
    return light(bg)>=128?0x202124:0xe8eaed;
}
void hb_render(const hb_layout *l,int x,int y,int w,int h,int scroll,hv_theme t,const hb_dom *d,const hb_forms *f) {
    for(int i=0;i<l->count;++i) {
        const hb_run *r=&l->runs[i];int yy=r->y-scroll;
        hb_clip clip;
        if(!hb_clip_rect(r->x,r->y,r->w,r->h,scroll,w,h,&clip))continue;
        if(r->box) {
            if(r->style.has_bg)paint(r->x,r->y,r->w,r->h,scroll,x,y,w,h,r->style.bg);
            int b=r->style.border_width;
            if(b>0) {
                if(b>r->w)b=r->w;if(b>r->h)b=r->h;
                paint(r->x,r->y,r->w,b,scroll,x,y,w,h,r->style.border);
                paint(r->x,r->y+r->h-b,r->w,b,scroll,x,y,w,h,r->style.border);
                paint(r->x,r->y,b,r->h,scroll,x,y,w,h,r->style.border);
                paint(r->x+r->w-b,r->y,b,r->h,scroll,x,y,w,h,r->style.border);
            }
            continue;
        }
        /* Text and scaled images have no SDK clipping context. Skip partially
           visible runs so they cannot draw over the browser chrome. */
        if(yy<0 || yy+r->h>h || r->x<0 || r->x+r->w>w)continue;
        if(r->image) {
            const hv_image *im=hb_image_at(r->image);
            if(im)hv_draw_scaled(im,x+r->x,y+yy,r->w,r->h);
            continue;
        }
        if(r->control) {
            int node=r->control-1,field=hb_form_index(f,node);
            if(field<0)continue;
            int kind=hb_form_kind(d,node);
            int submit=kind==HB_FIELD_SUBMIT,secret=!strcmp(d->nodes[node].type,"password");
            unsigned bg=submit?t.raised:t.field;
            hv_round(x+r->x,y+yy,r->w,r->h,6,f->focus==field?t.accent:t.border);
            hv_round(x+r->x+1,y+yy+1,r->w-2,r->h-2,5,bg);
            char mask[256],shown[256];int m=0;
            if(secret) {
                while(f->fields[field].value[m] && m<(int)sizeof mask-1){mask[m]='*';++m;}
                mask[m]=0;
            }
            const char *s=secret && (m || kind==HB_FIELD_PASSWORD)?mask:
                kind==HB_FIELD_DISABLED?(f->fields[field].value[0]?f->fields[field].value:"Disabled"):
                kind==HB_FIELD_CHECK?(f->fields[field].checked?"[x]":"[ ]"):
                kind==HB_FIELD_RADIO?(f->fields[field].checked?"(o)":"( )"):
                submit?(f->fields[field].value[0]?f->fields[field].value:"Submit"):f->fields[field].value;
            if(kind==HB_FIELD_SELECT && hb_form_option_text(d,node,f->fields[field].selected,mask,sizeof mask))s=mask;
            hb_fold_string(s,shown,sizeof shown);
            hv_text_max(x+r->x+8,y+yy+5,shown,15,0,kind==HB_FIELD_DISABLED?t.muted:t.text,bg,r->w-16);
            continue;
        }
        unsigned bg=r->style.has_bg?r->style.bg:t.field,fg=hb_readable(r->style.fg,bg);
        if(r->style.has_bg)hv_fill(x+r->x,y+yy,r->w,r->h,bg);
        if(r->style.border_width) {
            hv_fill(x+r->x,y+yy,r->w,1,r->style.border);
            hv_fill(x+r->x,y+yy+r->h-1,r->w,1,r->style.border);
        }
        hv_text_max(x+r->x,y+yy,r->text,r->style.size,r->style.bold,fg,bg,w-r->x);
        if(r->style.underline)hv_fill(x+r->x,y+yy+r->h-2,r->w,1,fg);
    }
}
int hb_render_label(const hb_layout *l,int x,int y,int scroll) {
    y+=scroll;
    for(int i=0;i<l->count;++i) {
        const hb_run *r=&l->runs[i];
        if(r->label && x>=r->x && x<r->x+r->w && y>=r->y && y<r->y+r->h)return r->label;
    }
    return 0;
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
