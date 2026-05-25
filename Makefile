CC      = cc
CFLAGS  = -std=c11 -Wall -Wextra -Wpedantic -O2 -g
CFLAGS += -Wmissing-prototypes -Wstrict-prototypes

LIB     = libccittfax.a
OBJS    = ccittfax.o fax3.o fax3sm.o
PROGS   = cfax_encode cfax_decode

.PHONY: all clean

all: $(LIB) $(PROGS)

$(LIB): $(OBJS)
	$(AR) rcs $@ $^

cfax_encode: cfax_encode.o $(LIB)
	$(CC) $(CFLAGS) -o $@ $^

cfax_decode: cfax_decode.o $(LIB)
	$(CC) $(CFLAGS) -o $@ $^

ccittfax.o:   ccittfax.c   ccittfax.h ccittfax_ctx.h ccittfax_types.h fax3.h
fax3.o:       fax3.c       ccittfax.h ccittfax_ctx.h ccittfax_types.h fax3.h t4.h
fax3sm.o:     fax3sm.c     fax3.h
cfax_encode.o: cfax_encode.c ccittfax.h cfax.h
cfax_decode.o: cfax_decode.c ccittfax.h cfax.h

clean:
	rm -f $(OBJS) $(LIB) $(PROGS) cfax_encode.o cfax_decode.o
