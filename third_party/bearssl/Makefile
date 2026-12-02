# third_party/bearssl/Makefile -- BearSSL (MIT) as one library for the
# HavenDOS kernel (v0.9.12, HTTPS). Our own build: BearSSL's own makefiles
# and tools are not used. Nothing from the host OS: no /dev/urandom, no
# time() -- net/tls_bear.c hands it entropy and the date.
CC      ?= gcc
SRCS    := $(shell find src -name '*.c' | sort)
OBJS    := $(addprefix build/,$(SRCS:.c=.o))
CFLAGS  := -m32 -ffreestanding -fbuiltin -fno-stack-protector -fno-pie -fno-pic \
           -fno-asynchronous-unwind-tables -Os -ffunction-sections -fdata-sections \
           -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -w \
           -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -DBR_USE_UNIX_TIME=0 \
           -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_RDRAND=0 \
           -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_POWER8=0 -DBR_INT128=0 -DBR_UMUL128=0 \
           -Iinc -Isrc

all: build/libbearssl.a
.PHONY: all clean

build/libbearssl.a: $(OBJS)
	@rm -f $@
	ar rcs $@ $^

build/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf build
