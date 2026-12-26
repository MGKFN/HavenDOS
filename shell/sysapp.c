/* ================================================================
   shell/sysapp.c  --  the System app.  v0.9.5.

   It replaces four apps that had grown up separately and showed
   nearly the same thing four ways -- Kyan: "the system dashboards
   monitor and plus version are all almost same make it universal":

     Dashboard       (desktop.c, and a second copy in shell.c behind
                      `dashboard`/`htop`)  clock, memory, a stress test
     System Monitor  (desktop.c)          memory and uptime, refreshing
     System Info     (desktop.c)          version, memory, disk
     Info+           (packages.c)         the same, with a border
     plus `sysinfo`, which printed it once more as text, still
     announcing an "80x25 VGA Text Mode" on framebuffer machines.

   All of them were drawn on fixed 80x25 coordinates, and between them
   they still said "Multitasking: planned v0.8.x".

   This is one app with five tabs, laid out for the console it runs
   in (it is registered `fits`, so on a big panel it gets the whole
   panel), refreshing itself once a second. Every value is read from
   the subsystem that owns it at the moment it is drawn; where there
   is nothing to show, it says so instead of naming hardware.

   Opened from the desktop (System), from the shell (`system`, and the
   old names `dashboard`, `htop`, `sysinfo`, `sysinfo-plus`, `sysmon`),
   or straight onto a tab: `system network`.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "vga.h"
#include "version.h"
#include "keys.h"
#include "chrome.h"
#include "theme.h"
#include "pci.h"
#include "usb.h"
#include "blkdev.h"
#include "netdev.h"
#include "task.h"      /* v0.9.6: the Tasks line */
#include "net.h"
#include "netstat.h"
#include "rtc.h"

extern int      keyboard_getchar(void);
extern void     sleep_ms(uint32_t);
extern uint32_t get_ticks(void);
extern uint32_t boot_ms(void);
extern uint32_t pmm_total_blocks(void);
extern uint32_t pmm_free_blocks(void);
extern void     heap_stats(uint32_t *free_bytes, uint32_t *used_bytes);
extern uint32_t heap_pool_bytes(void);
extern int      vga_fb_active(void);
extern uint32_t vga_fb_width(void);
extern uint32_t vga_fb_height(void);
extern int      vfs_using_disk(void);
extern int      vfs_using_fat16(void);
extern int      vfs_using_fat32(void);
extern int      boot_is_live(void);
extern uint32_t fat32_total_clusters(void);
extern uint32_t fat32_cluster_bytes(void);
extern uint32_t fat32_free_clusters(void);
extern int      fat32_sys_begin(void);
extern void     fat32_sys_end(void);
extern uint32_t fat16_total_clusters(void);
extern uint32_t fat16_cluster_bytes(void);
extern uint32_t fat16_free_clusters(void);
extern int      applib_count(void);
extern const char *current_username(void);
extern int      current_user_admin(void);
extern const char *cfg_hostname(void);
extern int      i2c_hid_count(void);
extern const char *pci_describe(const pci_dev_t *d);

/* ── text helpers: no snprintf in this kernel ─────────────────────── */
typedef struct { char b[160]; int n; } sb_t;
static void sb_init(sb_t *s){ s->n=0; s->b[0]=0; }
static void sb_s(sb_t *s, const char *t){ while(t&&*t&&s->n<(int)sizeof s->b-1) s->b[s->n++]=*t++; s->b[s->n]=0; }
static void sb_u(sb_t *s, uint32_t v){
    char t[12]; int k=0;
    do{ t[k++]=(char)('0'+v%10); v/=10; }while(v&&k<11);
    while(k--&&s->n<(int)sizeof s->b-1) s->b[s->n++]=t[k];
    s->b[s->n]=0;
}
static void sb_2(sb_t *s, uint32_t v){ if(v<10) sb_s(s,"0"); sb_u(s,v); }
static void sb_hex(sb_t *s, uint32_t v, int digits){
    static const char hx[]="0123456789abcdef";
    for(int i=digits-1;i>=0;i--){ if(s->n<(int)sizeof s->b-1) s->b[s->n++]=hx[(v>>(i*4))&15]; }
    s->b[s->n]=0;
}
static void sb_ip(sb_t *s, uint32_t ip){
    sb_u(s, ip&0xFF); sb_s(s,"."); sb_u(s,(ip>>8)&0xFF); sb_s(s,".");
    sb_u(s,(ip>>16)&0xFF); sb_s(s,"."); sb_u(s,(ip>>24)&0xFF);
}
/* KB as "512 KB", "12.5 MB", "7.4 GB" -- 32-bit arithmetic only. */
static void sb_kb(sb_t *s, uint32_t kb){
    if(kb < 1024){ sb_u(s,kb); sb_s(s," KB"); return; }
    uint32_t mb=kb/1024;
    if(mb < 1024){
        sb_u(s,mb);
        if(mb<100){ sb_s(s,"."); sb_u(s,((kb%1024)*10)/1024); }
        sb_s(s," MB"); return;
    }
    sb_u(s,mb/1024); sb_s(s,"."); sb_u(s,((mb%1024)*10)/1024); sb_s(s," GB");
}

/* ── the screen ───────────────────────────────────────────────────── */
static int W, H, Y;                 /* grid, and the next body row  */
static int COLX;                    /* where values start           */

/* v0.9.19: in a pixel window the tabs below still "draw", but every
   line is kept in a list and painted by render_px() */
enum { SX_HEAD, SX_KV, SX_TEXT, SX_BAR };
typedef struct { uint8_t kind, col; int16_t x, y; char k[96]; char v[112]; uint32_t used, total; } sx_t;
#define SX_MAX 96
static sx_t g_sx[SX_MAX]; static int g_nsx, g_px;
static void sx_add(int kind, int x, int y, const char *k, const char *v, vga_color_t c){
    if(g_nsx >= SX_MAX) return;
    sx_t *e = &g_sx[g_nsx++]; memset(e, 0, sizeof *e);
    e->kind = (uint8_t)kind; e->x = (int16_t)x; e->y = (int16_t)y; e->col = (uint8_t)c;
    if(k) strncpy(e->k, k, sizeof e->k - 1);
    if(v) strncpy(e->v, v, sizeof e->v - 1);
}
static void put(int x, int y, const char *s, vga_color_t fg){
    if(g_px){
        /* a value put beside a label on the same row: one key-value row */
        if(x > 2 && g_nsx && g_sx[g_nsx-1].y == y && g_sx[g_nsx-1].kind == SX_TEXT){
            sx_t *e = &g_sx[g_nsx-1]; e->kind = SX_KV; strncpy(e->v, s, sizeof e->v - 1); e->col = (uint8_t)fg; return; }
        sx_add(SX_TEXT, x, y, s, 0, fg); return;
    }
    if(y<0||y>=H) return;
    for(;*s && x<W-1; s++, x++) vga_putchar_at(*s,x,y,fg,VGA_BLACK);
}
static void row_kv(const char *k, const char *v, vga_color_t vc){
    if(g_px){ sx_add(SX_KV, 2, Y, k, v, vc); Y++; return; }
    if(Y>=H-1) return;
    put(2,Y,k,VGA_DARK_GREY);
    put(COLX,Y,v,vc);
    Y++;
}
static void heading(const char *h){
    if(g_px){ sx_add(SX_HEAD, 2, Y, h, 0, VGA_WHITE); Y += 2; return; }
    if(Y>=H-1) return;
    if(Y>3) Y++;
    put(2,Y,h,ui_theme()->accent);
    Y++;
}
/* a*mul/total without a 64-bit divide (the kernel does not link libgcc).
   mul is at most 1000 and a <= total, so shrinking both until total fits
   in 22 bits keeps a*mul inside 32. */
static uint32_t scale(uint32_t a, uint32_t mul, uint32_t total){
    while(total > 0x003FFFFFu){ a >>= 1; total >>= 1; }
    if(a > total) a = total;
    return total ? (a*mul)/total : 0;
}

/* A bar `w` wide, `used` of `total` filled, then the label after it. */
static void bar(int x, int y, int w, uint32_t used, uint32_t total, const char *label){
    if(g_px){
        if(g_nsx && g_sx[g_nsx-1].y == y && g_sx[g_nsx-1].kind == SX_TEXT) g_nsx--;   /* its label */
        const char *k = (g_nsx < SX_MAX && g_sx[g_nsx].y == y) ? g_sx[g_nsx].k : "";
        char kk[40]; strncpy(kk, k, 39); kk[39] = 0;
        sx_add(SX_BAR, x, y, kk, label, VGA_WHITE);
        if(g_nsx){ g_sx[g_nsx-1].used = used; g_sx[g_nsx-1].total = total; }
        return;
    }
    if(y>=H-1) return;
    if(w<8) w=8;
    int fill = (int)scale(used,(uint32_t)w,total);
    if(fill>w) fill=w;
    uint32_t pct = scale(used,100u,total);
    vga_color_t c = pct>=90 ? VGA_LIGHT_RED : pct>=70 ? VGA_YELLOW : VGA_LIGHT_GREEN;
    vga_putchar_at('[',x,y,VGA_DARK_GREY,VGA_BLACK);
    for(int i=0;i<w;i++) vga_putchar_at(i<fill?'#':'.',x+1+i,y,i<fill?c:VGA_DARK_GREY,VGA_BLACK);
    vga_putchar_at(']',x+1+w,y,VGA_DARK_GREY,VGA_BLACK);
    put(x+w+3,y,label,VGA_WHITE);
}

/* ── the values ───────────────────────────────────────────────────── */
static void cpu_name(char *out, int max){
    uint32_t a,b,c,d; int n=0; out[0]=0;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x80000000u));
    if(a>=0x80000004u){
        for(uint32_t leaf=0x80000002u; leaf<=0x80000004u; leaf++){
            __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(leaf));
            uint32_t r[4]={a,b,c,d};
            for(int i=0;i<4;i++) for(int k=0;k<4;k++){
                char ch=(char)((r[i]>>(8*k))&0xFF);
                if(ch && n<max-1) out[n++]=ch;
            }
        }
        out[n]=0;
        int s=0; while(out[s]==' ') s++;
        if(s){ int k=0; while(out[s]) out[k++]=out[s++]; out[k]=0; }
        if(out[0]) return;
    }
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0u));
    uint32_t v[3]={b,d,c}; n=0;
    for(int i=0;i<3;i++) for(int k=0;k<4;k++){
        char ch=(char)((v[i]>>(8*k))&0xFF); if(ch&&n<max-1) out[n++]=ch;
    }
    out[n]=0;
}

/* The system volume's size and free space in KB. free_kb is 0xFFFFFFFF
   when FAT32's FSInfo does not say (counting would walk the whole FAT).
   Returns the filesystem's name, or 0 with no disk mounted. */
const char *sys_volume_space(uint32_t *total_kb, uint32_t *free_kb){
    *total_kb=0; *free_kb=0xFFFFFFFFu;
    if(boot_is_live() || !vfs_using_disk()) return 0;
    uint32_t tc=0, fc=0, cb=0; const char *nm;
    if(vfs_using_fat32()){
        if(!fat32_sys_begin()) return "FAT32";
        tc=fat32_total_clusters(); fc=fat32_free_clusters(); cb=fat32_cluster_bytes();
        fat32_sys_end();
        nm="FAT32";
    } else if(vfs_using_fat16()){
        tc=fat16_total_clusters(); fc=fat16_free_clusters(); cb=fat16_cluster_bytes();
        nm="FAT16";
    } else return "FAT12";
    if(!cb) return nm;
    uint32_t kpc = cb/1024;                       /* KB per cluster */
    *total_kb = kpc ? tc*kpc : tc/2;
    if(fc!=0xFFFFFFFFu) *free_kb = kpc ? fc*kpc : fc/2;
    return nm;
}

static void uptime_str(sb_t *s){
    uint32_t t=boot_ms()/1000u;
    if(t>=86400u){ sb_u(s,t/86400u); sb_s(s,"d "); t%=86400u; }
    if(t>=3600u){ sb_u(s,t/3600u); sb_s(s,"h "); t%=3600u; }
    sb_u(s,t/60u); sb_s(s,"m "); sb_2(s,t%60u); sb_s(s,"s");
}

/* ── the tabs ─────────────────────────────────────────────────────── */
enum { T_OVERVIEW, T_MEMORY, T_STORAGE, T_NETWORK, T_DEVICES, T_TASKS, T_N };
static const char *tab_names[T_N] = { "Overview","Memory","Storage","Network","Devices","Tasks" };
static int dev_scroll;

static void tab_overview(void){
    sb_t s; char cpu[64];
    COLX=14;
    if(!g_px){
    { extern const char *ver_display(void); put(2,Y,ver_display(),VGA_WHITE); }   /* v0.9.7 */
    if(W>=70) put(W-1-(int)strlen(HAVENDOS_VENDOR),Y,HAVENDOS_VENDOR,VGA_DARK_GREY);
    Y+=2;
    }

    sb_init(&s); uptime_str(&s); row_kv("Uptime",s.b,VGA_WHITE);
    {
        uint8_t h,m,sec,d,mo; uint16_t yr;
        rtc_get_time(&h,&m,&sec); rtc_get_date(&d,&mo,&yr);
        sb_init(&s); sb_u(&s,yr); sb_s(&s,"-"); sb_2(&s,mo); sb_s(&s,"-"); sb_2(&s,d);
        sb_s(&s,"  "); sb_2(&s,h); sb_s(&s,":"); sb_2(&s,m); sb_s(&s,":"); sb_2(&s,sec);
        row_kv("Clock",s.b,VGA_WHITE);
    }
    cpu_name(cpu,sizeof cpu); row_kv("CPU",cpu,VGA_WHITE);
    {
        uint32_t t=pmm_total_blocks(), f=pmm_free_blocks();
        sb_init(&s); sb_kb(&s,(t-f)*4u); sb_s(&s," of "); sb_kb(&s,t*4u); sb_s(&s," used");
        put(2,Y,"Memory",VGA_DARK_GREY);
        bar(COLX,Y,W>=100?30:16,t-f,t,s.b); Y++;
    }
    {
        uint32_t tk,fk; const char *fs=sys_volume_space(&tk,&fk);
        put(2,Y,"Storage",VGA_DARK_GREY);
        if(!fs){ put(COLX,Y,boot_is_live()?"live session -- running from RAM, no disk written":"no system volume",VGA_LIGHT_GREY); }
        else if(fk==0xFFFFFFFFu || !tk){
            sb_init(&s); sb_s(&s,fs); sb_s(&s,", "); sb_kb(&s,tk); sb_s(&s,"  (free space not recorded)");
            put(COLX,Y,s.b,VGA_WHITE);
        } else {
            sb_init(&s); sb_kb(&s,tk-fk); sb_s(&s," of "); sb_kb(&s,tk); sb_s(&s," used, "); sb_s(&s,fs);
            bar(COLX,Y,W>=100?30:16,tk-fk,tk,s.b);
        }
        Y++;
    }
    {
        sb_init(&s);
        if(vga_fb_active()){ sb_u(&s,vga_fb_width()); sb_s(&s,"x"); sb_u(&s,vga_fb_height()); sb_s(&s," framebuffer, "); }
        else sb_s(&s,"VGA text, ");
        sb_s(&s,"console "); sb_u(&s,(uint32_t)vga_phys_cols()); sb_s(&s,"x"); sb_u(&s,(uint32_t)vga_phys_rows());
        row_kv("Display",s.b,VGA_WHITE);
    }
    {
        sb_init(&s);
        if(netdev_count()<=0) sb_s(&s,"no network adapter");
        else{
            sb_s(&s,netdev_bus_name(netdev_active()));
            if(!netdev_link_up(netdev_active())) sb_s(&s,", link down");
            sb_s(&s,", "); sb_ip(&s,net_get_ip());
            int src=net_config_source();
            sb_s(&s, src==NET_CFG_DHCP?" from DHCP":src==NET_CFG_MANUAL?" set by hand":" (fallback -- does not route)");
        }
        row_kv("Network",s.b,VGA_WHITE);
    }
    sb_init(&s); sb_s(&s,current_username()); sb_s(&s,current_user_admin()?" (administrator)":" (standard user)");
    sb_s(&s," on "); sb_s(&s,cfg_hostname());
    row_kv("User",s.b,VGA_WHITE);
    row_kv("Theme",ui_theme_name(ui_current_theme()),VGA_WHITE);
    sb_init(&s); sb_u(&s,(uint32_t)applib_count()); sb_s(&s," installed");
    row_kv("Apps",s.b,VGA_WHITE);
    sb_init(&s);
    if(boot_is_live()) sb_s(&s,"live session from the ISO -- nothing here is kept");
    else{
        int b=blk_boot_dev();
        sb_s(&s,"installed");
        if(b>=0){ sb_s(&s,", "); sb_s(&s,blk_bus_name(b)); sb_s(&s," disk "); sb_u(&s,(uint32_t)b); }
    }
    row_kv("Running",s.b,VGA_WHITE);
    /* v0.9.6: the line that used to say "one app at a time". */
    sb_init(&s);
    if(!task_ready()) sb_s(&s,"off -- one app at a time (safe mode or `notasks`)");
    else {
        int n=task_count(), run=0;
        for(int t=1;t<TASK_MAX;t++) if(task_running_behind(t)) run++;
        sb_u(&s,(uint32_t)n); sb_s(&s," open");
        if(run){ sb_s(&s,", "); sb_u(&s,(uint32_t)run); sb_s(&s," running behind"); }
        sb_s(&s," -- Alt+Tab switches, `ps` lists");
    }
    row_kv("Tasks",s.b,VGA_WHITE);
}

static void tab_memory(void){
    sb_t s; COLX=20;
    uint32_t t=pmm_total_blocks(), f=pmm_free_blocks();
    heading("Physical memory");
    sb_init(&s); sb_kb(&s,(t-f)*4u); sb_s(&s," used of "); sb_kb(&s,t*4u);
    bar(4,Y,W>=100?50:30,t-f,t,s.b); Y++;
    sb_init(&s); sb_kb(&s,f*4u); row_kv("Free",s.b,VGA_WHITE);
    sb_init(&s); sb_u(&s,t); sb_s(&s," pages of 4 KB, "); sb_u(&s,t-f); sb_s(&s," in use");
    row_kv("Pages",s.b,VGA_WHITE);

    uint32_t hf=0, hu=0; heap_stats(&hf,&hu);
    heading("Kernel heap");
    sb_init(&s); sb_kb(&s,hu/1024u); sb_s(&s," used of "); sb_kb(&s,heap_pool_bytes()/1024u);
    bar(4,Y,W>=100?50:30,hu,heap_pool_bytes(),s.b); Y++;
    sb_init(&s); sb_kb(&s,hf/1024u); row_kv("Free",s.b,VGA_WHITE);

    heading("What uses it");
    row_kv("Kernel","code, data and the boot stack, below 4 MB",VGA_LIGHT_GREY);
    row_kv("Console","a shadow buffer of up to 240x135 cells",VGA_LIGHT_GREY);
    row_kv("Buffers","disk, USB and network buffers, taken as needed",VGA_LIGHT_GREY);
}

static void tab_storage(void){
    sb_t s; COLX=20;
    uint32_t tk,fk; const char *fs=sys_volume_space(&tk,&fk);
    heading("System volume");
    if(!fs){
        row_kv("Volume",boot_is_live()?"none: a live session runs from RAM":"none mounted",VGA_LIGHT_GREY);
    } else {
        row_kv("Filesystem",fs,VGA_WHITE);
        sb_init(&s); sb_kb(&s,tk); row_kv("Size",s.b,VGA_WHITE);
        if(fk!=0xFFFFFFFFu && tk){
            sb_init(&s); sb_kb(&s,tk-fk); sb_s(&s," used, "); sb_kb(&s,fk); sb_s(&s," free");
            put(2,Y,"Used",VGA_DARK_GREY); bar(COLX,Y,W>=100?40:24,tk-fk,tk,s.b); Y++;
        } else row_kv("Free","not recorded by the volume (FSInfo)",VGA_LIGHT_GREY);
    }

    heading("Disks");
    int n=blk_count(), boot=blk_boot_dev();
    if(n<=0){ row_kv("","no disks found",VGA_LIGHT_GREY); return; }
    for(int i=0;i<n && Y<H-1;i++){
        sb_init(&s); sb_s(&s,"disk "); sb_u(&s,(uint32_t)i);
        put(2,Y,s.b,VGA_DARK_GREY);
        sb_init(&s); sb_s(&s,blk_bus_name(i)); sb_s(&s,"  ");
        sb_kb(&s,(uint32_t)(blk_sectors(i)>>1) );
        if(blk_removable(i)) sb_s(&s,"  removable");
        if(blk_readonly(i))  sb_s(&s,"  read-only");
        if(i==boot && !boot_is_live()) sb_s(&s,"  <- HavenDOS runs from this one");   /* v0.9.19.1: a live ISO runs from RAM, not this disk */
        put(COLX,Y,s.b,i==boot && !boot_is_live()?VGA_LIGHT_GREEN:VGA_WHITE);
        Y++;
    }
}

static void tab_network(void){
    sb_t s; COLX=20;
    heading("Adapters");
    int n=netdev_count();
    if(n<=0) row_kv("","no network adapter found -- `lspci` and `usb eth` say what is there",VGA_LIGHT_GREY);
    for(int i=0;i<n && Y<H-1;i++){
        uint8_t mac[6]; netdev_mac(i,mac);
        sb_init(&s); sb_s(&s,netdev_bus_name(i)); sb_s(&s,"  ");
        for(int k=0;k<6;k++){ sb_hex(&s,mac[k],2); if(k<5) sb_s(&s,":"); }
        sb_s(&s, netdev_link_up(i)?"  link up":"  link DOWN");
        row_kv(i==netdev_active()?"In use":"Also",s.b,netdev_link_up(i)?VGA_WHITE:VGA_YELLOW);
    }
    if(n>0){
        heading("Address");
        int src=net_config_source();
        sb_init(&s); sb_ip(&s,net_get_ip()); sb_s(&s," / "); sb_ip(&s,net_get_mask());
        row_kv("IP",s.b,src==NET_CFG_FALLBACK?VGA_YELLOW:VGA_WHITE);
        sb_init(&s); sb_ip(&s,net_get_gw());  row_kv("Gateway",s.b,VGA_WHITE);
        sb_init(&s); sb_ip(&s,net_get_dns()); row_kv("DNS",s.b,VGA_WHITE);
        row_kv("From", src==NET_CFG_DHCP?"DHCP":src==NET_CFG_MANUAL?"set by hand":
                       "the built-in fallback -- nothing routes; `ifconfig dhcp`",
               src==NET_CFG_FALLBACK?VGA_YELLOW:VGA_WHITE);
    }
    heading("Traffic since boot");
    sb_init(&s); sb_u(&s,g_netstat.eth_rx); sb_s(&s," in, "); sb_u(&s,g_netstat.eth_tx); sb_s(&s," out");
    if(g_netstat.eth_tx_fail){ sb_s(&s,", "); sb_u(&s,g_netstat.eth_tx_fail); sb_s(&s," failed"); }
    row_kv("Frames",s.b,VGA_WHITE);
    sb_init(&s); sb_u(&s,g_netstat.tcp_seg_rx); sb_s(&s," in, "); sb_u(&s,g_netstat.tcp_seg_tx); sb_s(&s," out, ");
    sb_u(&s,g_netstat.tcp_rtx); sb_s(&s," resent");
    row_kv("TCP segments",s.b,VGA_WHITE);
    sb_init(&s); sb_u(&s,g_netstat.udp_rx); sb_s(&s," in, "); sb_u(&s,g_netstat.udp_tx); sb_s(&s," out");
    row_kv("UDP",s.b,VGA_WHITE);
    sb_init(&s); sb_u(&s,g_netstat.tls_rec_rx); sb_s(&s," records in, "); sb_u(&s,g_netstat.tls_alerts); sb_s(&s," alerts");
    row_kv("TLS",s.b,VGA_WHITE);
}

static void tab_devices(void){
    sb_t s;
    int lines=0, first=dev_scroll;
    #define DEVLINE(txt,c) do{ if(g_px){ if(*(txt)) put(2,Y,(txt),(c)); Y++; } else if(lines++>=first && Y<H-1){ put(2,Y,(txt),(c)); Y++; } }while(0)
    sb_init(&s); sb_s(&s,"PCI -- "); sb_u(&s,(uint32_t)pci_count()); sb_s(&s," devices");
    DEVLINE(s.b,ui_theme()->accent);
    for(int i=0;i<pci_count();i++){
        const pci_dev_t *d=pci_get(i);
        sb_init(&s); sb_s(&s,"  ");
        sb_hex(&s,d->bus,2); sb_s(&s,":"); sb_hex(&s,d->dev,2); sb_s(&s,"."); sb_u(&s,d->fn);
        sb_s(&s,"  "); sb_hex(&s,d->vendor,4); sb_s(&s,":"); sb_hex(&s,d->device,4);
        sb_s(&s,"  "); sb_s(&s,pci_describe(d));
        DEVLINE(s.b,VGA_WHITE);
    }
    DEVLINE("",VGA_WHITE);
    /* bus-label-ok: the heading of the USB device list -- the bus itself,
       not a disk; disks on the Storage tab come from blk_bus_name(). */
    sb_init(&s); sb_s(&s,"USB -- "); sb_u(&s,(uint32_t)usb_device_count()); sb_s(&s," devices");
    DEVLINE(s.b,ui_theme()->accent);
    for(int i=0;i<usb_device_count();i++){
        const usb_dev_t *d=usb_device(i);
        if(!d) continue;
        sb_init(&s); sb_s(&s,"  "); sb_hex(&s,d->vendor,4); sb_s(&s,":"); sb_hex(&s,d->product,4);
        sb_s(&s, d->speed==USB_SPEED_SUPER?"  super":d->speed==USB_SPEED_HIGH?"  high":
                 d->speed==USB_SPEED_LOW?"  low":"  full");
        sb_s(&s,"-speed, class "); sb_hex(&s,d->dev_class,2);
        DEVLINE(s.b,VGA_WHITE);
    }
    if(usb_device_count()==0) DEVLINE("  nothing plugged in, or no controller came up (`usb -vv`)",VGA_LIGHT_GREY);
    DEVLINE("",VGA_WHITE);
    DEVLINE("Pointing",ui_theme()->accent);
    sb_init(&s); sb_s(&s,"  "); sb_u(&s,(uint32_t)i2c_hid_count()); sb_s(&s," I2C-HID device(s) -- `i2chid` for detail");
    DEVLINE(s.b,VGA_WHITE);
    if(dev_scroll>0 && lines<=first) dev_scroll=0;
    #undef DEVLINE
}

/* v0.9.19: the Task Manager -- what is open, and a way to end it */
static void tab_tasks(void){
    sb_t s; COLX=24;
    heading("Open apps");
    for(int t=0;t<TASK_MAX && Y<H-1;t++){
        int st=task_state(t);
        if(st==TS_FREE||st==TS_DEAD) continue;
        sb_init(&s); sb_s(&s,task_state_name(t)); sb_s(&s,", stack "); sb_u(&s,task_stack_used(t)/1024u); sb_s(&s," KB");
        row_kv(t==0?"Desktop":task_name(t),s.b,VGA_WHITE);
    }
    if(!g_px) row_kv("","End an app: open System from the desktop, Tasks",VGA_DARK_GREY);
}

/* ── the frame ────────────────────────────────────────────────────── */
static void draw(int tab){
    const theme_t *th=ui_theme();
    W=vga_cols(); H=vga_rows();
    vga_begin_frame();
    for(int y=0;y<H;y++) vga_fill_row(y,' ',VGA_LIGHT_GREY,VGA_BLACK);
    vga_fill_row(0,' ',th->bar_fg,th->bar_bg);
    put(0,0," System",VGA_WHITE);
    chrome_note_header();                       /* v0.9.9 */
    for(int x=0;x<W;x++) vga_putchar_at(x<7?" System"[x]:' ',x,0,th->bar_fg,th->bar_bg);
    {
        uint8_t h,m,s; rtc_get_time(&h,&m,&s);
        char tb[6]={ (char)('0'+h/10),(char)('0'+h%10),':',(char)('0'+m/10),(char)('0'+m%10),0 };
        for(int i=0;i<5;i++) vga_putchar_at(tb[i],W-6+i,0,th->accent,th->bar_bg);
    }
    /* tabs */
    int x=2;
    for(int t=0;t<T_N;t++){
        int on=(t==tab), n=(int)strlen(tab_names[t]);
        if(x+n+4>=W) break;
        vga_putchar_at(on?'[':' ',x,1,th->accent,VGA_BLACK);
        vga_putchar_at((char)('1'+t),x+1,1,VGA_DARK_GREY,VGA_BLACK);
        for(int k=0;k<n;k++) vga_putchar_at(tab_names[t][k],x+3+k,1,on?VGA_WHITE:VGA_LIGHT_GREY,on?th->title_bg:VGA_BLACK);
        vga_putchar_at(on?']':' ',x+3+n,1,th->accent,VGA_BLACK);
        x+=n+6;
    }
    for(int xx=0;xx<W;xx++) vga_putchar_at('-',xx,2,VGA_DARK_GREY,VGA_BLACK);
    Y=3;
    switch(tab){
    case T_OVERVIEW: tab_overview(); break;
    case T_MEMORY:   tab_memory();   break;
    case T_STORAGE:  tab_storage();  break;
    case T_NETWORK:  tab_network();  break;
    case T_DEVICES:  tab_devices();  break;
    case T_TASKS:    tab_tasks();    break;
    }
    vga_fill_row(H-1,' ',VGA_LIGHT_GREY,VGA_DARK_GREY);
    const char *keys = W>=72 ? " Left/Right or 1-5 tabs   R refresh   ESC close   (updates every second)"
                             : " </> tabs  R refresh  ESC close";
    for(int i=0;keys[i]&&i<W-1;i++) vga_putchar_at(keys[i],i,H-1,VGA_WHITE,VGA_DARK_GREY);
    if(tab==T_DEVICES && W>=90) {
        const char *k2="Up/Down scroll ";
        int kx=W-1-(int)strlen(k2);
        for(int i=0;k2[i];i++) vga_putchar_at(k2[i],kx+i,H-1,VGA_WHITE,VGA_DARK_GREY);
    }
    vga_end_frame();
}

static int tab_from_word(const char *w){
    if(!w||!w[0]) return T_OVERVIEW;
    static const struct { const char *w; int t; } m[] = {
        {"overview",T_OVERVIEW},{"memory",T_MEMORY},{"mem",T_MEMORY},
        {"storage",T_STORAGE},{"disk",T_STORAGE},{"disks",T_STORAGE},
        {"network",T_NETWORK},{"net",T_NETWORK},{"devices",T_DEVICES},
        {"hardware",T_DEVICES},{"tasks",T_TASKS},{"task",T_TASKS},{"taskmgr",T_TASKS},{0,0}
    };
    for(int i=0;m[i].w;i++) if(!strcmp(m[i].w,w)) return m[i].t;
    return -1;
}

/* ══ v0.9.19: THE SYSTEM APP IN PIXELS, AND THE TASK MANAGER ══════════
   Kyan, 21 Dec: "some apps still use the old style". The tabs above are
   unchanged; in a window they are kept as a list (g_sx) and painted here
   as cards, with a sidebar, live tiles for the processor and memory and
   a graph of the last minute -- and a sixth tab, Tasks, the Task Manager
   the roadmap moved into 0.9.19: every open app, how long it has been
   open and its stack, with Switch to and End task. */
#include "pxui.h"
#include "wm.h"
extern int  cpu_busy_pct(void);
extern void kpoll_sleep_ms(uint32_t ms);
extern int  keyboard_mods(void);
extern int  chrome_take_close(void);
extern int  desktop_switch_to(int slot);
static uint8_t g_cpu_hist[60]; static int g_cpu_n;
static int g_scroll, g_tsel = -1;
static const char *const sx_icon[T_N] = { "system", "_mem", "_hdd", "net", "pci", "_cpu" };
static void collect(int tab){
    g_nsx = 0; Y = 0; W = 200; H = 4000; g_px = 1;
    switch(tab){
    case T_OVERVIEW: tab_overview(); break;
    case T_MEMORY:   tab_memory();   break;
    case T_STORAGE:  tab_storage();  break;
    case T_NETWORK:  tab_network();  break;
    case T_DEVICES:  tab_devices();  break;
    case T_TASKS:    break;
    }
    if(tab == T_OVERVIEW){   /* the tiles say these */
        int o = 0;
        for(int i = 0; i < g_nsx; i++)
            if(strcmp(g_sx[i].k, "Uptime") && strcmp(g_sx[i].k, "Memory") && strcmp(g_sx[i].k, "CPU")) g_sx[o++] = g_sx[i];
        g_nsx = o;
    }
}
static uint32_t sx_colour(int c, const pxui_theme_t *t){
    switch(c){
    case VGA_LIGHT_GREEN: return 0x30d158;
    case VGA_YELLOW:      return 0xffb340;
    case VGA_LIGHT_RED:   return 0xff453a;
    case VGA_DARK_GREY: case VGA_LIGHT_GREY: return t->muted;
    default: return c == (int)ui_theme()->accent ? t->accent : t->text;
    }
}
static uint32_t pct_colour(uint32_t p){ return p >= 90 ? 0xff453a : p >= 70 ? 0xffb340 : 0x30d158; }
/* one tile: a title, a big value, a line under it, and a meter */
static void tile(int x, int y, int w, int h, const char *title, const char *big, const char *sub, int pct, int graph, const pxui_theme_t *t, uint32_t card){
    int fp = t->px;
    px_round(x, y, w, h, 14, card, t->bg);
    px_text(x + 16, y + 12, title, fp - 1, 1, t->muted, card, w - 32);
    int bp = h > fp * 7 ? 32 : 24;
    px_text(x + 16, y + 14 + fp + 6, big, bp, 1, t->text, card, w - 32);
    if(sub) px_text(x + 16, y + 14 + fp + 10 + px_text_h(bp, 1), sub, fp - 1, 0, t->muted, card, graph ? w / 2 - 20 : w - 32);
    if(graph && g_cpu_n > 1){
        int gx = x + w / 2, gw = w / 2 - 16, gy = y + 16, gh = h - 32;
        if(gw > 40){
            uint32_t ln = t->accent;
            for(int i = 1; i < g_cpu_n; i++){
                int x0 = gx + (i - 1) * gw / 59, x1 = gx + i * gw / 59;
                int y0 = gy + gh - g_cpu_hist[i - 1] * gh / 100, y1 = gy + gh - g_cpu_hist[i] * gh / 100;
                px_line(x0, y0, x1, y1, 2, ln, card);
            }
            px_fill(gx, gy + gh, gw, 1, t->border);
        }
    }
    if(pct >= 0){
        int by = y + h - 14, bw = w - 32;
        px_round(x + 16, by, bw, 6, 3, t->border, card);
        int f = bw * (pct > 100 ? 100 : pct) / 100;
        if(f > 6) px_round(x + 16, by, f, 6, 3, pct_colour((uint32_t)pct), card);
    }
}
static int render_px(int tab, pxui_in_t *in, int *click_tab, int *act){
    const pxui_theme_t *t = pxui_theme();
    int Wp = pxui_w(), Hp = pxui_h(), fp = t->px, rh = fp * 2 + 8;
    int dark = ((t->bg >> 16 & 255) * 3 + (t->bg >> 8 & 255) * 6 + (t->bg & 255)) / 10 < 128;
    uint32_t side = dark ? (t->bg & 0xfefefe) / 2 + 0x0a0a0a : t->panel;
    uint32_t card = dark ? t->raised : 0xffffff;
    int sb = fp * 11; if(sb > Wp / 3) sb = Wp / 3;
    px_fill(0, 0, Wp, Hp, t->bg);
    px_fill(0, 0, sb, Hp, side);
    px_fill(sb - 1, 0, 1, Hp, t->border);
    int isz = px_icon_size(fp + 8), py = 14;
    px_text(14, py, "System", fp - 1, 1, t->muted, side, sb - 20); py += fp + 12;
    static const int order[T_N] = { T_OVERVIEW, T_TASKS, T_MEMORY, T_STORAGE, T_NETWORK, T_DEVICES };
    for(int k = 0; k < T_N; k++, py += rh){
        int i = order[k];
        prect_t r = { 6, py, sb - 12, rh - 2 };
        int on = i == tab, ov = pxui_hit(r, in);
        uint32_t b = on ? t->raised : ov ? (dark ? side + 0x0c0c0c : t->raised) : side;
        if(b != side) px_round(r.x, r.y, r.w, r.h, fp / 2, b, side);
        int ic = wm_icon_find(sx_icon[i]); if(ic < 0) ic = wm_icon_find("system");
        px_icon(r.x + 8, r.y + (r.h - isz) / 2, ic, isz, b);
        px_text(r.x + 16 + isz, r.y + (r.h - px_text_h(fp, 0)) / 2, i == T_TASKS ? "Task Manager" : tab_names[i], fp, on, t->text, b, r.w - isz - 24);
        if(in->released && ov) *click_tab = i;
    }
    int x0 = sb + 24, cw = Wp - sb - 48;
    int y = 20 - g_scroll;
    px_text(x0, y, tab == T_TASKS ? "Task Manager" : tab_names[tab], fp + 10, 1, t->text, t->bg, cw);
    y += px_text_h(fp + 10, 1) + 14;
    sb_t s;
    if(tab == T_OVERVIEW){
        /* v0.9.20: what Neofetch showed -- the mark, who and which version */
        extern const char *ver_display(void);
        int hh = fp * 6, ms = hh - 24;
        px_round(x0, y, cw, hh, 14, card, t->bg);
        px_round(x0 + 14, y + 12, ms, ms, ms / 5, 0xE2683Cu, card);
        { int u = ms / 7, mx = x0 + 14 + (ms - u * 5) / 2, my = y + 12 + u;      /* the H, as on the start screen */
          px_fill(mx, my, u * 2 - u / 2, u * 5, 0xffffff); px_fill(mx + u * 3 + u / 2, my, u * 2 - u / 2, u * 5, 0xffffff);
          px_fill(mx + u, my + u * 2, u * 3, u, 0xffffff); }
        int tx = x0 + ms + 34, tw2 = cw - ms - 50;
        sb_init(&s); sb_s(&s, current_username()); sb_s(&s, "@"); sb_s(&s, cfg_hostname());
        px_text(tx, y + 12, s.b, fp + 5, 1, t->text, card, tw2);
        px_text(tx, y + 12 + fp + 14, ver_display(), fp, 0, t->text, card, tw2);
        px_text(tx, y + 12 + fp * 2 + 22, HAVENDOS_ARCH_BITS == 64 ? "x86-64 kernel  -  " HAVENDOS_VENDOR : "x86 32-bit kernel  -  " HAVENDOS_VENDOR, fp - 1, 0, t->muted, card, tw2);
        y += hh + 12;
    }
    if(tab == T_OVERVIEW || tab == T_TASKS){
        /* the tiles */
        int n = cw > fp * 50 ? 4 : 2, g = 12, tw = (cw - g * (n - 1)) / n, th = fp * 7;
        uint32_t tot = pmm_total_blocks(), fr = pmm_free_blocks();
        int cpu = g_cpu_n ? g_cpu_hist[g_cpu_n - 1] : 0;
        char big[24], sub[48];
        sb_init(&s); sb_u(&s, (uint32_t)cpu); sb_s(&s, "%"); strcpy(big, s.b);
        { char c[64]; cpu_name(c, sizeof c); strncpy(sub, c, 47); sub[47] = 0; }
        tile(x0, y, n == 4 ? tw * 2 + g : tw, th, "Processor", big, sub, cpu, 1, t, card);
        int k = n == 4 ? 2 : 1;
        sb_init(&s); sb_u(&s, (uint32_t)scale(tot - fr, 100u, tot)); sb_s(&s, "%"); strcpy(big, s.b);
        sb_init(&s); sb_kb(&s, (tot - fr) * 4u); sb_s(&s, " of "); sb_kb(&s, tot * 4u); strcpy(sub, s.b);
        int yy = n == 4 ? y : y + th + g;
        tile(x0 + (n == 4 ? k : 1) * (tw + g) - (n == 4 ? 0 : 0), n == 4 ? y : y, tw, th, "Memory", big, sub, (int)scale(tot - fr, 100u, tot), 0, t, card);
        if(n == 4){ sb_init(&s); uptime_str(&s); tile(x0 + 3 * (tw + g), y, tw, th, "Up for", s.b, task_ready() ? "" : "", -1, 0, t, card);
                    sb_init(&s); sb_u(&s, (uint32_t)task_count()); sb_s(&s, task_count() == 1 ? " app open" : " apps open");
                    px_text(x0 + 3 * (tw + g) + 16, y + th - fp - 14, s.b, fp - 1, 0, t->muted, card, tw - 32); }
        (void)yy;
        y += th + 24;
    }
    if(tab == T_TASKS){
        /* the list of open apps */
        int lh = fp * 2 + 18;
        px_text(x0, y, "Open apps", fp, 1, t->muted, t->bg, cw); y += fp + 12;
        int rows = 0; for(int i = 0; i < TASK_MAX; i++){ int st = task_state(i); if(st != TS_FREE && st != TS_DEAD) rows++; }
        px_round(x0, y, cw, rows * lh + 8, 14, card, t->bg);
        int ry = y + 4, cols_state = x0 + cw * 45 / 100, cols_age = x0 + cw * 68 / 100, cols_mem = x0 + cw * 85 / 100;
        for(int i = 0; i < TASK_MAX; i++){
            int st = task_state(i);
            if(st == TS_FREE || st == TS_DEAD) continue;
            prect_t r = { x0 + 4, ry, cw - 8, lh - 2 };
            int ov = pxui_hit(r, in), sel = i == g_tsel;
            uint32_t b = sel ? t->sel : ov ? (dark ? card + 0x0a0a0a : 0xf2f2f7) : card;
            uint32_t tc = sel ? t->sel_text : t->text, mc = sel ? t->sel_text : t->muted;
            if(b != card) px_round(r.x, r.y, r.w, r.h, 10, b, card);
            int ic = i ? vga_wm_icon_of(i) : wm_icon_find("_desktop");
            if(ic < 0) ic = wm_icon_find("_app");
            int ii = px_icon_size(lh - 14);
            px_icon(r.x + 10, r.y + (r.h - ii) / 2, ic, ii, b);
            int ty = r.y + (r.h - px_text_h(fp, 0)) / 2;
            px_text(r.x + 20 + ii, ty, i ? task_name(i) : "Desktop", fp, 1, tc, b, cols_state - r.x - 30 - ii);
            px_text(cols_state, ty, task_state_name(i), fp, 0, mc, b, cols_age - cols_state - 8);
            uint32_t a = task_age_ticks(i) / 100u; sb_init(&s);
            if(a >= 3600u){ sb_u(&s, a / 3600u); sb_s(&s, "h "); a %= 3600u; }
            sb_u(&s, a / 60u); sb_s(&s, "m "); sb_2(&s, a % 60u); sb_s(&s, "s");
            px_text(cols_age, ty, s.b, fp, 0, mc, b, cols_mem - cols_age - 8);
            sb_init(&s); sb_u(&s, task_stack_used(i) / 1024u); sb_s(&s, " KB");
            px_text(cols_mem, ty, s.b, fp, 0, mc, b, x0 + cw - cols_mem - 12);
            if(in->pressed && ov) g_tsel = i;
            if(in->dbl && ov && i) *act = 1;
            ry += lh;
        }
        y = ry + 18;
        int can = g_tsel > 0 && task_state(g_tsel) != TS_FREE && task_state(g_tsel) != TS_DEAD;
        int bw = px_text_w("End task", fp, 1) + 40, bh = fp * 2 + 6;
        if(pxui_button((prect_t){ x0 + cw - bw, y, bw, bh }, "End task", 1, can && g_tsel != task_current(), in)) *act = 2;
        int bw2 = px_text_w("Switch to", fp, 0) + 40;
        if(pxui_button((prect_t){ x0 + cw - bw - 12 - bw2, y, bw2, bh }, "Switch to", 0, can, in)) *act = 1;
        px_text(x0, y + (bh - px_text_h(fp - 1, 0)) / 2, "Pick an app, then Switch to or End task (Del)", fp - 1, 0, t->muted, t->bg, cw - bw - bw2 - 40);
        y += bh + 20;
        return y + g_scroll;
    }
    /* the recorded rows, as cards */
    int i = 0;
    while(i < g_nsx){
        if(g_sx[i].kind == SX_HEAD){ px_text(x0, y, g_sx[i].k, fp, 1, t->muted, t->bg, cw); y += fp + 12; i++; continue; }
        int j = i, hh = 8;
        while(j < g_nsx && g_sx[j].kind != SX_HEAD){ hh += g_sx[j].kind == SX_BAR ? rh + fp : (g_sx[j].kind == SX_TEXT && !g_sx[j].k[0] ? fp / 2 : rh); j++; }
        if(y + hh > 0 && y < Hp) px_round(x0, y, cw, hh, 14, card, t->bg);
        int ry = y + 4, kw = cw * 30 / 100;
        for(int k = i; k < j; k++){
            sx_t *e = &g_sx[k];
            if(k > i) px_fill(x0 + 16, ry, cw - 32, 1, dark ? card + 0x0a0a0a : 0xe5e5ea);
            if(e->kind == SX_TEXT && !e->k[0]){ ry += fp / 2; continue; }
            int ty = ry + (rh - px_text_h(fp, 0)) / 2;
            if(ry > -rh && ry < Hp){
                if(e->kind == SX_KV){
                    if(e->k[0]) px_text(x0 + 16, ty, e->k, fp, 0, t->muted, card, kw - 24);
                    px_text(x0 + (e->k[0] ? kw : 16), ty, e->v, fp, 0, sx_colour(e->col, t), card, cw - (e->k[0] ? kw : 16) - 16);
                } else if(e->kind == SX_TEXT){
                    int head = e->col == (uint8_t)ui_theme()->accent;
                    px_text(x0 + 16, ty, e->k[0] == ' ' && e->k[1] == ' ' ? e->k + 2 : e->k, fp, head, head ? t->text : sx_colour(e->col, t), card, cw - 32);
                } else {
                    int kx = x0 + 16;
                    if(e->k[0]){ px_text(kx, ty, e->k, fp, 0, t->muted, card, kw - 24); kx = x0 + kw; }
                    px_text(kx, ty, e->v, fp, 0, t->text, card, cw - (kx - x0) - 16);
                    int bw = cw - (kx - x0) - 16, pc = (int)scale(e->used, 100u, e->total);
                    px_round(kx, ry + rh, bw, 8, 4, t->border, card);
                    int f = bw * pc / 100; if(f > 8) px_round(kx, ry + rh, f, 8, 4, pct_colour((uint32_t)pc), card);
                }
            }
            ry += e->kind == SX_BAR ? rh + fp : rh;
        }
        y += hh + 18; i = j;
    }
    return y + g_scroll;
}
/* v0.9.20: `open pci` and friends: System, on the tab that has it now */
static char g_next[16];
void system_next(const char *tab){ int i=0; while(tab[i] && i<15){ g_next[i]=tab[i]; i++; } g_next[i]=0; }
static int app_system_px(int tab){
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    pxui_take_wheel(1);
    g_scroll = 0; g_tsel = -1;
    uint32_t last = 0; int lmx = -1, lmy = -1, total = 0;
    cpu_busy_pct();
    for(;;){
        if(g_next[0]){ int nt=tab_from_word(g_next); g_next[0]=0; if(nt>=0){ tab=nt; g_scroll=0; } }
        if(get_ticks() - last >= 100u || !last){
            int b = cpu_busy_pct();
            if(b >= 0 && last){ if(g_cpu_n == 60){ memmove(g_cpu_hist, g_cpu_hist + 1, 59); g_cpu_n = 59; } g_cpu_hist[g_cpu_n++] = (uint8_t)b; }
            last = get_ticks();
        }
        collect(tab);
        if(!pxui_begin()) break;
        int ct = -1, act = 0;
        total = render_px(tab, &in, &ct, &act);
        pxui_present();
        pxui_end();
        g_px = 0;
        int key = in.key, Hp = pxui_h();
        if(key == 0x1B){ chrome_take_close(); break; }
        if(key == KEY_RESIZE){ memset(&in, 0, sizeof in); in.key = -1; continue; }
        if(ct >= 0){ tab = ct; g_scroll = 0; memset(&in, 0, sizeof in); in.key = -1; continue; }
        if(key == KEY_RIGHT || key == '\t' || key == KEY_LEFT){
            static const int ord[T_N] = { T_OVERVIEW, T_TASKS, T_MEMORY, T_STORAGE, T_NETWORK, T_DEVICES };
            int k = 0; while(k < T_N && ord[k] != tab) k++;
            k = key == KEY_LEFT ? (k + T_N - 1) % T_N : (k + 1) % T_N;
            tab = ord[k]; g_scroll = 0; }
        else if(key >= '1' && key <= '6'){ tab = key - '1'; g_scroll = 0; }
        int step = 0;
        if(in.wheel) step = -in.wheel * 60;
        if(tab == T_TASKS){
            if(key == KEY_UP || key == KEY_DOWN){
                int d = key == KEY_UP ? -1 : 1, s0 = g_tsel < 0 ? 0 : g_tsel;
                for(int k = s0 + d; k >= 0 && k < TASK_MAX; k += d){ int st = task_state(k); if(st != TS_FREE && st != TS_DEAD){ g_tsel = k; break; } }
            }
            if(key == KEY_DEL && g_tsel > 0) act = 2;
            if((key == '\n' || key == '\r') && g_tsel >= 0) act = 1;
        } else {
            if(key == KEY_DOWN) step = 40; else if(key == KEY_UP) step = -40;
            else if(key == KEY_PGDN) step = Hp - 80; else if(key == KEY_PGUP) step = -(Hp - 80);
        }
        if(step){ g_scroll += step; if(g_scroll > total - Hp + 20) g_scroll = total - Hp + 20; if(g_scroll < 0) g_scroll = 0; }
        if(act == 1 && g_tsel >= 0){ memset(&in, 0, sizeof in); in.key = -1; if(g_tsel != task_current()) desktop_switch_to(g_tsel); continue; }
        if(act == 2 && g_tsel > 0 && g_tsel != task_current()){
            memset(&in, 0, sizeof in); in.key = -1;
            char m[80]; strcpy(m, "End "); strncat(m, task_name(g_tsel), 40); strcat(m, "? Anything not saved in it is lost.");
            static const char *const bt[] = { "End task", "Cancel" };
            if(pxui_dialog("End task", m, bt, 2) == 0){ task_kill(g_tsel); g_tsel = -1; }
            continue;
        }
        if(step || key >= 0){ memset(&in, 0, sizeof in); in.key = -1; continue; }
        /* wait: input, or the next second */
        uint32_t t0 = get_ticks();
        for(;;){
            pxui_poll(&in);
            if(in.key >= 0 || in.pressed || in.released || in.wheel || in.right) break;
            if(in.in && (in.mx != lmx || in.my != lmy)) break;
            if(get_ticks() - t0 >= 100u) break;
            kpoll_sleep_ms(15);
        }
        lmx = in.mx; lmy = in.my;
    }
    g_px = 0;
    pxui_take_wheel(0);
    return 1;
}

void app_system_open(const char *which){
    int tab=tab_from_word(which);
    if(tab>=0 && app_system_px(tab)) return;
    if(tab<0){
        vga_printf("system: no tab '%s' -- overview, memory, storage, network or devices\n",which);
        return;
    }
    dev_scroll=0;
    uint32_t last=0;
    for(;;){
        draw(tab);
        last=get_ticks();
        int k=-1;
        /* Wait for a key, redrawing once a second. */
        while((k=keyboard_getchar())==-1){
            if(get_ticks()-last >= 100) break;
            sleep_ms(20);
        }
        if(k==-1) continue;
        if(k==27||k=='q'||k=='Q') break;
        else if(k==KEY_RIGHT||k=='\t') { tab=(tab+1)%T_N; dev_scroll=0; }
        else if(k==KEY_LEFT)           { tab=(tab+T_N-1)%T_N; dev_scroll=0; }
        else if(k>='1'&&k<='6')        { tab=k-'1'; dev_scroll=0; }
        else if(k==KEY_DOWN && tab==T_DEVICES) dev_scroll++;
        else if(k==KEY_UP   && tab==T_DEVICES && dev_scroll>0) dev_scroll--;
        else if(k==KEY_PGDN && tab==T_DEVICES) dev_scroll+=H-6;
        else if(k==KEY_PGUP && tab==T_DEVICES){ dev_scroll-=H-6; if(dev_scroll<0) dev_scroll=0; }
    }
    vga_clear();
}

void app_system(void){ char s[16]; memcpy(s,g_next,16); g_next[0]=0; app_system_open(tab_from_word(s) < 0 ? "overview" : s); }
