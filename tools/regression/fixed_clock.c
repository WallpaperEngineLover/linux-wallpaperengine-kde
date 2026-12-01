// LD_PRELOAD shim for regression renders: the wall clock (time(), gettimeofday(),
// clock_gettime(CLOCK_REALTIME*)) always reads LWE_FIXED_CLOCK (unix seconds). That covers
// the day/night uniform, text clocks and script Date objects (V8's Math.random seed is pinned by the engine
// itself, --random-seed under LWE_FIXED_TIMESTEP).
// Monotonic clocks are left alone so frame pacing and timeouts keep working.
// With LWE_CLOCK_RUNNING set the clock starts at LWE_FIXED_CLOCK and then advances in real time (monotonic), for
// comparisons against a capture of a scene whose scripts time themselves with Date.now().
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

static time_t fixed_seconds (void) {
    static time_t value = -1;

    if (value == -1) {
	const char* env = getenv ("LWE_FIXED_CLOCK");
	value = env != NULL ? (time_t) strtoll (env, NULL, 10) : 1767268800;
    }

    return value;
}

static int (*real_clock_gettime) (clockid_t, struct timespec*) = NULL;

static void now (struct timespec* ts) {
    static struct timespec start;
    static int started = 0;
    static int running = -1;

    if (real_clock_gettime == NULL) {
	real_clock_gettime = (int (*) (clockid_t, struct timespec*)) dlsym (RTLD_NEXT, "clock_gettime");
    }

    if (running == -1) {
	running = getenv ("LWE_CLOCK_RUNNING") != NULL;
    }

    ts->tv_sec = fixed_seconds ();
    ts->tv_nsec = 0;

    if (!running) {
	return;
    }

    struct timespec mono;
    real_clock_gettime (CLOCK_MONOTONIC, &mono);

    if (!started) {
	start = mono;
	started = 1;
    }

    ts->tv_sec += mono.tv_sec - start.tv_sec;
    ts->tv_nsec = mono.tv_nsec - start.tv_nsec;

    if (ts->tv_nsec < 0) {
	ts->tv_sec -= 1;
	ts->tv_nsec += 1000000000;
    }
}

time_t time (time_t* out) {
    struct timespec ts;
    now (&ts);

    if (out != NULL) {
	*out = ts.tv_sec;
    }

    return ts.tv_sec;
}

int gettimeofday (struct timeval* tv, void* tz) {
    if (tv != NULL) {
	struct timespec ts;
	now (&ts);
	tv->tv_sec = ts.tv_sec;
	tv->tv_usec = ts.tv_nsec / 1000;
    }

    return 0;
}

int clock_gettime (clockid_t clock, struct timespec* ts) {
    if (clock == CLOCK_REALTIME || clock == CLOCK_REALTIME_COARSE) {
	now (ts);
	return 0;
    }

    if (real_clock_gettime == NULL) {
	real_clock_gettime = (int (*) (clockid_t, struct timespec*)) dlsym (RTLD_NEXT, "clock_gettime");
    }

    return real_clock_gettime (clock, ts);
}
