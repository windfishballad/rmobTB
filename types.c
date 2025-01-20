/*
 * types.c
 *
 *  Created on: Dec 28, 2024
 *      Author: david
 */


#include <stdint.h>
#include <stdlib.h>

#include "types.h"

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
