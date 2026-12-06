#!/bin/bash
# Linux host build of XNU x86_64 with the SDK from your own licensed macOS installation (m1/sdk) and local open-source tools.
M=${M:-$(cd "$(dirname "$0")" && pwd)}
export PATH=$M/prefix/bin:$PATH
SDK=$M/sdk/MacOSX26.5.sdk
export RC_DARWIN_KERNEL_VERSION=25.6.0
export GUNYAH_LINUX=1 GUNYAH_LINUX_MAKEFILE=$M/xnu-linux.mk GUNYAH_LINUX_C_SUPPORT=1
cd $M/xnu && exec make -j${J:-6} SDKROOT=$SDK SDKROOT_RESOLVED=$SDK HOST_SDKROOT_RESOLVED=/ SDKVERSION=26.5 \
  XCRUN=$M/prefix/bin/xcrun PLATFORM=MacOSX HOST_PLATFORM=Linux \
  CC=$M/prefix/bin/target-clang CXX=$M/prefix/bin/target-clang++ HOST_CC=clang HOST_FLEX=/usr/bin/flex HOST_BISON=/usr/bin/bison HOST_GM4=/usr/bin/m4 \
  MIG=$M/prefix/bin/mig MIGCOM=$M/prefix/bin/migcom STRIP=$M/prefix/bin/strip LIPO=$M/prefix/bin/lipo \
  LIBTOOL=$M/prefix/bin/libtool NM=$M/prefix/bin/nm OTOOL=$M/prefix/bin/otool NMEDIT=$M/prefix/bin/nmedit \
  SYSCTL_HW_PHYSICALCPU=6 SYSCTL_HW_LOGICALCPU=12 MEMORY_SIZE=16000000000 HOST_OS_VERSION=26.0 DO_CTFMERGE=0 CTFCONVERT= CTFMERGE= CTFINSERT= CTFDUMP= DOCC= SCAN_BUILD= DSYMUTIL=true PLUTIL=$M/prefix/bin/plutil UNIFDEF=/home/linuxbrew/.linuxbrew/bin/unifdef \
  ARCH_CONFIGS=X86_64 KERNEL_CONFIGS=DEVELOPMENT "$@"
