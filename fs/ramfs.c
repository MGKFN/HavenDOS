/*
 * ramfs.c — RAM filesystem for BOOT OS v0.5.4
 * Added: owner field, admin-only flag, hidden flag (. prefix)
 */
#include "../include/types.h"
#include "../include/string.h"

/* v0.9.20.3: there was room for 64 files and folders in all, and a live
   session was full after three apps from the App Library -- which said the
   disk was. The first 64 stand here; more come off the heap, 64 at a time. */
#define FILE_BLOCK  64
#define FILE_BLOCKS 32
#define MAX_FILES (g_blocks * FILE_BLOCK)
#define MAX_NAME  224         /* v0.9.20.2: was 48; a whole path (include/fmpath.h FM_PATH) */
#define MAX_DATA  2048
/* v0.9.7.1: a file in a live session could hold 2 KB, and anything
   longer was cut there without a word -- `cp` of a floppy image, a log
   saved with `>`, an editor file. Up to MAX_DATA still lives in the
   entry; anything bigger is on the heap, up to RAMFS_MAX. */
#define RAMFS_MAX (8u * 1024u * 1024u)
extern void *kmalloc(size_t);
extern void  kfree(void *);

typedef struct {
    char     name[MAX_NAME];
    char     inl[MAX_DATA];
    char    *big;         /* the heap copy, when size > MAX_DATA */
    uint32_t bigcap;
    uint32_t size;
    int      used;
    int      is_dir;
    char     owner[16];   /* username of creator */
    int      admin_only;  /* 1 = only admin can read/write/delete */
} ramfs_file_t;

static ramfs_file_t  first[FILE_BLOCK];
static ramfs_file_t *g_block[FILE_BLOCKS];
static int           g_blocks;
#define files(i) (g_block[(i) / FILE_BLOCK][(i) % FILE_BLOCK])

/* Current user context — set by login.c */
static const char *ramfs_current_user  = "bootos";
static int         ramfs_current_admin = 1;

void ramfs_set_user(const char *name, int is_admin) {
    ramfs_current_user  = name;
    ramfs_current_admin = is_admin;
}

void ramfs_init(void) { memset(first, 0, sizeof first); g_block[0] = first; g_blocks = 1; }

static int ramfs_find(const char *name) {
    for (int i = 0; i < MAX_FILES; i++)
        if (files(i).used && strcmp(files(i).name, name) == 0) return i;
    return -1;
}
static int ramfs_alloc(void) {
    for (int i = 0; i < MAX_FILES; i++) if (!files(i).used) return i;
    if (!g_blocks || g_blocks == FILE_BLOCKS) return -1;
    ramfs_file_t *b = (ramfs_file_t *)kmalloc(sizeof first);
    if (!b) return -1;
    memset(b, 0, sizeof first);
    g_block[g_blocks++] = b;
    return MAX_FILES - FILE_BLOCK;
}

/* Permission check — returns 1 if current user can access */
static int ramfs_can_access(int idx) {
    if (ramfs_current_admin) return 1;
    if (files(idx).admin_only) return 0;
    return 1;
}

int ramfs_mkdir(const char *name) {
    if (ramfs_find(name) >= 0) return -1;
    int i = ramfs_alloc(); if (i < 0) return -1;
    files(i).used = 1; files(i).is_dir = 1; files(i).size = 0;
    strncpy(files(i).name,  name,                MAX_NAME-1);
    strncpy(files(i).owner, ramfs_current_user,  15);
    files(i).admin_only = 0;
    return 0;
}

int ramfs_write(const char *name, const char *data, uint32_t size) {
    int i = ramfs_find(name), fresh = i < 0;
    if (i >= 0 && !ramfs_can_access(i)) return -2; /* permission denied */
    if (i < 0) {
        i = ramfs_alloc(); if (i < 0) return -1;
        files(i).used = 1;
        strncpy(files(i).name,  name,               MAX_NAME-1);
        strncpy(files(i).owner, ramfs_current_user, 15);
        files(i).admin_only = 0;
    }
    if (size > RAMFS_MAX) size = RAMFS_MAX;
    if (size > MAX_DATA) {
        if (size > files(i).bigcap) {
            char *b = (char *)kmalloc(size);
            if (!b) { if (fresh) memset(&files(i), 0, sizeof(ramfs_file_t)); return -1; }   /* nothing changed */
            if (files(i).big) kfree(files(i).big);
            files(i).big = b; files(i).bigcap = size;
        }
        memcpy(files(i).big, data, size);
    } else {
        if (files(i).big) { kfree(files(i).big); files(i).big = 0; files(i).bigcap = 0; }
        memcpy(files(i).inl, data, size);
    }
    files(i).size   = size;
    files(i).is_dir = 0;
    return (int)size;
}

int ramfs_read(const char *name, char *buf, uint32_t bufsz) {
    int i = ramfs_find(name); if (i < 0) return -1;
    if (!ramfs_can_access(i)) return -2;
    uint32_t sz = files(i).size < bufsz ? files(i).size : bufsz;
    memcpy(buf, files(i).big ? files(i).big : files(i).inl, sz);
    return (int)sz;
}

int ramfs_read_at(const char *name, uint32_t off, char *buf, uint32_t len) {
    int i = ramfs_find(name); if (i < 0 || files(i).is_dir) return -1;
    if (!ramfs_can_access(i)) return -2;
    if (off >= files(i).size) return 0;
    if (len > files(i).size - off) len = files(i).size - off;
    memcpy(buf, (files(i).big ? files(i).big : files(i).inl) + off, len);
    return (int)len;
}
int ramfs_size(const char *name) {
    int i = ramfs_find(name);
    return i < 0 || files(i).is_dir ? -1 : (int)files(i).size;
}

int ramfs_delete(const char *name) {
    int i = ramfs_find(name); if (i < 0) return -1;
    if (!ramfs_can_access(i)) return -2;
    if (files(i).big) kfree(files(i).big);
    memset(&files(i), 0, sizeof(ramfs_file_t));
    return 0;
}

void ramfs_list(void (*cb)(const char*, int, uint32_t)) {
    for (int i = 0; i < MAX_FILES; i++) {
        if (!files(i).used) continue;
        /* Hide admin_only files from non-admin users */
        if (files(i).admin_only && !ramfs_current_admin) continue;
        cb(files(i).name, files(i).is_dir, files(i).size);
    }
}

int ramfs_exists(const char *name)  { return ramfs_find(name) >= 0; }

int ramfs_rename(const char *old, const char *newname) {
    int i = ramfs_find(old); if (i < 0) return -1;
    if (!ramfs_can_access(i)) return -2;
    strncpy(files(i).name, newname, MAX_NAME-1);
    return 0;
}

/* Admin-only: set permissions */
int ramfs_chmod(const char *name, int admin_only) {
    if (!ramfs_current_admin) return -2;
    int i = ramfs_find(name); if (i < 0) return -1;
    files(i).admin_only = admin_only;
    return 0;
}

int ramfs_chown(const char *name, const char *newowner) {
    if (!ramfs_current_admin) return -2;
    int i = ramfs_find(name); if (i < 0) return -1;
    strncpy(files(i).owner, newowner, 15);
    return 0;
}

/* Get file owner for display */
const char *ramfs_get_owner(const char *name) {
    int i = ramfs_find(name); if (i < 0) return "";
    return files(i).owner;
}

int ramfs_get_admin_only(const char *name) {
    int i = ramfs_find(name); if (i < 0) return 0;
    return files(i).admin_only;
}

/* Check if a name is a directory */
int ramfs_is_dir(const char *name) {
    int i = ramfs_find(name); if (i < 0) return 0;
    return files(i).is_dir;
}

/* List entries whose names start with prefix "dir/" */
void ramfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t)) {
    int dlen = (int)strlen(dir);
    for (int i = 0; i < MAX_FILES; i++) {
        if (!files(i).used) continue;
        if (files(i).admin_only && !ramfs_current_admin) continue;
        const char *n = files(i).name;
        /* Match "dir/something" — strip the prefix, show only the leaf */
        if (dlen > 0) {
            if (strncmp(n, dir, dlen) != 0) continue;
            if (n[dlen] != '/') continue;
            const char *leaf = n + dlen + 1;
            if (!leaf[0]) continue;
            /* Don't recurse into deeper subdirs — only one level */
            int has_slash = 0;
            for (int j = 0; leaf[j]; j++) if (leaf[j]=='/') { has_slash=1; break; }
            if (has_slash) continue;
            cb(leaf, files(i).is_dir, files(i).size);
        } else {
            /* Root: only show top-level entries (no slash in name) */
            int has_slash = 0;
            for (int j = 0; n[j]; j++) if (n[j]=='/') { has_slash=1; break; }
            if (has_slash) continue;
            cb(n, files(i).is_dir, files(i).size);
        }
    }
}
