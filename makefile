# # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # #
#                                                                           #
#   rMobTB generates reset-mobility tablebases. It is authored by wi
#   <https://github.com/AndyGrant/Ethereal>     <andrew@grantnet.us>        #
#                                                                           #
#   Ethereal is free software: you can redistribute it and/or modify        #
#   it under the terms of the GNU General Public License as published by    #
#   the Free Software Foundation, either version 3 of the License, or       #
#   (at your option) any later version.                                     #
#                                                                           #
#   Ethereal is distributed in the hope that it will be useful,             #
#   but WITHOUT ANY WARRANTY; without even the implied warranty of          #
#   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the           #
#   GNU General Public License for more details.                            #
#                                                                           #
#   You should have received a copy of the GNU General Public License       #
#   along with this program.  If not, see <http://www.gnu.org/licenses/>.   #
#                                                                           #
# # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # # #

### =========================================================================
### Section 1. Flag Declarations. Detect NNUE/Classic and Release/Native
### =========================================================================

CC   = clang-18
SRC  = *.c
LIBS = -lpthread -llzma
CFLAGS = -O3  -Wall -Wcast-qual -fno-exceptions -std=gnu23  -pedantic -Wextra -Wshadow -Wmissing-prototypes -Wconditional-uninitialized -m64 -DUSE_PTHREADS -DNDEBUG -O3 -funroll-loops -DIS_64BIT -msse -msse3 -mpopcnt -mavx2 -mbmi -mavx512f -mavx512bw -DUSE_VNNI -mavx512f -mavx512bw -mavx512vnni -mavx512dq -mavx512vl -mprefer-vector-width=512 -msse4.1 -mssse3 -DUSE_SSE2 -msse2 -mbmi2 -flto=full  -ltcmalloc_minimal -fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc -fno-builtin-free -lnuma
#CFLAGS = -O3  -Wall -Wcast-qual -fno-exceptions -pedantic -Wextra -Wshadow -Wmissing-prototypes -Wno-uninitialized -m64 -DUSE_PTHREADS -DNDEBUG -O3 -funroll-loops -DIS_64BIT -msse -msse3 -mpopcnt -mavx2 -mbmi -mavx512f -mavx512bw -DUSE_VNNI -mavx512f -mavx512bw -mavx512vnni -mavx512dq -mavx512vl -mprefer-vector-width=512 -msse4.1 -mssse3 -DUSE_SSE2 -msse2 -mbmi2 
EXE  = rmobTB

MINIMALFLAGS = -O1 -std=gnu23 -mbmi2 -lpthread -lnuma


all:
	$(CC) $(CFLAGS) $(SRC) $(LIBS) -o $(EXE)

clean:
	@rm -f rmobTB *.o
	
simple:
	$(CC) $(MINIMALFLAGS) $(SRC) $(LIBS) -o $(EXE)
