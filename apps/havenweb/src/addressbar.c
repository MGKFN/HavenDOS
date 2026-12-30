#include "addressbar.h"
#include <string.h>
void hb_address_set(hb_addressbar *a,const char *s) {
    size_t n=strlen(s);if(n>=sizeof a->text)n=sizeof a->text-1;
    memcpy(a->text,s,n);a->text[n]=0;a->focus=a->selected=0;
}
void hb_address_focus(hb_addressbar *a) { a->focus=1;a->selected=1; }
int hb_address_key(hb_addressbar *a,int key,const char *clip) {
    if(!a->focus)return 0;
    if(key==10 || key==13){a->focus=a->selected=0;return 1;}
    if(key==27){a->focus=a->selected=0;return -1;}
    if(key==1){a->selected=1;return 0;}
    if(key==21 || key==24){a->text[0]=0;a->selected=0;return 0;}
    if(key==8) {
        size_t n=strlen(a->text);
        if(a->selected)a->text[0]=0;else if(n)a->text[n-1]=0;
        a->selected=0;return 0;
    }
    if(key==22 && clip) {
        if(a->selected)a->text[0]=0;
        size_t n=strlen(a->text);
        while(*clip && n+1<sizeof a->text) {
            unsigned char c=(unsigned char)*clip++;
            if(c>=32 && c<127)a->text[n++]=(char)c;
        }
        a->text[n]=0;a->selected=0;return 0;
    }
    if(key>=32 && key<127) {
        if(a->selected)a->text[0]=0;
        size_t n=strlen(a->text);
        if(n+1<sizeof a->text){a->text[n]=(char)key;a->text[n+1]=0;}
        a->selected=0;
    }
    return 0;
}
