/*
 * types.c
 *
 *  Created on: Dec 28, 2024
 *      Author: david
 */
#define _GNU_SOURCE

#include <stdint.h>
#include <stdlib.h>
#include <pthread.h>

#include <sched.h>
#include <numa.h>

#include "types.h"
#include "tb.h"

int nThreads;
int nCores;
int cores[2048];
int numaNodes[2048];
int activeNumaNodes[32];
int representativeCore[32];

int thisCore;
int thisNode;

pthread_t* threads;

int sumsTo(int k, int n, int N, int offset, uint8_t* res)
{
	if(n==1)
	{
		*(res+offset)=k;
		return 1;
	}
	else
	{
		int total=0;
		for(int i=0; i<=k;i++)
		{
			*(res+total*N+offset)=i;
			if(total && offset)
			{
				memcpy(res+total*N, res+(total-1)*N, offset*sizeof(uint8_t));
			}
			total += sumsTo(k-i,n-1, N, offset+1,res+total*N);
		}
		return total;
	}
}

int compare(const void* a, const void* b)
{
	return (*(const int*) a) - (*(const int*) b);
}

int find_index(int x, int* sortedArray, int n)
{
	if(n < 1)
		return -1;

	int mid = n/2;

	if(x == sortedArray[mid])
			return mid;
	if(x > sortedArray[mid])
	{
		int y = find_index(x, sortedArray + mid + 1, n - mid - 1);
		if(y > -1)
			return mid + y + 1;
		else
			return -1;
	}
	return find_index(x, sortedArray, mid);

}

int GetCPUCount()
{
	 cpu_set_t cs;
	 CPU_ZERO(&cs);
	 sched_getaffinity(0, sizeof(cs), &cs);

	 int count = 0;
	 for (int i = 0; i < 2048; i++)
	 {
		  if (CPU_ISSET(i, &cs))
		  {
			  cores[count]=i;
			  numaNodes[count]=numa_node_of_cpu(i);
			  activeNumaNodes[numaNodes[count]]=1;
			  representativeCore[numaNodes[count]]=i;
			  count++;
		  }
	 }

	 return count;
}
