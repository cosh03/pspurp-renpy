#!/bin/bash
# build.sh [make args]: EBOOT.PBP + import-table check
set -e
cd "$(dirname "$0")"
[ -f ../local.env ] && . ../local.env
export PSPDEV=${PSPDEV:-/usr/local/pspdev}
export PATH=$PSPDEV/bin:$PATH
nice -n 19 make -j4 "$@"
rm -rf .chk && mkdir .chk && (cd .chk && unpack-pbp ../EBOOT.PBP >/dev/null)
python3 tools/check-imports.py .chk/DATA.PSP psp-objdump | tail -3
ls -l EBOOT.PBP
