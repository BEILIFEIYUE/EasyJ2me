OpenJDK 8 for Gizlet OS · 8.0.514.1

Eclipse Temurin jdk8u514-b01 is supplied under GPLv2 with the Classpath Exception.
See LICENSE, ASSEMBLY_EXCEPTION, THIRD_PARTY_README and NOTICE at the root of runtime.sqfs.
The repackaged runtime uses Runtime 1 FreeType, the original OpenJDK JNI JPEG codec,
a relocatable fontconfig helper and per-tool library search paths.

Binary: https://github.com/adoptium/temurin8-binaries/releases/download/jdk8u514-b01/OpenJDK8U-jre_aarch64_linux_hotspot_8u514b01.tar.gz
Source: https://github.com/adoptium/temurin8-binaries/releases/download/jdk8u514-b01/OpenJDK8U-jdk-sources_8u514b01.tar.gz

Debian forky ARM64 snapshot 20261208T000000Z. Each package has a copyright
file at usr/share/doc/<package>/copyright inside the image.

- fonts-dejavu-core 2.37-9 (fonts-dejavu=2.37-9)
- fonts-dejavu-mono 2.37-9 (fonts-dejavu=2.37-9)
- libfontconfig1 2.17.1-5 (fontconfig=2.17.1-5)
- libxext6 2:1.3.4-1+b4 (libxext=2:1.3.4-1)
- libxi6 2:1.8.4-1 (libxi=2:1.8.4-1)
- libxrender1 1:0.9.13-1 (libxrender=1:0.9.13-1)
- libxtst6 2:1.2.6-1 (libxtst=2:1.2.6-1)

Packaging code is MIT licensed. See LICENSE in the outer .gzl.
Corresponding sources and build scripts are in io.gizlet.runtime-java8-8.0.514.1-source.tar
at https://github.com/gizlet/runtime-java8/releases/tag/v8.0.514.1.
