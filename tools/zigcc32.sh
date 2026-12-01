#!/usr/bin/env bash
# 32-bit (PE32/i386) host compiler wrapper: pointer size matches the ESP32-C3 ABI.
exec python3 -m ziglang cc -target i386-windows-gnu "$@"
