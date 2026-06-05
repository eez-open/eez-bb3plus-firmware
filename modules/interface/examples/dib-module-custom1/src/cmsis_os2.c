// Host (Windows / Linux / macOS) implementation of the subset of
// CMSIS/RTOS2/Include/cmsis_os2.h actually used by this demo: kernel tick/init,
// threads, delay, mutexes, semaphores and message queues. Functions from the
// header that nothing in this demo calls (event flags, memory pools, timers,
// thread flags, enumeration, suspend/resume, ...) are intentionally left
// unimplemented.
//
// A thin platform layer (lock, condition variable, thread, clock, sleep) is
// implemented natively for Win32 and for POSIX (with macOS specifics), and the
// CMSIS objects are built on top of it. Mutexes and semaphores are implemented
// with lock + condition variable instead of native primitives because macOS
// lacks unnamed semaphores, sem_timedwait and pthread_mutex_timedlock.
#if defined(_WIN32) && !defined(_CRT_SECURE_NO_WARNINGS)
#   define _CRT_SECURE_NO_WARNINGS // must precede any CRT header
#endif

#include "cmsis_os2.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#   ifndef WIN32_LEAN_AND_MEAN
#       define WIN32_LEAN_AND_MEAN
#   endif
#   include <windows.h>
#   include <process.h>
#else
#   include <pthread.h>
#   include <time.h>
#   include <errno.h>
#endif

//  ==== Platform Layer ====

#if defined(_WIN32)

typedef SRWLOCK Lock;
typedef CONDITION_VARIABLE Cond;
typedef DWORD NativeThreadId;

static void lock_init(Lock *l) { InitializeSRWLock(l); }
static void lock_destroy(Lock *l) { (void)l; }
static void lock_acquire(Lock *l) { AcquireSRWLockExclusive(l); }
static void lock_release(Lock *l) { ReleaseSRWLockExclusive(l); }

static void cond_init(Cond *c) { InitializeConditionVariable(c); }
static void cond_destroy(Cond *c) { (void)c; }
static void cond_signal(Cond *c) { WakeConditionVariable(c); }
static void cond_wait(Cond *c, Lock *l) { SleepConditionVariableSRW(c, l, INFINITE, 0); }
static void cond_timedwait(Cond *c, Lock *l, uint32_t ms) { SleepConditionVariableSRW(c, l, ms, 0); }

static NativeThreadId current_thread_id(void) { return GetCurrentThreadId(); }
static int thread_id_equal(NativeThreadId a, NativeThreadId b) { return a == b; }

static uint64_t now_ms(void) {
    static LARGE_INTEGER freq;
    LARGE_INTEGER counter;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return (uint64_t)(counter.QuadPart / freq.QuadPart) * 1000u +
           (uint64_t)(counter.QuadPart % freq.QuadPart) * 1000u / (uint64_t)freq.QuadPart;
}

static void sleep_ms(uint32_t ms) { Sleep(ms); }

#else // POSIX

typedef pthread_mutex_t Lock;
typedef pthread_cond_t Cond;
typedef pthread_t NativeThreadId;

static void lock_init(Lock *l) { pthread_mutex_init(l, NULL); }
static void lock_destroy(Lock *l) { pthread_mutex_destroy(l); }
static void lock_acquire(Lock *l) { pthread_mutex_lock(l); }
static void lock_release(Lock *l) { pthread_mutex_unlock(l); }

static void cond_destroy(Cond *c) { pthread_cond_destroy(c); }
static void cond_signal(Cond *c) { pthread_cond_signal(c); }
static void cond_wait(Cond *c, Lock *l) { pthread_cond_wait(c, l); }

#if defined(__APPLE__)
// macOS has no pthread_condattr_setclock, but offers a relative timed wait.
static void cond_init(Cond *c) { pthread_cond_init(c, NULL); }

static void cond_timedwait(Cond *c, Lock *l, uint32_t ms) {
    struct timespec rel;
    rel.tv_sec = ms / 1000;
    rel.tv_nsec = (long)(ms % 1000) * 1000000L;
    pthread_cond_timedwait_relative_np(c, l, &rel);
}
#else
static void cond_init(Cond *c) {
    pthread_condattr_t cattr;
    pthread_condattr_init(&cattr);
    pthread_condattr_setclock(&cattr, CLOCK_MONOTONIC);
    pthread_cond_init(c, &cattr);
    pthread_condattr_destroy(&cattr);
}

static void cond_timedwait(Cond *c, Lock *l, uint32_t ms) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_nsec -= 1000000000L;
        ts.tv_sec += 1;
    }
    pthread_cond_timedwait(c, l, &ts);
}
#endif

static NativeThreadId current_thread_id(void) { return pthread_self(); }
static int thread_id_equal(NativeThreadId a, NativeThreadId b) { return pthread_equal(a, b); }

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void sleep_ms(uint32_t ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

#endif

// One step of a "wait until predicate holds" loop with a CMSIS timeout.
// Must be called with the lock held. Returns osOK when the caller should
// re-check its predicate, or osErrorResource / osErrorTimeout to give up.
static osStatus_t cond_wait_step(Cond *c, Lock *l, uint32_t timeout, uint64_t deadline) {
    if (timeout == 0) return osErrorResource;
    if (timeout == osWaitForever) {
        cond_wait(c, l);
        return osOK;
    }
    uint64_t now = now_ms();
    if (now >= deadline) return osErrorTimeout;
    cond_timedwait(c, l, (uint32_t)(deadline - now));
    return osOK;
}

//  ==== Object Types ====

typedef struct {
#if defined(_WIN32)
    HANDLE handle;
#else
    pthread_t pthread;
#endif
    osThreadFunc_t func;
    void *arg;
    char name[32];
    int joinable;
} ThreadObj;

typedef struct {
    Lock lock;
    Cond released;
    NativeThreadId owner;
    uint32_t lock_count;
    char name[32];
} MutexObj;

typedef struct {
    Lock lock;
    Cond available;
    uint32_t count;
    uint32_t max_count;
    char name[32];
} SemaphoreObj;

typedef struct {
    Lock lock;
    Cond notEmpty;
    Cond notFull;
    uint8_t *buffer;
    uint32_t msg_size;
    uint32_t capacity;
    uint32_t count;
    uint32_t head;
    uint32_t tail;
    char name[32];
} MessageQueueObj;

static void copy_name(char *dst, size_t size, const char *src) {
    if (src) strncpy(dst, src, size - 1);
}

#if defined(_WIN32)
static unsigned __stdcall thread_trampoline(void *arg) {
#else
static void *thread_trampoline(void *arg) {
#endif
    ThreadObj *t = (ThreadObj *)arg;
    t->func(t->arg);
    if (!t->joinable) free(t);
    return 0;
}

//  ==== Kernel Management Functions ====

osStatus_t osKernelInitialize(void) {
    return osOK;
}

osStatus_t osKernelStart(void) {
    return osOK;
}

uint32_t osKernelGetTickCount(void) {
    return (uint32_t)now_ms();
}

uint32_t osKernelGetTickFreq(void) {
    return 1000u;
}

//  ==== Thread Management Functions ====

osThreadId_t osThreadNew(osThreadFunc_t func, void *argument, const osThreadAttr_t *attr) {
    if (!func) return NULL;
    ThreadObj *t = calloc(1, sizeof(ThreadObj));
    if (!t) return NULL;
    t->func = func;
    t->arg = argument;
    t->joinable = attr && (attr->attr_bits & osThreadJoinable);
    if (attr) copy_name(t->name, sizeof(t->name), attr->name);
    int joinable = t->joinable;

    // A detached thread may free t as soon as it starts, so t must not be
    // touched after successful creation unless the thread is joinable.
#if defined(_WIN32)
    unsigned stack_size = attr ? attr->stack_size : 0;
    HANDLE handle = (HANDLE)_beginthreadex(NULL, stack_size, thread_trampoline, t, 0, NULL);
    if (!handle) {
        free(t);
        return NULL;
    }
    if (joinable) {
        t->handle = handle;
    } else {
        CloseHandle(handle);
    }
#else
    pthread_attr_t pattr;
    pthread_attr_init(&pattr);
    pthread_attr_setdetachstate(&pattr, joinable ? PTHREAD_CREATE_JOINABLE : PTHREAD_CREATE_DETACHED);
    if (attr && attr->stack_size > 0) {
        pthread_attr_setstacksize(&pattr, attr->stack_size);
    }

    pthread_t pthread;
    int rc = pthread_create(&pthread, &pattr, thread_trampoline, t);
    pthread_attr_destroy(&pattr);
    if (rc != 0) {
        free(t);
        return NULL;
    }
    if (joinable) t->pthread = pthread;
#endif
    return (osThreadId_t)t;
}

const char *osThreadGetName(osThreadId_t thread_id) {
    ThreadObj *t = (ThreadObj *)thread_id;
    return t ? t->name : NULL;
}

osStatus_t osThreadJoin(osThreadId_t thread_id) {
    ThreadObj *t = (ThreadObj *)thread_id;
    if (!t || !t->joinable) return osErrorParameter;
#if defined(_WIN32)
    WaitForSingleObject(t->handle, INFINITE);
    CloseHandle(t->handle);
#else
    pthread_join(t->pthread, NULL);
#endif
    free(t);
    return osOK;
}

//  ==== Generic Wait Functions ====

osStatus_t osDelay(uint32_t ticks) {
    sleep_ms(ticks);
    return osOK;
}

//  ==== Mutex Management Functions ====

// Mutexes are always recursive.
osMutexId_t osMutexNew(const osMutexAttr_t *attr) {
    MutexObj *m = calloc(1, sizeof(MutexObj));
    if (!m) return NULL;
    lock_init(&m->lock);
    cond_init(&m->released);
    if (attr) copy_name(m->name, sizeof(m->name), attr->name);
    return (osMutexId_t)m;
}

osStatus_t osMutexAcquire(osMutexId_t mutex_id, uint32_t timeout) {
    MutexObj *m = (MutexObj *)mutex_id;
    if (!m) return osErrorParameter;
    NativeThreadId self = current_thread_id();
    uint64_t deadline = now_ms() + timeout;
    osStatus_t status = osOK;
    lock_acquire(&m->lock);
    if (m->lock_count > 0 && thread_id_equal(m->owner, self)) {
        m->lock_count++;
    } else {
        while (m->lock_count > 0) {
            status = cond_wait_step(&m->released, &m->lock, timeout, deadline);
            if (status != osOK) break;
        }
        if (status == osOK) {
            m->owner = self;
            m->lock_count = 1;
        }
    }
    lock_release(&m->lock);
    return status;
}

osStatus_t osMutexRelease(osMutexId_t mutex_id) {
    MutexObj *m = (MutexObj *)mutex_id;
    if (!m) return osErrorParameter;
    osStatus_t status = osOK;
    lock_acquire(&m->lock);
    if (m->lock_count == 0 || !thread_id_equal(m->owner, current_thread_id())) {
        status = osErrorResource;
    } else if (--m->lock_count == 0) {
        cond_signal(&m->released);
    }
    lock_release(&m->lock);
    return status;
}

osStatus_t osMutexDelete(osMutexId_t mutex_id) {
    MutexObj *m = (MutexObj *)mutex_id;
    if (!m) return osErrorParameter;
    cond_destroy(&m->released);
    lock_destroy(&m->lock);
    free(m);
    return osOK;
}

//  ==== Semaphore Management Functions ====

osSemaphoreId_t osSemaphoreNew(uint32_t max_count, uint32_t initial_count, const osSemaphoreAttr_t *attr) {
    if (max_count == 0 || initial_count > max_count) return NULL;
    SemaphoreObj *s = calloc(1, sizeof(SemaphoreObj));
    if (!s) return NULL;
    lock_init(&s->lock);
    cond_init(&s->available);
    s->count = initial_count;
    s->max_count = max_count;
    if (attr) copy_name(s->name, sizeof(s->name), attr->name);
    return (osSemaphoreId_t)s;
}

osStatus_t osSemaphoreAcquire(osSemaphoreId_t semaphore_id, uint32_t timeout) {
    SemaphoreObj *s = (SemaphoreObj *)semaphore_id;
    if (!s) return osErrorParameter;
    uint64_t deadline = now_ms() + timeout;
    osStatus_t status = osOK;
    lock_acquire(&s->lock);
    while (s->count == 0) {
        status = cond_wait_step(&s->available, &s->lock, timeout, deadline);
        if (status != osOK) break;
    }
    if (status == osOK) s->count--;
    lock_release(&s->lock);
    return status;
}

osStatus_t osSemaphoreRelease(osSemaphoreId_t semaphore_id) {
    SemaphoreObj *s = (SemaphoreObj *)semaphore_id;
    if (!s) return osErrorParameter;
    osStatus_t status = osOK;
    lock_acquire(&s->lock);
    if (s->count >= s->max_count) {
        status = osErrorResource;
    } else {
        s->count++;
        cond_signal(&s->available);
    }
    lock_release(&s->lock);
    return status;
}

uint32_t osSemaphoreGetCount(osSemaphoreId_t semaphore_id) {
    SemaphoreObj *s = (SemaphoreObj *)semaphore_id;
    if (!s) return 0;
    lock_acquire(&s->lock);
    uint32_t c = s->count;
    lock_release(&s->lock);
    return c;
}

osStatus_t osSemaphoreDelete(osSemaphoreId_t semaphore_id) {
    SemaphoreObj *s = (SemaphoreObj *)semaphore_id;
    if (!s) return osErrorParameter;
    cond_destroy(&s->available);
    lock_destroy(&s->lock);
    free(s);
    return osOK;
}

//  ==== Message Queue Management Functions ====

osMessageQueueId_t osMessageQueueNew(uint32_t msg_count, uint32_t msg_size, const osMessageQueueAttr_t *attr) {
    if (msg_count == 0 || msg_size == 0) return NULL;
    MessageQueueObj *q = calloc(1, sizeof(MessageQueueObj));
    if (!q) return NULL;
    q->buffer = malloc((size_t)msg_count * msg_size);
    if (!q->buffer) {
        free(q);
        return NULL;
    }
    lock_init(&q->lock);
    cond_init(&q->notEmpty);
    cond_init(&q->notFull);
    q->msg_size = msg_size;
    q->capacity = msg_count;
    if (attr) copy_name(q->name, sizeof(q->name), attr->name);
    return (osMessageQueueId_t)q;
}

osStatus_t osMessageQueuePut(osMessageQueueId_t mq_id, const void *msg_ptr, uint8_t msg_prio, uint32_t timeout) {
    (void)msg_prio;
    MessageQueueObj *q = (MessageQueueObj *)mq_id;
    if (!q || !msg_ptr) return osErrorParameter;
    uint64_t deadline = now_ms() + timeout;
    osStatus_t status = osOK;
    lock_acquire(&q->lock);
    while (q->count == q->capacity) {
        status = cond_wait_step(&q->notFull, &q->lock, timeout, deadline);
        if (status != osOK) break;
    }
    if (status == osOK) {
        memcpy(q->buffer + (size_t)q->tail * q->msg_size, msg_ptr, q->msg_size);
        q->tail = (q->tail + 1) % q->capacity;
        q->count++;
        cond_signal(&q->notEmpty);
    }
    lock_release(&q->lock);
    return status;
}

osStatus_t osMessageQueueGet(osMessageQueueId_t mq_id, void *msg_ptr, uint8_t *msg_prio, uint32_t timeout) {
    MessageQueueObj *q = (MessageQueueObj *)mq_id;
    if (!q || !msg_ptr) return osErrorParameter;
    uint64_t deadline = now_ms() + timeout;
    osStatus_t status = osOK;
    lock_acquire(&q->lock);
    while (q->count == 0) {
        status = cond_wait_step(&q->notEmpty, &q->lock, timeout, deadline);
        if (status != osOK) break;
    }
    if (status == osOK) {
        memcpy(msg_ptr, q->buffer + (size_t)q->head * q->msg_size, q->msg_size);
        q->head = (q->head + 1) % q->capacity;
        q->count--;
        if (msg_prio) *msg_prio = 0;
        cond_signal(&q->notFull);
    }
    lock_release(&q->lock);
    return status;
}

uint32_t osMessageQueueGetCount(osMessageQueueId_t mq_id) {
    MessageQueueObj *q = (MessageQueueObj *)mq_id;
    if (!q) return 0;
    lock_acquire(&q->lock);
    uint32_t c = q->count;
    lock_release(&q->lock);
    return c;
}

uint32_t osMessageQueueGetSpace(osMessageQueueId_t mq_id) {
    MessageQueueObj *q = (MessageQueueObj *)mq_id;
    if (!q) return 0;
    lock_acquire(&q->lock);
    uint32_t s = q->capacity - q->count;
    lock_release(&q->lock);
    return s;
}

osStatus_t osMessageQueueDelete(osMessageQueueId_t mq_id) {
    MessageQueueObj *q = (MessageQueueObj *)mq_id;
    if (!q) return osErrorParameter;
    cond_destroy(&q->notEmpty);
    cond_destroy(&q->notFull);
    lock_destroy(&q->lock);
    free(q->buffer);
    free(q);
    return osOK;
}
