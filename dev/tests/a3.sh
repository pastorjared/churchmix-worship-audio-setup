W="$(cd "$(dirname "$0")" && pwd)"; cd $W; Z=$(find $W/zig/z/ziglang -maxdepth 1 -name zig -type f)
j(){ (unshare -n python3 lo.py "rm -rf /tmp/h$1; mkdir /tmp/h$1; (HOME=/tmp/h$1 CHURCHMIX_FAKE=$W/$3 timeout 65 /tmp/churchmix &); sleep 1.5; timeout 60 node $2 $W; curl -s -H 'X-ChurchMix: 1' -d '' 127.0.0.1:8032/quit" > log/$1 2>&1) & }
j touch touch.js fake.f32; j leadui leadui.js band.f32; (timeout 100 unshare -n python3 lo.py "python3 auto.py" > log/auto 2>&1)& (cd ../..; for a in aarch64 x86_64; do $Z c++ -target $a-macos -std=c++17 -O2 -ffast-math -fno-finite-math-only -c src/main.cpp -o $W/m_$a.o 2>&1 | grep error || echo $a ok; done) & wait
for f in touch leadui auto; do echo $f $(grep -c PASS log/$f); grep "FAIL\|ERR" log/$f; done; true
