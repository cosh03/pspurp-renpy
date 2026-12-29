# PSPURP Ren'Py-subset player. ./build.sh, or: export PSPDEV=/usr/local/pspdev PATH=$PSPDEV/bin:$PATH; make
TARGET = renpy
OBJS = psp/vn.o psp/vn_audio.o psp/vn_movie.o psp/vn_mem.o psp/psp_exec.o psp/lastrun.o psp/rtc_time.o psp/pspurp_flip.o psp/pspurp_remote.o psp/pspurp_cardlock.o

OPT ?= -O2 -g
# make SUSPEND_TEST=1: debug build, L+R+Select = fake sleep/resume (never ship it)
ifeq ($(SUSPEND_TEST),1)
EXTRA_CFLAGS += -DVN_SUSPEND_TEST
endif
VERSION ?= proto
CFLAGS = $(OPT) -G0 -Wall -Wno-unused -std=gnu99 -MMD -MP -DVN_VERSION=\"$(VERSION)\" -DPCL_WRAP $(EXTRA_CFLAGS)
ASFLAGS = $(CFLAGS)

# Import-table fix (same as bitsy-psp / EasyRPG / FAKE-08): keep each library's stubs contiguous for
# psp-fixup-imports; tools/check-imports.py verifies the result.
LDFLAGS = -Wl,-u,sceKernelCreateLwMutex,-u,sceKernelDeleteLwMutex,-u,sceKernelLockLwMutex,-u,sceKernelUnlockLwMutex \
          -Wl,-u,sceKernelTryLockLwMutex,-u,sceKernelReferLwMutexStatusByID \
          -Wl,-u,sceKernelReferSemaStatus,-u,sceKernelReferThreadStatus,-u,sceKernelDeleteThread,-u,sceKernelExitThread \
          -Wl,-u,sceKernelDeleteMsgPipe,-u,sceKernelSendMsgPipe,-u,sceKernelTrySendMsgPipe \
          -Wl,-u,sceKernelReceiveMsgPipe,-u,sceKernelTryReceiveMsgPipe,-u,sceKernelReferMsgPipeStatus \
          -Wl,-u,sceKernelUtilsMt19937Init,-u,sceKernelUtilsMt19937UInt,-u,sceKernelLibcGettimeofday \
          -Wl,-u,sceUtilityGetSystemParamInt \
          -Wl,--wrap=exit,--wrap=abort \
          -Wl,--wrap=sceIoOpen,--wrap=sceIoClose,--wrap=sceIoWrite,--wrap=sceIoRemove,--wrap=sceIoRename,--wrap=sceIoMkdir,--wrap=sceIoRmdir
# PCL_WRAP + the --wrap list: every Memory Stick write call takes the shared PSPURP card lock (psp/pspurp_cardlock.c)
LIBS = -lz -lpspusb -lpsprtc -lpspgu -lpspctrl -lpsppower -lpspdebug -lpspmp3 -lpspmpeg -lpsputility -lpspaudio -lm

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE ?= RenPy player (PSPURP proto)
PSP_FW_VERSION = 500
BUILD_PRX ?= 0
PSP_LARGE_MEMORY = 1

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

-include $(OBJS:.o=.d)
