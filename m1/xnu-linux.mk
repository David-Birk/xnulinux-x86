M1_DIR ?= $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
override LINUX_HOST_CFLAGS := -I$(M1_DIR)/tools/cctools-port/cctools/include -idirafter $(M1_DIR)/tools/cctools-port/cctools/include/foreign -include bsd/stdlib.h -include bsd/unistd.h -D__private_extern__=extern
override LINUX_HOST_LIBS := $(M1_DIR)/tools/build-cctools/libmacho/.libs/libmacho.a $(M1_DIR)/tools/build-cctools/libstuff/.libs/libstuff.a -lbsd -lmd -luuid
