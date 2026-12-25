/*
 * tbthreads.h
 *
 * Threads which are started once, one for each processor, and used again for all the work. Between two jobs they wait for a short time
 * without sleeping, as the solver makes thousands of short passes, then they sleep until the next job.
 */

#ifndef TBTHREADS_H_
#define TBTHREADS_H_

#include <stddef.h>

//Runs work(thread, job) on nThreads threads including this one, as thread 0, and waits for all of them.
//Thread i runs on cores[i]. Only to be called from the main thread, and not from inside a job

void runOnAllThreads(void (*work)(int thread, void* job), void* job);

//Same with function(data + i * size) on thread i, for i < nUsed

void runOnThreads(void* (*function)(void*), void* data, size_t size, int nUsed);

#endif /* TBTHREADS_H_ */
