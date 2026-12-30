#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include "http.h"
static unsigned char data[HTTP_BROWSER_MAX_BODY+4096], out[HTTP_BROWSER_MAX_BODY];
static size_t pos, size;
static int passed,total,logged,fail_tls;
static char sent[4096];static size_t sent_n;
uint32_t get_ticks(void){return 1;}
void sleep_ms(uint32_t n){(void)n;}
void *kmalloc(size_t n){return malloc(n);}
uint32_t dns_resolve(const char *s){(void)s;return 1;}
int tcp_connect(uint32_t ip,uint16_t port){(void)ip;(void)port;return 1;}
int tcp_send(int fd,const void *p,uint16_t n){(void)fd;if(sent_n+n>=sizeof sent)return -1;memcpy(sent+sent_n,p,n);sent_n+=n;sent[sent_n]=0;return n;}
int tcp_recv(int fd,void *p,uint16_t n,uint32_t ms){(void)fd;(void)ms;if(n>size-pos)n=size-pos;if(!n)return 0;memcpy(p,data+pos,n);pos+=n;return n;}
void tcp_close(int fd){(void)fd;}
int tcp_eof(int fd){(void)fd;return pos==size;}
int tlsb_connect(int fd,const char *host){(void)fd;(void)host;return fail_tls?-1:0;}
void tlsb_set_handshake_ms(uint32_t ms){(void)ms;}
void tlsb_close(int fd){(void)fd;}
int tlsb_last_error(void){return 55;}
const char *tlsb_strerror(int e){(void)e;return "fixture certificate failure";}
int tlsb_recv(int fd,void*p,uint32_t len,uint32_t ms){return tcp_recv(fd,p,(uint16_t)len,ms);}
int tlsb_send(int fd,const void*p,uint32_t len){return tcp_send(fd,p,(uint16_t)len);}
int tlsb_eof(int fd){return tcp_eof(fd);}
void itoa(int v,char *p,int base){(void)base;sprintf(p,"%d",v);}
void utoa(uint32_t v,char*p,int base){(void)base;sprintf(p,"%u",v);}
void klog(int level,const char *fmt,...){(void)level;(void)fmt;logged++;}
#define CK(x) do{total++;if(x)passed++;else printf("FAIL %d %s\n",__LINE__,#x);}while(0)
static int len;
static int go(const char *protocol,const char *header,size_t n,uint32_t cap){
 size_t h=strlen(header);memcpy(data,header,h);memset(data+h,'x',n);size=h+n;pos=sent_n=0;len=-1;
 char type[96], location[2048],url[64];sprintf(url,"%s://example.com/",protocol);
 return http_browser_get(url,out,cap,type,sizeof type,location,sizeof location,&len);
}
int main(void){
 const char *large="HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 716800\r\n\r\n";
 CK(go("http",large,700*1024,sizeof out)==200 && len==700*1024);
 CK(strstr(sent,"Accept-Encoding: identity\r\n")!=0);
 CK(go("http",large,700*1024,512*1024)==HTTP_ERR_NOMEM);
 CK(go("http","HTTP/1.1 200 OK\r\n\r\n",sizeof out,sizeof out)==200 && len==sizeof out);
 CK(go("http","HTTP/1.1 200 OK\r\n\r\n",sizeof out+1,sizeof out)==HTTP_ERR_NOMEM);
 CK(go("http","HTTP/1.1 403 Forbidden\r\n\r\n",0,sizeof out)==403);
 fail_tls=1; CK(go("https",large,700*1024,sizeof out)==HTTP_ERR_TLS && logged==1);
 printf("%d/%d passed\n",passed,total);return passed!=total;
}
