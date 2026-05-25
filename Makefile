CC      = cc
CFLAGS  = -std=c11 -Wall -Wextra -Wpedantic -O2 -g
CFLAGS += -Wmissing-prototypes -Wstrict-prototypes

LIB     = libccittfax.a
OBJS    = ccittfax.o fax3.o fax3sm.o

.PHONY: all clean

all: $(LIB)

$(LIB): $(OBJS)
	$(AR) rcs $@ $^

ccittfax.o: ccittfax.c ccittfax.h ccittfax_ctx.h ccittfax_types.h fax3.h
fax3.o:     fax3.c    ccittfax.h ccittfax_ctx.h ccittfax_types.h fax3.h t4.h
fax3sm.o:   fax3sm.c  fax3.h

clean:
	rm -f $(OBJS) $(LIB)
