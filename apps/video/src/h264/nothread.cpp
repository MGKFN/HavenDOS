// h264/nothread.cpp -- the decoder's threads, on a system where an app has one.
// It is opened with none, so none of this waits for anything.
#include "WelsThreadLib.h"
#include "wels_decoder_thread.h"
extern "C" {
WELS_THREAD_ERROR_CODE WelsMutexInit (WELS_MUTEX* m) { *m = 0; return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsMutexLock (WELS_MUTEX*) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsMutexUnlock (WELS_MUTEX*) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsMutexDestroy (WELS_MUTEX*) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventOpen (WELS_EVENT* e, const char*) { *e = 0; return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventClose (WELS_EVENT*, const char*) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventSignal (WELS_EVENT*, WELS_MUTEX*, int*) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventWait (WELS_EVENT*, WELS_MUTEX*, int&) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventWaitWithTimeOut (WELS_EVENT*, uint32_t, WELS_MUTEX*) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsMultipleEventsWaitSingleBlocking (uint32_t, WELS_EVENT*, WELS_EVENT*, WELS_MUTEX*) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsThreadCreate (WELS_THREAD_HANDLE*, LPWELS_THREAD_ROUTINE, void*, WELS_THREAD_ATTR) { return (WELS_THREAD_ERROR_CODE) WELS_THREAD_ERROR_GENERAL; }
WELS_THREAD_ERROR_CODE WelsThreadSetName (const char*) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsThreadJoin (WELS_THREAD_HANDLE) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsQueryLogicalProcessInfo (WelsLogicalProcessInfo* p) { p->ProcessorCount = 1; return WELS_THREAD_ERROR_OK; }
void WelsSleep (uint32_t) {}
WELS_THREAD_HANDLE WelsThreadSelf() { return 0; }
int32_t GetCPUCount() { return 1; }
int EventCreate (SWelsDecEvent* e, int, int initial) { e->isSignaled = initial; return 0; }
void EventPost (SWelsDecEvent* e) { e->isSignaled = 1; }
int EventWait (SWelsDecEvent*, int32_t) { return WELS_DEC_THREAD_WAIT_SIGNALED; }
void EventReset (SWelsDecEvent* e) { e->isSignaled = 0; }
void EventDestroy (SWelsDecEvent*) {}
int SemCreate (SWelsDecSemphore* s, long v, long) { s->v = v; return 0; }
int SemWait (SWelsDecSemphore*, int32_t) { return WELS_DEC_THREAD_WAIT_SIGNALED; }
void SemRelease (SWelsDecSemphore*, long*) {}
void SemDestroy (SWelsDecSemphore*) {}
int ThreadCreate (SWelsDecThread*, LPWELS_THREAD_ROUTINE, void*) { return 1; }
int ThreadWait (SWelsDecThread*) { return 0; }
}
