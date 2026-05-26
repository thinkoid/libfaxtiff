CC      = cc
CFLAGS  = -std=c11 -Wall -Wextra -Wpedantic -O2 -g
CFLAGS += -Wmissing-prototypes -Wstrict-prototypes

LIB     = libccittfax.a
OBJS    = cf.o fax3.o fax3sm.o
PROGS   = cfc cfd

.PHONY: all clean

all: $(LIB) $(PROGS)

$(LIB): $(OBJS)
	$(AR) rcs $@ $^

cfc: cfc.o $(LIB)
	$(CC) $(CFLAGS) -o $@ $^ -lm

cfd: cfd.o $(LIB)
	$(CC) $(CFLAGS) -o $@ $^

cf.o: cf.c cf.h cf_ctx.h cf_types.h fax3.h
fax3.o: fax3.c cf.h cf_ctx.h cf_types.h fax3.h t4.h
fax3sm.o: fax3sm.c fax3.h
cfc.o: cfc.c cf.h cf_file.h stb_image.h
cfd.o: cfd.c cf.h cf_file.h

clean:
	rm -f $(OBJS) $(LIB) $(PROGS) cfc.o cfd.o
