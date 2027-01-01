#include "layout.h"
#include "text.h"
#include <string.h>
#include <stdint.h>

typedef struct {
    hb_layout *out;
    const hb_dom *dom;
    hb_css *css;
    hb_measure measure;
    int left,right,x,y,line,line_start,space,align;
} flow;

int hb_clip_rect(int x,int y,int w,int h,int scroll,int vw,int vh,hb_clip *out) {
    if(!out)return 0;
    *out=(hb_clip){0,0,0,0};
    if(w<=0 || h<=0 || vw<=0 || vh<=0)return 0;
    int64_t x0=x,y0=(int64_t)y-scroll,x1=x0+w,y1=y0+h;
    if(x0<0)x0=0;if(y0<0)y0=0;
    if(x1>vw)x1=vw;if(y1>vh)y1=vh;
    if(x1<=x0 || y1<=y0)return 0;
    *out=(hb_clip){(int)x0,(int)y0,(int)(x1-x0),(int)(y1-y0)};return 1;
}
static int eq(const char *a,const char *b){return !strcmp(a,b);}
static int space(char c){return c==' ' || c=='\t' || c=='\r' || c=='\n' || c=='\f';}
static int reserve(flow *f) {
    if(f->out->count>=HB_RUNS){f->out->truncated=1;return -1;}
    int i=f->out->count++;
    memset(&f->out->runs[i],0,sizeof f->out->runs[i]);return i;
}
static void newline(flow *f) {
    if(!f->line)return;
    int spare=f->right-f->x,shift=f->align==1?spare/2:f->align==2?spare:0;
    if(shift>0)for(int i=f->line_start;i<f->out->count;++i)f->out->runs[i].x+=shift;
    f->y+=f->line;f->x=f->left;f->line=0;f->space=0;f->line_start=f->out->count;
}
static int measure(flow *f,const char *s,hb_style st) {
    int w=f->measure(s,st.size,st.bold);
    return w>0?w:1;
}
static int limit(int value,int minimum,int maximum) {
    if(maximum>=0 && value>maximum)value=maximum;
    if(minimum>=0 && value<minimum)value=minimum;
    return value;
}
static void place_word(flow *f,const char *word,hb_style st,int link) {
    char part[96];int len=(int)strlen(word),at=0;
    while(at<len && !f->out->truncated) {
        int n=len-at;
        memcpy(part,word+at,(size_t)n);part[n]=0;
        int w=measure(f,part,st),gap=f->space && f->line?measure(f," ",st):0;
        if(f->line && f->x+gap+w>f->right){newline(f);gap=0;}
        if(n>1 && w>f->right-f->left) {
            int lo=1,hi=n;
            while(lo<hi) {
                int mid=(lo+hi+1)/2;
                char saved=part[mid];part[mid]=0;
                int fits=measure(f,part,st)<=f->right-f->left;
                part[mid]=saved;
                if(fits)lo=mid;else hi=mid-1;
            }
            n=lo;part[n]=0;w=measure(f,part,st);
        }
        if(w>f->right-f->left)w=f->right-f->left;
        int i=reserve(f);if(i<0)return;
        hb_run *r=&f->out->runs[i];
        r->x=f->x+gap;r->y=f->y;r->w=w;r->h=st.line_height>st.size+5?st.line_height:st.size+5;r->style=st;r->link=link;
        if(st.has_paint_bg){r->style.has_bg=1;r->style.bg=st.paint_bg;}
        strcpy(r->text,part);
        f->x+=gap+w;if(r->h>f->line)f->line=r->h;
        f->space=0;at+=n;
        if(at<len)newline(f);
    }
}
/* The SDK font accepts ASCII. Preserve UTF-8 in the DOM and fold each character
   to the nearest ASCII for measurement and painting. */
static void words(flow *f,const char *p,hb_style st,int link) {
    char word[96];int n=0;
    while(*p && !f->out->truncated) {
        unsigned char c=(unsigned char)*p;char shown[HB_FOLD];
        int size=hb_fold(&p,shown);
        if(c<128 && space((char)c)) {
            if(n){word[n]=0;place_word(f,word,st,link);n=0;}
            if(st.white_space) {
                f->space=0;
                if(c=='\n') {
                    if(f->line)newline(f);
                    else {f->y+=st.line_height>st.size+5?st.line_height:st.size+5;f->line_start=f->out->count;}
                } else if(c!='\r') {
                    int spaces=c=='\t'?4:1;
                    while(spaces--)place_word(f," ",st,link);
                }
            } else f->space=1;
            continue;
        }
        if(n+size>=(int)sizeof word){word[n]=0;place_word(f,word,st,link);n=0;}
        memcpy(word+n,shown,(size_t)size);n+=size;
    }
    if(n){word[n]=0;place_word(f,word,st,link);}
}
static void replaced(flow *f,const hb_node *node,int index,hb_style st,int link,int control) {
    int available=f->right-f->left;
    int box=control && (eq(node->type,"checkbox") || eq(node->type,"radio"));
    int w=box?38:control?180:node->image_w,h=control?30:node->image_h;
    if(!control && (!node->image || w<=0 || h<=0)){
        words(f,node->alt?f->dom->text+node->alt:"[Image]",st,link);return;
    }
    int explicit_w=!control && node->attr_width>0,explicit_h=!control && node->attr_height>0;
    if(explicit_w)w=node->attr_width;
    if(explicit_h)h=node->attr_height;
    if(st.width>=0)explicit_w=1;
    if(st.height>=0)explicit_h=1;
    if(st.width>=0)w=st.width_percent?available*st.width/100:st.width;
    if(st.height>=0)h=st.height;
    if(!control && explicit_w && !explicit_h && node->image_w>0)h=w*node->image_h/node->image_w;
    if(!control && explicit_h && !explicit_w && node->image_h>0)w=h*node->image_w/node->image_h;
    w=limit(w,st.min_width,st.max_width);h=limit(h,st.min_height,st.max_height);
    if(w>available && w>0){h=h*available/w;w=available;}
    if(h>300 && h>0){w=w*300/h;h=300;}
    if(w<=0 || h<=0)return;
    if(f->line && f->x+w>f->right)newline(f);
    int i=reserve(f);if(i<0)return;
    hb_run *r=&f->out->runs[i];r->x=f->x;r->y=f->y;r->w=w;r->h=h;r->style=st;r->link=link;
    if(control)r->control=index+1;else r->image=node->image;
    f->x+=w;if(h>f->line)f->line=h;f->space=0;
}
static void marker(flow *f,int ordinal,hb_style st,int link) {
    char buf[20],digits[12];int n=0,k=0;
    if(ordinal>0) {
        do{digits[n++]=(char)('0'+ordinal%10);ordinal/=10;}while(ordinal && n<(int)sizeof digits);
        while(n)buf[k++]=digits[--n];
        buf[k++]='.';buf[k++]=' ';
    } else {buf[k++]='*';buf[k++]=' ';}
    buf[k]=0;words(f,buf,st,link);
}
static void node_layout(flow *f,int index,hb_style parent,int link,int depth,int ordinal) {
    if(depth>=128 || f->out->truncated)return;
    const hb_node *n=&f->dom->nodes[index];
    hb_style st=hb_css_style(f->css,n,parent);
    if(st.display==HB_NONE)return;
    int block=st.display==HB_BLOCK;
    int left=f->left,right=f->right,align=f->align,box=-1,top=0,content_y=0;
    if(block) {
        newline(f);f->y+=st.margin[HB_TOP];
        int x0=left+st.margin[HB_LEFT],x1=right-st.margin[HB_RIGHT];
        if(x1<=x0)return;
        int extra=st.padding[HB_LEFT]+st.padding[HB_RIGHT]+2*st.border_width;
        int w=st.width>=0?(st.width_percent?(x1-x0)*st.width/100:st.width):x1-x0-extra;
        if(w<0)w=0;
        w=limit(w,st.min_width,st.max_width);
        if(w+extra<x1-x0)x1=x0+w+extra;
        if(x1<=x0)return;
        top=f->y;
        if(st.has_bg || st.border_width) {
            box=reserve(f);
            if(box<0)return;
            hb_run *r=&f->out->runs[box];r->box=1;r->x=x0;r->y=top;r->w=x1-x0;r->style=st;
        }
        f->left=x0+st.padding[HB_LEFT]+st.border_width;
        f->right=x1-st.padding[HB_RIGHT]-st.border_width;
        if(f->left>x1)f->left=x1;
        if(f->right<f->left)f->right=f->left;
        f->y+=st.padding[HB_TOP]+st.border_width;content_y=f->y;
        f->x=f->left;f->align=st.align;f->space=0;f->line_start=f->out->count;
    }
    /* the parser drops the spaces between blocks; a page may have set them in a line */
    int in_line=!block && (eq(n->tag,"li") || eq(n->tag,"div"));
    if(in_line)f->space=1;
    if(n->id[0])f->out->anchor_y[index]=f->y;
    if(eq(n->tag,"a") && n->href)link=n->href;
    if(f->right<=f->left) {
        /* Padding and borders can consume the entire available content width. */
    } else if(eq(n->tag,"br")) {
        if(f->line)newline(f);else {f->y+=st.size+5;f->line_start=f->out->count;}
    } else if(eq(n->tag,"hr")) {
        if(!f->line) {
            int i=reserve(f);
            if(i>=0){hb_run *r=&f->out->runs[i];r->box=1;r->x=f->left;r->y=f->y;r->w=f->right-f->left;r->h=1;r->style.has_bg=1;r->style.bg=0x808080;}
            ++f->y;f->line_start=f->out->count;
        }
    } else if(eq(n->tag,"#text") && n->text)words(f,f->dom->text+n->text,st,link);
    else if(eq(n->tag,"img"))replaced(f,n,index,st,link,0);
    else if((eq(n->tag,"input") && !eq(n->type,"hidden")) || eq(n->tag,"button") ||
            eq(n->tag,"textarea") || eq(n->tag,"select"))replaced(f,n,index,st,link,1);
    else {
        int label_start=f->out->count;
        if(eq(n->tag,"li") && !st.no_marker)marker(f,ordinal,st,link);
        int item=0,cells=0;
        if(block && eq(n->tag,"tr"))for(int c=n->first;c>=0;c=f->dom->nodes[c].next)
            if(eq(f->dom->nodes[c].tag,"td") || eq(f->dom->nodes[c].tag,"th"))++cells;
        if(cells) {
            newline(f);
            int row_y=f->y,row_end=row_y,row_left=f->left,row_right=f->right,cell=0;
            for(int c=n->first;c>=0 && !f->out->truncated;c=f->dom->nodes[c].next) {
                const char *tag=f->dom->nodes[c].tag;
                if(!eq(tag,"td") && !eq(tag,"th"))continue;
                f->left=row_left+(row_right-row_left)*cell/cells;
                f->right=row_left+(row_right-row_left)*(cell+1)/cells;
                f->x=f->left;f->y=row_y;f->space=0;f->line_start=f->out->count;
                node_layout(f,c,st,link,depth+1,0);newline(f);
                if(f->y>row_end)row_end=f->y;
                ++cell;
            }
            f->left=row_left;f->right=row_right;f->x=row_left;f->y=row_end;f->space=0;f->line_start=f->out->count;
        } else for(int c=n->first;c>=0 && !f->out->truncated;c=f->dom->nodes[c].next) {
            int number=0;
            if(eq(f->dom->nodes[c].tag,"li") && eq(n->tag,"ol"))number=++item;
            node_layout(f,c,st,link,depth+1,number);
        }
        if(eq(n->tag,"label"))
            for(int i=label_start;i<f->out->count;++i)f->out->runs[i].label=index+1;
    }
    if(in_line)f->space=1;
    if(block) {
        newline(f);
        int height=st.height>=0?st.height:f->y-content_y;
        f->y=content_y+limit(height,st.min_height,st.max_height);
        f->y+=st.padding[HB_BOTTOM]+st.border_width;
        if(box>=0)f->out->runs[box].h=f->y-top;
        f->y+=st.margin[HB_BOTTOM];
        f->left=left;f->right=right;f->x=left;f->align=align;f->space=0;f->line_start=f->out->count;
    }
}
void hb_layout_page(hb_layout *out,const hb_dom *d,hb_css *css,int width,unsigned fg,hb_measure measure_fn) {
    out->count=out->height=out->truncated=0;
    for(int i=0;i<HB_NODES;++i)out->anchor_y[i]=-1;
    if(width<32 || !measure_fn || !d || !css || !d->count)return;
    css->work=css->exhausted=0;
    flow f={out,d,css,measure_fn,0,width,0,0,0,0,0,0};
    hb_style root;memset(&root,0,sizeof root);root.fg=fg;root.size=16;
    node_layout(&f,0,root,0,0,0);newline(&f);out->height=f.y;
}
