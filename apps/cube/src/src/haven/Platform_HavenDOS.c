/* Platform_HavenDOS.c -- ClassiCube's platform layer for HavenDOS: the
   program's start and end, time, and files.
   Copyright 2026 Tech Haven Studios | Licensed under BSD-3, as ClassiCube is

   FILES. An app of HavenDOS has one folder without folders in it, and names
   of letters, digits, dot, dash and underscore. ClassiCube's paths become:

       maps/My map.cw           map-My_map.cw
       texpacks/castle.zip      tex-castle.zip
       options.txt              options.txt
       texpacks/default.zip     default.zip      came with the app
       audio/default.zip        sounds.zip       came with the app
       options-default.txt      defaults.txt     came with the app

   A path that starts with / is a document the person chose (the file
   window, or a map opened from File Manager). */
#define CC_NO_UPDATER
#define CC_NO_DYNLIB
#define CC_NO_SOCKETS
#define CC_NO_THREADING
#define CC_NO_ENCRYPTION
#define CC_NO_OPEN
#define CC_NO_CRASHHANDLER

#include "../Stream.h"
#include "../ExtMath.h"
#include "../SystemFonts.h"
#include "../Funcs.h"
#include "../Window.h"
#include "../Utils.h"
#include "../Errors.h"
#include "../PackedCol.h"
#include "../Formats.h"
#include "../World.h"
#include "../Deflate.h"
#include "Bench_HavenDOS.h"

#include <haven.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

HV_STACK(1024 * 1024);

const cc_result ReturnCode_FileShareViolation = 1000000000;
const cc_result ReturnCode_FileNotFound     = ENOENT;
const cc_result ReturnCode_PathNotFound     = 99999;
const cc_result ReturnCode_DirectoryExists  = EEXIST;

const char* Platform_AppNameSuffix = " HavenDOS";
cc_uint8 Platform_Flags = PLAT_FLAG_SINGLE_PROCESS;
cc_bool  Platform_ReadonlyFilesystem;
#include "../_PlatformBase.h"

/*########################################################################################################################*
*-----------------------------------------------------Main entrypoint-----------------------------------------------------*
*#########################################################################################################################*/
#include "../main_impl.h"
cc_string Launcher_AutoHash;                            /* there is no launcher */

static void File_GiveUp(cc_file file);
static cc_result WriteWorld(const cc_filepath* path) {
	struct Stream file, comp;
	struct GZipState* state = (struct GZipState*)Mem_TryAlloc(1, sizeof(struct GZipState));
	cc_result res;
	if (!state) return ERR_OUT_OF_MEMORY;

	if (!(res = Stream_CreatePath(&file, path))) {
		GZip_MakeStream(&comp, state, &file);
		res = Cw_Save(&comp);
		if (!res) res = comp.Close(&comp);
		/* half a world must not take the place of the one before */
		if (res) File_GiveUp(file.meta.file);
		else     res = file.Close(&file);
	}
	Mem_Free(state);
	return res;
}

cc_result Haven_KeepWorld(void) {
	static const cc_string last = String_FromConst(HAVEN_LAST_WORLD);
	cc_filepath path;
	cc_result res;
	if (!World.Loaded || !World.Blocks || Haven_Bench) return 0;

	Platform_EncodePath(&path, &last);
	res = WriteWorld(&path);
	if (res) hv_toast("ClassiCube could not keep your world");
	return res;
}

/* A world opened in File Manager: before the start, or since */
int Haven_Opened(char* path) {
	path[0] = '/';
	return hv_opened_path(path + 1, HV_PATH_MAX);
}

int main(void) {
	static char opened[HV_PATH_MAX + 1];
	static char* args[] = { "cube", DEFAULT_SINGLEPLAYER_ARG, NULL };
	static const cc_string last = String_FromConst(HAVEN_LAST_WORLD);
	cc_filepath path;

	SetupProgram(2, args);
	if (Haven_Opened(opened)) {
		args[1] = opened;
	} else {
		Platform_EncodePath(&path, &last);
		if (File_Exists(&path)) args[1] = HAVEN_LAST_WORLD;
	}

	if (ProcessProgramArgs(2, args) != ARG_RESULT_RUN_GAME) return 1;
	Game_Setup();
	while (Game_Running) { Haven_BenchTick(); Game_RenderFrame(); }

	Haven_KeepWorld();
	Game_Free();
	Window_Free();
	return 0;
}


/*########################################################################################################################*
*------------------------------------------------------Logging/Time-------------------------------------------------------*
*#########################################################################################################################*/
void Platform_Log(const char* msg, int len) {
	hv_log("%.*s", len, msg);
}

static void ReadClock(struct cc_datetime* t) {
	hv_date d = hv_now();
	t->year = d.year; t->month  = d.month;  t->day    = d.day;
	t->hour = d.hour; t->minute = d.minute; t->second = d.second;
}
void DateTime_CurrentLocal(struct cc_datetime* t) { ReadClock(t); }

/* HavenDOS knows no time zones: the clock on the wall */
TimeMS DateTime_CurrentUTC(void) {
	struct cc_datetime t;
	int y, era, doe;
	cc_int64 days;
	ReadClock(&t);

	/* days since 1/1/0001, years beginning in March */
	y    = t.month > 2 ? t.year : t.year - 1;
	era  = y / 400;
	doe  = (y - era * 400) * 365 + (y - era * 400) / 4 - (y - era * 400) / 100
			+ (153 * (t.month + (t.month > 2 ? -3 : 9)) + 2) / 5 + t.day - 1;
	days = (cc_int64)era * 146097 + doe - 306;
	return (cc_uint64)days * 86400 + t.hour * 3600 + t.minute * 60 + t.second;
}

cc_uint64 Stopwatch_Measure(void) {
	static cc_uint32 last;
	static cc_uint64 high;
	cc_uint32 now = hv_ms();
	if (now < last) high += (cc_uint64)1 << 32;
	last = now;
	return (high + now) * 1000;
}
cc_uint64 Stopwatch_ElapsedMicroseconds(cc_uint64 beg, cc_uint64 end) { return end < beg ? 0 : end - beg; }


/*########################################################################################################################*
*-----------------------------------------------------Directory/File------------------------------------------------------*
*#########################################################################################################################*/
#define NAME_MAX_LEN 39
static const struct { const char* path; const char* name; } fixed[] = {
	{ "texpacks/default.zip", "default.zip"  },
	{ "audio/default.zip",    "sounds.zip"   },
	{ "options-default.txt",  "defaults.txt" },
};
static const struct { const char* dir; const char* start; } folders[] = {
	{ "maps/", "map-" }, { "texpacks/", "tex-" }, { "screenshots/", "shot-" },
};

void Platform_EncodePath(cc_filepath* dst, const cc_string* path) {
	cc_string name = *path, dir;
	char* out = dst->buffer;
	int i, ext, keep, len = 0;

	if (path->length && path->buffer[0] == '/') { String_EncodeUtf8(out, path); return; }

	for (i = 0; i < Array_Elems(fixed); i++) {
		if (String_CaselessEqualsConst(path, fixed[i].path)) { strcpy(out, fixed[i].name); return; }
	}
	for (i = 0; i < Array_Elems(folders); i++) {
		dir = String_FromReadonly(folders[i].dir);
		if (!String_CaselessStarts(path, &dir)) continue;
		strcpy(out, folders[i].start);
		len  = String_Length(out);
		name = String_UNSAFE_SubstringAt(path, dir.length);
		break;
	}

	/* a name that is too long loses its middle, not its extension */
	ext  = String_LastIndexOf(&name, '.');
	ext  = ext < 0 || name.length - ext > 10 ? 0 : name.length - ext;
	keep = NAME_MAX_LEN - len - ext;
	for (i = 0; i < name.length; i++) {
		char c = name.buffer[i];
		if (i >= keep && i < name.length - ext) continue;
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-')) c = '_';
		out[len++] = c;
	}
	out[len] = '\0';
}

void Platform_DecodePath(cc_string* dst, const cc_filepath* path) {
	const char* str = path->buffer;
	String_AppendUtf8(dst, str, String_Length(str));
}

void Directory_GetCachePath(cc_string* path) { }
cc_result Directory_Create2(const cc_filepath* path) { return 0; }

/* A document (Haven_Document) is '/' and the path HavenDOS gave */
static int IsDocument(const char* name) { return name[0] == '/'; }
static int SizeOf(const char* name) { return IsDocument(name) ? hv_path_size(name + 1) : hv_file_size(name); }
int File_Exists(const cc_filepath* path) { return SizeOf(path->buffer) >= 0; }

cc_result Directory_Enum(const cc_string* dirPath, void* obj, Directory_EnumCallback callback) {
	cc_string path; char pathBuffer[FILENAME_SIZE];
	char name[64];
	const char* start = NULL;
	int i, skip;

	String_InitArray(path, pathBuffer);
	for (i = 0; i < Array_Elems(folders); i++) {
		cc_string dir = String_FromReadonly(folders[i].dir);
		dir.length--;
		if (String_CaselessEquals(dirPath, &dir)) start = folders[i].start;
	}
	if (!start) return 0;

	skip = String_Length(start);
	for (i = 0; hv_sys->file_list(i, name, sizeof(name)); i++) {
		if (strncmp(name, start, skip)) continue;
		path.length = 0;
		String_Format2(&path, "%s/%c", dirPath, name + skip);
		callback(&path, obj, false);
	}
	for (i = 0; i < Array_Elems(fixed); i++) {
		cc_string full = String_FromReadonly(fixed[i].path);
		if (String_CaselessStarts(&full, dirPath) && hv_file_size(fixed[i].name) >= 0) callback(&full, obj, false);
	}
	return 0;
}

/* A file is read whole when it is opened and written whole when it is closed. */
#define MAX_FILES 16
static struct OpenFile {
	char name[HV_PATH_MAX];
	cc_uint8* data;
	cc_uint32 len, cap, pos;
	cc_bool used, dirty;
} files[MAX_FILES];

static cc_result NewFile(cc_file* file, const cc_filepath* path) {
	int i;
	if (String_Length(path->buffer) >= HV_PATH_MAX) return EINVAL;
	for (i = 0; i < MAX_FILES; i++) {
		if (files[i].used) continue;
		memset(&files[i], 0, sizeof(files[i]));
		strcpy(files[i].name, path->buffer);
		files[i].used = true;
		*file = i;
		return 0;
	}
	return EMFILE;
}

static cc_result LoadFile(cc_file* file, const cc_filepath* path) {
	int size = SizeOf(path->buffer);
	struct OpenFile* f;
	cc_result res;
	if (size < 0) return ENOENT;
	if ((res = NewFile(file, path))) return res;

	f = &files[*file];
	f->data = (cc_uint8*)malloc(size + 1);
	if (!f->data) { f->used = false; return ENOMEM; }
	f->cap = size + 1;

	size = IsDocument(f->name) ? hv_path_read(f->name + 1, f->data, size) : hv_read(f->name, f->data, size);
	if (size < 0) { free(f->data); f->used = false; return EIO; }
	f->len = size;
	return 0;
}

cc_result File_Open(cc_file* file, const cc_filepath* path) { return LoadFile(file, path); }

cc_result File_Create(cc_file* file, const cc_filepath* path) {
	cc_result res = NewFile(file, path);
	if (!res) files[*file].dirty = true;
	return res;
}

cc_result File_OpenOrCreate(cc_file* file, const cc_filepath* path) {
	return File_Exists(path) ? LoadFile(file, path) : File_Create(file, path);
}

cc_result File_Read(cc_file file, void* data, cc_uint32 count, cc_uint32* bytesRead) {
	struct OpenFile* f = &files[file];
	cc_uint32 left = f->pos < f->len ? f->len - f->pos : 0;
	if (count > left) count = left;

	if (count) memcpy(data, f->data + f->pos, count);
	f->pos += count;
	*bytesRead = count;
	return 0;
}

cc_result File_Write(cc_file file, const void* data, cc_uint32 count, cc_uint32* bytesWrote) {
	struct OpenFile* f = &files[file];
	cc_uint32 end = f->pos + count;
	*bytesWrote = 0;

	if (end > f->cap) {
		cc_uint32 cap = max(end, f->cap * 2);
		cc_uint8* d   = (cc_uint8*)realloc(f->data, cap);
		if (!d) return ENOMEM;
		f->data = d;
		f->cap  = cap;
	}
	if (f->pos > f->len) memset(f->data + f->len, 0, f->pos - f->len);
	if (count) memcpy(f->data + f->pos, data, count);

	f->pos   = end;
	f->len   = max(f->len, end);
	f->dirty = true;
	*bytesWrote = count;
	return 0;
}

cc_result File_Close(cc_file file) {
	struct OpenFile* f = &files[file];
	cc_result res = 0;
	int wrote;
	if (f->dirty) {
		wrote = IsDocument(f->name) ? hv_path_write(f->name + 1, f->data ? f->data : (cc_uint8*)"", f->len)
									: hv_write(f->name, f->data ? f->data : (cc_uint8*)"", f->len);
		if (wrote != (int)f->len) res = EIO;
	}
	free(f->data);
	f->data = NULL;
	f->used = false;
	return res;
}

static void File_GiveUp(cc_file file) {
	files[file].dirty = false;
	File_Close(file);
}

cc_result File_Seek(cc_file file, int offset, int seekType) {
	struct OpenFile* f = &files[file];
	cc_int64 pos = offset;
	if (seekType == FILE_SEEKFROM_CURRENT) pos += f->pos;
	if (seekType == FILE_SEEKFROM_END)     pos += f->len;
	if (pos < 0 || pos > Int32_MaxValue) return EINVAL;
	f->pos = (cc_uint32)pos;
	return 0;
}

cc_result File_Position(cc_file file, cc_uint32* pos) { *pos = files[file].pos; return 0; }
cc_result File_Length(cc_file file, cc_uint32* len)   { *len = files[file].len; return 0; }


/*########################################################################################################################*
*---------------------------------------------------------The rest--------------------------------------------------------*
*#########################################################################################################################*/
void Thread_Sleep(cc_uint32 milliseconds) { hv_sleep(milliseconds); }

cc_result Process_StartGame2(const cc_string* args, int numArgs) { return ERR_NOT_SUPPORTED; }
void Process_Exit(cc_result code) { hv_sys->exit(code); }

void Platform_Init(void) { }
void Platform_Free(void) { }
cc_result Platform_SetDefaultCurrentDirectory(void) { return 0; }

cc_bool Platform_DescribeError(cc_result res, cc_string* dst) {
	const char* msg = NULL;
	switch (res) {
	case ENOENT: msg = "File not found"; break;
	case EIO:    msg = "The disk could not read or write it"; break;
	case ENOMEM: msg = "Out of memory"; break;
	case EMFILE: msg = "Too many open files"; break;
	}
	if (msg) String_AppendConst(dst, msg);
	return msg != NULL;
}

int Platform_GetCommandLineArgs(int argc, STRING_REF char** argv, cc_string* args) {
	int i, count = min(argc - 1, GAME_MAX_CMDARGS);
	for (i = 0; i < count; i++) args[i] = String_FromReadonly(argv[i + 1]);
	return count;
}
