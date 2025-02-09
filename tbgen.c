/*
 * tbgen.c
 *
 *  Created on: Feb 9, 2025
 *      Author: david
 */


#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "board.h"
#include "uci.h"
#include "tb.h"
#include "types.h"
#include "movegen.h"
#include "tbgen.h"
