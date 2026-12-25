/*
 * tbthreads.c
 *
 * See tbthreads.h
 */

#define _GNU_SOURCE

#include <immintrin.h>
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "types.h"
#include "tbthreads.h"

#define SPINS 20000 //before sleeping, around a millisecond

//A job is started by changing jobNumber, and is finished when running is 0. These are on different cache lines, as all the threads use them

static _Alignas(64) uint32_t jobNumber = 0;
static _Alignas(64) uint32_t running = 0;
static _Alignas(64) uint32_t sleeping = 0;

static _Alignas(64) void (*currentWork)(int thread, void* job);
static void* currentJob;

static int started = 0;

//Sleeps if *address is still value. The kernel checks it again, so that a change can't be missed

static void futexWait(uint32_t* address, uint32_t value)
{
	syscall(SYS_futex, address, FUTEX_WAIT_PRIVATE, value, NULL, NULL, 0);
}

static void futexWake(uint32_t* address, int n)
{
	syscall(SYS_futex, address, FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0);
}

static void* threadLoop(void* arg)
{
	int thread = (int) (intptr_t) arg;
	uint32_t seen = 0;
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(cores[thread], &cpuset);
	pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);

	for(;;)
	{
		for(int i=0; (i < SPINS) && (__atomic_load_n(&jobNumber, __ATOMIC_ACQUIRE) == seen); i++)
			_mm_pause();

		while(__atomic_load_n(&jobNumber, __ATOMIC_SEQ_CST) == seen)
		{
			__atomic_fetch_add(&sleeping, 1, __ATOMIC_SEQ_CST);
			futexWait(&jobNumber, seen);
			__atomic_fetch_sub(&sleeping, 1, __ATOMIC_SEQ_CST);
		}

		seen++; //the next job can't start before this one is finished by all the threads

		currentWork(thread, currentJob);

		if(__atomic_sub_fetch(&running, 1, __ATOMIC_SEQ_CST) == 0)
			futexWake(&running, 1);
	}

	return NULL;
}

static void startThreads(void)
{
	for(int i=1; i<nThreads; i++)
	{
		pthread_t thread;
		if(pthread_create(&thread, NULL, threadLoop, (void*) (intptr_t) i))
		{
			fprintf(stderr, "Can't create thread %d\n", i);
			exit(EXIT_FAILURE);
		}
		pthread_detach(thread);
	}
	started = 1;
}

void runOnAllThreads(void (*work)(int thread, void* job), void* job)
{
	if(!started)
		startThreads();

	currentWork = work;
	currentJob = job;
	__atomic_store_n(&running, (uint32_t) (nThreads - 1), __ATOMIC_SEQ_CST);
	__atomic_fetch_add(&jobNumber, 1, __ATOMIC_SEQ_CST);

	//A thread which is about to sleep and not counted yet will see the new number

	if(__atomic_load_n(&sleeping, __ATOMIC_SEQ_CST))
		futexWake(&jobNumber, INT_MAX);

	work(0, job);

	uint32_t left;
	for(int i=0; (i < SPINS) && __atomic_load_n(&running, __ATOMIC_ACQUIRE); i++)
		_mm_pause();
	while((left = __atomic_load_n(&running, __ATOMIC_ACQUIRE)))
		futexWait(&running, left);
}

typedef struct FunctionJob
{
	void* (*function)(void*);
	char* data;
	size_t size;
	int nUsed;
} FunctionJob;

static void workFunction(int thread, void* arg)
{
	const FunctionJob* job = (const FunctionJob*) arg;
	if(thread < job->nUsed)
		job->function(job->data + (size_t) thread * job->size);
}

void runOnThreads(void* (*function)(void*), void* data, size_t size, int nUsed)
{
	FunctionJob job = {function, (char*) data, size, nUsed};
	runOnAllThreads(workFunction, &job);
}
