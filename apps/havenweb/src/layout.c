#include "layout.h"
#include <string.h>
typedef struct {
    hb_layout *out; hb_measure measure;
    int width,x,y,line,line_start,space,align;
} flow;
typedef struct { int node, child, block, link; hb_style style; } frame;
static int eq(const char *a,const char *b){return !strcmp(a,b);}
static int block(const char *t) {
    static const char *const names[]={"document","html","body","div","p","section","article","header","footer","nav","main","ul","ol","li","table","tr","td","th","h1","h2","h3","h4","h5","h6","pre","form","blockquote"};
    for(unsigned i=0;i<sizeof names/sizeof names[0];++i)if(eq(t,names[i]))return 1;
    return 0;
}
static void newline(flow *f) {
    if(f->x==0)return;
    int spare=f->width-f->x, shift=f->align==1?spare/2:f->align==2?spare:0;
    if(shift>0) for(int i=f->line_start;i<f->out->count;++i) f->out->runs[i].x+=shift;
    f->y+=f->line; f->x=0; f->line=0; f->space=0; f->line_start=f->out->count;
}
static void words(flow *f,const char *p,hb_style st,int link) {
    while(*p && !f->out->truncated) {
        if(*p==' ' || *p=='\n' || *p=='\r' || *p=='\t' || *p=='\f'){ f->space=1; ++p; continue; }
        char word[96]; int n=0;
        while(*p && *p!=' ' && *p!='\n' && *p!='\r' && *p!='\t' && *p!='\f' && n<95)word[n++]=*p++;
        word[n]=0;
        int w=f->measure(word,st.size,st.bold), gap=f->space && f->x ? f->measure(" ",st.size,st.bold):0;
        if(f->x && f->x+gap+w>f->width){newline(f);gap=0;}
        if(w>f->width) w=f->width;
        if(f->out->count>=HB_RUNS){f->out->truncated=1;return;}
        hb_run *r=&f->out->runs[f->out->count++];
        r->x=f->x+gap;r->y=f->y;r->w=w;r->h=st.size+5;r->style=st;r->link=link;r->image=0;r->control=0;
        strcpy(r->text,word);
        f->x+=gap+w;if(r->h>f->line)f->line=r->h;f->space=0;f->align=st.align;
    }
}
static void control_run(flow *f,int node,hb_style st) {
    int w=f->width<180?f->width:180,h=30;
    if(f->x && f->x+w>f->width)newline(f);
    if(f->out->count>=HB_RUNS){f->out->truncated=1;return;}
    hb_run *r=&f->out->runs[f->out->count++];
    memset(r,0,sizeof *r);r->x=f->x;r->y=f->y;r->w=w;r->h=h;r->control=node+1;r->style=st;
    f->x+=w;f->space=1;if(f->line<h+4)f->line=h+4;
}
static void image_run(flow *f,const hb_node *n,hb_style st,int link) {
    if(!n->image || n->image_w<=0 || n->image_h<=0){words(f,"[Image] ",st,link);return;}
    newline(f);
    if(f->out->count>=HB_RUNS){f->out->truncated=1;return;}
    int w=n->image_w,h=n->image_h,limit=f->width<480?f->width:480;
    if(w>limit){h=h*limit/w;w=limit;}
    if(h>300){w=w*300/h;h=300;}
    hb_run *r=&f->out->runs[f->out->count++];
    memset(r,0,sizeof *r);r->x=0;r->y=f->y;r->w=w;r->h=h;r->image=n->image;r->link=link;r->style=st;
    f->y+=h+8;f->line_start=f->out->count;
}
void hb_layout_page(hb_layout *out,const hb_dom *d,const hb_css *css,int width,unsigned fg,hb_measure measure) {
    out->count=out->height=out->truncated=0;
    if(width<32 || !measure || !d->count)return;
    flow f={out,measure,width,0,0,0,0,0,0};
    frame stack[128]; int depth=1;
    hb_style root; memset(&root,0,sizeof root);root.fg=fg;root.size=16;
    stack[0]=(frame){0,-2,0,-1,root};
    while(depth && !out->truncated) {
        frame *a=&stack[depth-1]; const hb_node *n=&d->nodes[a->node];
        if(a->child==-2) {
            a->style=hb_css_style(css,n,a->style);
            if(a->style.hidden){--depth;continue;}
            a->block=block(n->tag);
            if(a->block){newline(&f); f.y+=a->style.margin+a->style.padding;}
            if(eq(n->tag,"a") && n->href) a->link=n->href;
            if(eq(n->tag,"br")) { if(f.x)newline(&f);else f.y+=a->style.size+5; }
            if(eq(n->tag,"hr")) {newline(&f);f.y+=10;}
            if(eq(n->tag,"li"))words(&f,"* ",a->style,a->link);
            if(eq(n->tag,"#text") && n->text)words(&f,d->text+n->text,a->style,a->link);
            if(eq(n->tag,"img"))image_run(&f,n,a->style,a->link);
            if((eq(n->tag,"input") && !eq(n->type,"hidden")) || eq(n->tag,"button"))
                control_run(&f,a->node,a->style);
            a->child=n->first;
            if(eq(n->tag,"button"))a->child=-1;
        } else if(a->child>=0) {
            int i=a->child; a->child=d->nodes[i].next;
            if(depth>=128){out->truncated=1;break;}
            hb_style inherited=a->style;
            stack[depth++]=(frame){i,-2,0,a->link,inherited};
        } else {
            if(a->block){newline(&f);f.y+=a->style.margin+a->style.padding;}
            --depth;
        }
    }
    newline(&f);out->height=f.y;
}
