#!/bin/bash
# Rebuilds src/ui.h from src/ui.html, then builds a Linux copy for testing in dev/out. On a Mac, use install.command instead.
set -e
cd "$(dirname "$0")/../src"
python3 - <<'P'
import json
u = open('ui.html').read()
open('ui.h', 'w').write('#pragma once\nstatic const char UI_HTML[] =\n' + ''.join('  ' + json.dumps(u[i:i+1500]).replace('??', '?\\\\?') + '\n' for i in range(0, len(u), 1500)) + ';\n')
P
[ "$(uname)" = Darwin ] && exit 0
O=../dev/out; mkdir -p $O; [ -f $O/ma.o ] || cc -O2 -w -c miniaudio.c -o $O/ma.o
g++ -std=c++17 -O3 -ffast-math -fno-finite-math-only -Wall -Wno-misleading-indentation main.cpp $O/ma.o -o $O/churchmix -lpthread -ldl -lm
