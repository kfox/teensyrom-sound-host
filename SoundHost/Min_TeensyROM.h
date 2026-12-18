// SPDX-License-Identifier: MIT
//
// Build profile for the sound host. The core's shared minimal sources include
// this file by name.
#if !defined(VM_HOST_PROFILE) || !defined(VM_HOST_STANDALONE)
#error "Build this image with npm run build:host"
#endif

#define MinimumBuild

// The shared minimal sources declare a buffer of RAM_ImageSize; this host never fills it.
#define Num8kSwapBuffers  2
#define EthernetDeduction 0
#define MaxRAM_ImageSize  16
