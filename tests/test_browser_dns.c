#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "dns.h"
static unsigned char reply[512], query[512];
static uint16_t n,qlen,want,src_port;
static uint32_t src_ip,ticks;
static int adapter=1, mode, calls,sleeps,total,passed;
#define DNS_IP 0x08080808u
uint32_t get_ticks(void){return ticks;}
void sleep_ms(uint32_t ms){sleeps++;ticks+=(ms+9)/10;}
int vfs_exists(const char *p){(void)p;return 0;}
int vfs_read(const char*p,char*b,uint32_t cap){(void)p;(void)b;(void)cap;return -1;}
int net_ready(void){return adapter;}
uint32_t ip_from_str(const char*p){(void)p;return 0;}
void kernel_log(int code,const char *s){(void)code;(void)s;}
void udp_want_port(uint16_t port){want=port;n=0;}
void udp_recv_clear(void){n=0;}
uint16_t udp_recv_len(void){return n;}
uint16_t udp_recv_port(void){return want;}
uint16_t udp_recv_src_port(void){return src_port;}
uint32_t udp_recv_src_ip(void){return src_ip;}
const uint8_t *udp_recv_data(void){return reply;}
void net_poll(void){}
int udp_send(uint32_t ip,uint16_t sport,uint16_t dport,const void *p,uint16_t len){
 (void)ip;(void)sport;(void)dport;calls++;qlen=len;memcpy(query,p,len);n=len;memcpy(reply,query,n);
 reply[2]=0x81;reply[3]=0x83;src_ip=DNS_IP;src_port=53;
 if(mode==1){reply[3]=0x82;} /* SERVFAIL */
 if(mode==2){reply[0]^=1;} /* wrong transaction */
 if(mode==3){src_ip^=1;} /* wrong resolver */
 if(mode==4){reply[3]=0x80;reply[7]=1;const unsigned char a[]={0xc0,0x0c,0,1,0,1,0,0,0,60,0,4,1,2,3,4};memcpy(reply+n,a,sizeof a);n+=sizeof a;}
 if(mode==5){reply[2]|=2;} /* truncated */
 if(mode==6){reply[13]^=1;} /* wrong question */
 return 0;
}
#define CK(x) do{total++;if(x)passed++;else printf("FAIL %d %s\n",__LINE__,#x);}while(0)
int main(void){
 CK(!dns_resolve("fake.invalid") && calls==1 && sleeps==0 && want==0);
 CK(!dns_resolve("fake.invalid") && calls==1);
 ticks+=3100;CK(!dns_resolve("fake.invalid") && calls==2);
 for(int m=1;m<=6;m++) {if(m==4)continue;mode=m;dns_cache_flush();int before=calls;CK(!dns_resolve("fake.invalid")&&calls==before+3&&want==0);}
 mode=4;dns_cache_flush();int before=calls;CK(dns_resolve("example.com")==0x04030201u&&calls==before+1);CK(dns_resolve("example.com")==0x04030201u&&calls==before+1);
 adapter=0;before=calls;CK(!dns_resolve("offline.invalid")&&calls==before);
 printf("%d/%d passed\n",passed,total);return passed!=total;
}
