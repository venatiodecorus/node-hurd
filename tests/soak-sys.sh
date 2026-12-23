#!/bin/sh
# System-level sampler for the soak: process/thread counts and memory once a minute,
# until the soak writes its done marker. Written by scripts/soak.sh into the VM.
while [ ! -f /opt/node/soak.done ]; do
  echo "$(date +%T) procs=$(ps -e | wc -l) threads=$(ps -eH 2>/dev/null | wc -l) $(free -m | awk '/Mem/{print "usedMB="$3}')" >> /opt/node/soak-sys.log
  sleep 60
done
