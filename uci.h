/*
 * uci.h
 *
 *  Created on: Nov 17, 2024
 *      Author: david
 */

#ifndef UCI_H_
#define UCI_H_

#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void uciloop();

int getInput(char* str);

inline int strEquals(char *str1, char *str2) {
    return strcmp(str1, str2) == 0;
}

inline int strStartsWith(char *str, char *key) {
    return strstr(str, key) == str;
}

inline int strContains(char *str, char *key) {
    return strstr(str, key) != NULL;
}

//Public domain PNRG by Sebastiano Vigna



#endif /* UCI_H_ */
