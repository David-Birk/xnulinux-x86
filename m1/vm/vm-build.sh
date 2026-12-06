#!/bin/bash
# Native XNU x86_64 build on your own licensed macOS Tahoe installation (Xcode toolchain, SDK copy + open-source availability scripts).
export RC_DARWIN_KERNEL_VERSION=25.6.0
SDK=$HOME/sdk/MacOSX26.5.sdk
PLAT=/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform
cd $HOME/xnu && make -k -j8 SDKROOT=$SDK SDKROOT_RESOLVED=$SDK HOST_SDKROOT_RESOLVED=$SDK SDKVERSION=26.5 PLATFORMPATH=$PLAT \
  ARCH_CONFIGS=X86_64 KERNEL_CONFIGS=DEVELOPMENT DO_CTFMERGE=0 WERROR= "$@"
